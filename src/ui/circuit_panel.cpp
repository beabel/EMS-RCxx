#include "ui/circuit_panel.h"

#include <cstdio>
#include <cstring>

#include "ui/logic/schedule.h"
#include "ui/logic/texts.h"
#include "ui/logic/view_rules.h"

namespace ui {

namespace {

float targetStep() {
    core::SystemInfo info;
    return services().heating.system(info) && info.fahrenheit ? 1.0f : 0.5f;
}

} // namespace

void formatDegrees(float value, char * out, size_t size) {
    if (std::isnan(value)) {
        snprintf(out, size, "–");
        return;
    }
    formatNumber(targetStep() == 1 ? roundf(value) : value, targetStep(), "", out, size);
    const size_t length = strlen(out);
    snprintf(out + length, size - length, "°");
}

/// Mit einer Absenkung "aus" oder im Sommer meldet der Regler 0 als Soll.
static bool isOffTarget(float target) {
    return target < (targetStep() == 1 ? 41 : 5); // false bei NAN
}

void formatOutdoor(float value, char * out, size_t size) {
    out[0] = '\0';
    if (!std::isnan(value)) {
        char degrees[16];
        formatDegrees(value, degrees, sizeof(degrees));
        snprintf(out, size, tr(Text::Outdoor), degrees);
    }
}

void formatLocalTime(uint32_t localTime, char * out, size_t size) {
    const unsigned minutes = localTime / 60 % 1440;
    snprintf(out, size, localTime ? "%02u:%02u" : "", minutes / 60, minutes % 60);
}

Status statusOf(app::Link link, const app::HomeValues & values, bool wholePlant) {
    if (link != app::Link::Online) {
        // Den Rat, Name und Passwort zu prüfen, geben Einrichtung und Systemseite. Hier fehlt dafür der Platz.
        return {icon::kOffline, color::kWarning, link == app::Link::WifiFailed ? tr(Text::LinkNoWifiShort) : linkText(link), false};
    }
    if (values.fault[0]) {
        static char text[sizeof(values.fault) + 24]; // nur loop() baut Seiten
        snprintf(text, sizeof(text), "%s %s", tr(Text::Fault), values.fault);
        return {icon::kWarning, color::kError, text, false};
    }
    if (services().remote && services().remote->use() == app::SensorUse::Failed) {
        return {icon::kWarning, color::kWarning, tr(Text::SensorLost), false};
    }
    const app::CircuitHeat circuit = wholePlant ? app::CircuitHeat::Unknown : values.circuitHeat;
    if (circuit == app::CircuitHeat::Heating) {
        return {icon::kFire, color::kHeat, tr(Text::StatusHeating), true};
    }
    if (circuit == app::CircuitHeat::Idle) {
        return {icon::kOk, color::kMuted, tr(Text::StatusCircuitIdle), true};
    }
    if (values.heating) {
        return {icon::kFire, color::kHeat, tr(Text::StatusSourceHeating), true};
    }
    return {icon::kOk, color::kMuted, tr(Text::StatusIdle), true};
}

void openMinimalStatus(app::Link link, const app::HomeValues & values) {
    if (values.fault[0]) {
        push(makeFaultPage(values.fault));
    } else if (link == app::Link::WifiFailed && services().settings.load().pin[0]) {
        withPin([] { push(makeSetupPage()); });
    }
}

float roomTemperature(uint8_t hc, const app::HomeValues & values, bool * own) {
    float measured = NAN;
    // Meldet das Display seinen Sensor an die Heizung, käme derselbe Wert von dort bis zu anderthalb Minuten später zurück.
    // Während der Prüfung meldete ein RC300 außerdem einige Sekunden lang 40 °C.
    const app::SensorUse use     = services().remote ? services().remote->use() : app::SensorUse::Display;
    const bool           reports = use == app::SensorUse::Heating || use == app::SensorUse::Checking;
    if ((reports || std::isnan(values.room)) && services().sensor && hc == services().settings.load().circuit) {
        measured = services().sensor->state(lv_tick_get()).temperature;
    }
    if (own) {
        *own = !std::isnan(measured);
    }
    return std::isnan(measured) ? values.room : targetStep() == 1 ? measured * 1.8f + 32 : measured;
}

int32_t CircuitPanel::programHeight() {
    return lv_font_get_line_height(metrics().text) + 5 * metrics().pad;
}

void CircuitPanel::build(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t height, Shape shape, std::function<void()> tapped) {
    shape_   = shape;
    minimal_ = minimal();
    tapped_  = std::move(tapped);
    name_    = nullptr;
    drawn_   = 0;
    if (!kLarge || shape == Shape::Wide) { // kleine Displays kennen nur diese Form
        buildWide(parent, x, y, width, height);
    } else {
        buildCard(parent, x, y, width, height, shape == Shape::Tall);
    }
}

lv_obj_t * CircuitPanel::key(lv_obj_t * parent, const char * text, int direction) {
    return repeatButton(
        parent,
        text,
        direction < 0 ? [](lv_event_t * e) { static_cast<CircuitPanel *>(lv_event_get_user_data(e))->change(-1); }
                      : [](lv_event_t * e) { static_cast<CircuitPanel *>(lv_event_get_user_data(e))->change(1); },
        this);
}

void CircuitPanel::onTap(lv_obj_t * target, bool program) {
    if (minimal_) {
        lv_obj_set_clickable(target, false);
        return;
    }
    lv_obj_add_event_cb(
        target,
        program ? [](lv_event_t * e) {
            auto * self = static_cast<CircuitPanel *>(lv_event_get_user_data(e));
            if (self->hasWeek_ && services().heating.programs()) {
                push(makeProgramPage({self->hc_, app::ProgramId::Kind::Main}, app::List::None));
            } else {
                self->tapped_();
            }
        } : [](lv_event_t * e) { static_cast<CircuitPanel *>(lv_event_get_user_data(e))->tapped_(); },
        LV_EVENT_CLICKED,
        this);
}

void CircuitPanel::buildWide(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t middle) {
    const Metrics & m    = metrics();
    const int32_t   line = lv_font_get_line_height(m.text);

    // Raumtemperatur links, Wunschtemperatur mit großen Tasten rechts
    lv_obj_t * left = box(parent);
    lv_obj_set_pos(left, x + m.pad, y);
    lv_obj_set_size(left, width / 2 - 2 * m.pad, middle);
    roomCaption_ = label(left, "", color::kMuted);
    lv_obj_align(roomCaption_, LV_ALIGN_TOP_LEFT, 2, 0);
    room_ = label(left, "", color::kText, &ui_font_48);
    lv_obj_align(room_, LV_ALIGN_LEFT_MID, 0, line / 2);
    humidity_ = label(left, "", color::kMuted);
    lv_obj_align(humidity_, LV_ALIGN_TOP_RIGHT, -m.pad, 0);

    lv_obj_t * right = box(parent);
    lv_obj_set_pos(right, x + width / 2, y);
    lv_obj_set_size(right, width / 2 - m.pad, middle);
    lv_obj_t * caption = label(right, tr(Text::Target), color::kMuted);
    lv_obj_align(caption, LV_ALIGN_TOP_LEFT, 2, 0);
    target_ = label(right, "", color::kHeat, kLarge ? &ui_font_48 : m.title);
    minus_  = key(right, icon::kMinus, -1);
    plus_   = key(right, icon::kPlus, 1);
    if (kLarge) { // genug Platz, die Zahl zwischen die Tasten zu setzen
        const int32_t inner = width / 2 - m.pad;
        lv_obj_align(caption, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_align(target_, LV_ALIGN_CENTER, 0, line / 2);
        lv_obj_set_width(target_, inner - 2 * 92);
        lv_obj_set_style_text_align(target_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_size(minus_, 92, 92);
        lv_obj_set_size(plus_, 92, 92);
        lv_obj_align(minus_, LV_ALIGN_LEFT_MID, 0, line / 2);
        lv_obj_align(plus_, LV_ALIGN_RIGHT_MID, 0, line / 2);
    } else {
        const int32_t size = middle - lv_font_get_line_height(m.title) - m.pad;
        lv_obj_align(target_, LV_ALIGN_TOP_RIGHT, -2, 0);
        for (lv_obj_t * button : {minus_, plus_}) {
            lv_obj_set_size(button, (width / 2 - 2 * m.pad) / 2, size);
        }
        lv_obj_align(minus_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_obj_align(plus_, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    }

    // Betriebsart, was gerade gilt und bis wann, darunter der heutige Tag
    lv_obj_t * program = card(parent);
    lv_obj_set_pos(program, x + m.pad, y + middle + m.pad);
    lv_obj_set_size(program, width - 2 * m.pad, programHeight());
    lv_obj_set_style_pad_ver(program, m.pad / 2, 0);
    onTap(program, true);
    mode_ = label(program, "", color::kHeat);
    lv_obj_align(mode_, LV_ALIGN_TOP_LEFT, 0, 0);
    until_ = label(program, "");
    lv_obj_align(until_, LV_ALIGN_TOP_RIGHT, 0, 0);
    onEnd();
    unit_     = m.pad;
    barWidth_ = width - 2 * m.pad - 2 * lv_obj_get_style_pad_left(program, LV_PART_MAIN);
    program_  = box(program);
    lv_obj_set_size(program_, LV_PCT(100), 3 * unit_);
    lv_obj_align(program_, LV_ALIGN_BOTTOM_MID, 0, 0);
}

void CircuitPanel::buildCard(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t height, bool tall) {
    const Metrics & m     = metrics();
    const int32_t   line  = lv_font_get_line_height(m.text);
    const int32_t   inner = width - 2 * (m.pad + 2);
    lv_obj_t *      frame = card(parent);
    lv_obj_set_pos(frame, x, y);
    lv_obj_set_size(frame, width, height);
    onTap(frame, false);

    name_ = label(frame, "");
    lv_label_set_long_mode(name_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(name_, tall ? inner : inner * 6 / 10, line);
    lv_obj_align(name_, LV_ALIGN_TOP_LEFT, 0, 0);
    mode_ = label(frame, "", color::kHeat);
    lv_label_set_long_mode(mode_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(mode_, tall ? inner : inner * 4 / 10, line);
    lv_obj_align(mode_, tall ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_RIGHT, 0, tall ? line + 2 : 0);
    lv_obj_set_style_text_align(mode_, tall ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT, 0);

    unit_     = 6;
    barWidth_ = inner;
    program_  = box(frame);
    lv_obj_set_size(program_, inner, 3 * unit_);
    lv_obj_align(program_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_clickable(program_, true);
    lv_obj_set_ext_click_area(program_, m.pad); // die Leiste allein ist für einen Finger zu schmal
    onTap(program_, true);
    until_ = label(frame, "");
    lv_label_set_long_mode(until_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(until_, inner, tall ? 2 * line : line);
    lv_obj_align(until_, LV_ALIGN_BOTTOM_LEFT, 0, -3 * unit_ - 4);
    onEnd();

    minus_  = key(frame, icon::kMinus, -1);
    plus_   = key(frame, icon::kPlus, 1);
    target_ = label(frame, "", color::kHeat, m.title);
    lv_obj_set_style_text_align(target_, LV_TEXT_ALIGN_CENTER, 0);
    for (lv_obj_t * button : {minus_, plus_}) { // heben sich sonst nicht von der Karte ab
        lv_obj_set_style_bg_color(button, lv_color_hex(color::kPressed), 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(color::kMuted), LV_STATE_PRESSED);
    }
    room_ = label(frame, "", color::kText, &ui_font_48);
    if (tall) {
        const int32_t keys  = m.button + 4;
        const int32_t below = -3 * unit_ - 2 * line - 14; // Unterkante der Tasten
        roomCaption_        = label(frame, "", color::kMuted);
        humidity_           = label(frame, "", color::kMuted);
        lv_obj_align(roomCaption_, LV_ALIGN_TOP_LEFT, 0, 2 * line + 16);
        lv_obj_align(humidity_, LV_ALIGN_TOP_RIGHT, 0, 2 * line + 16);
        lv_obj_align(room_, LV_ALIGN_TOP_LEFT, 0, 3 * line + 18);
        lv_obj_set_size(minus_, keys, keys);
        lv_obj_set_size(plus_, keys, keys);
        lv_obj_align(minus_, LV_ALIGN_BOTTOM_LEFT, 0, below);
        lv_obj_align(plus_, LV_ALIGN_BOTTOM_RIGHT, 0, below);
        lv_obj_set_width(target_, inner - 2 * keys);
        lv_obj_align(target_, LV_ALIGN_BOTTOM_MID, 0, below - (keys - lv_font_get_line_height(m.title)) / 2);
    } else {
        // Zwischen Überschrift und Zeile darunter, die Tasten so hoch wie möglich
        const int32_t top    = line + 4;
        const int32_t space  = height - 2 * m.pad - top - line - 3 * unit_ - 10;
        const int32_t keys   = space < m.button ? space : m.button;
        const int32_t number = 74;
        const int32_t middle = top + space / 2;
        roomCaption_ = humidity_ = nullptr;
        lv_obj_align(room_, LV_ALIGN_TOP_LEFT, 0, middle - lv_font_get_line_height(&ui_font_48) / 2);
        lv_obj_set_size(minus_, 54, keys);
        lv_obj_set_size(plus_, 54, keys);
        lv_obj_align(plus_, LV_ALIGN_TOP_RIGHT, 0, middle - keys / 2);
        lv_obj_align(minus_, LV_ALIGN_TOP_RIGHT, -54 - number, middle - keys / 2);
        lv_obj_set_width(target_, number);
        lv_obj_align(target_, LV_ALIGN_TOP_RIGHT, -54, middle - lv_font_get_line_height(m.title) / 2);
    }
}

/// "Minimal" lässt nur vorübergehende Änderungen zu, keine dauerhaften.
bool CircuitPanel::changeable() const {
    return values_.roomTargetWritable && (!minimal_ || values_.untilNextPoint);
}

void CircuitPanel::change(int direction) {
    if (values_.roomTargetWritable && !changeable()) {
        toast(tr(Text::MinimalLocked), color::kWarning);
        return;
    }
    if (!values_.roomTargetWritable || (std::isnan(wanted_) && std::isnan(values_.roomTarget))) {
        toast(tr(Text::TargetLocked), color::kWarning);
        return;
    }
    const float step = targetStep();
    float       base = std::isnan(wanted_) ? values_.roomTarget : wanted_;
    if (isOffTarget(base)) { // aus: von der Raumtemperatur an zählen, nicht von 0
        base = std::isnan(values_.room) ? (step == 1 ? 68 : 20) : values_.room;
    }
    const float low  = fmaxf(std::isnan(values_.roomTargetMin) ? 5 : values_.roomTargetMin, step == 1 ? 41 : 5);
    const float high = fminf(std::isnan(values_.roomTargetMax) ? 99 : values_.roomTargetMax, step == 1 ? 86 : 30);
    wanted_          = fminf(high, fmaxf(low, roundf((base + direction * step) / step) * step));
    changed_         = lv_tick_get();
    unsent_          = true;
    tick(hc_, true);
}

/// Tippen auf "16,5° bis 22:00" hebt die vorübergehende Temperatur auf, siehe showProgram().
void CircuitPanel::onEnd() {
    lv_obj_set_ext_click_area(until_, metrics().pad);
    lv_obj_add_event_cb(until_, [](lv_event_t * e) { static_cast<CircuitPanel *>(lv_event_get_user_data(e))->endTemporary(); }, LV_EVENT_CLICKED, this);
}

void CircuitPanel::endTemporary() {
    const auto end = [hc = hc_, value = values_.endTemporary] {
        app::Item item{};
        snprintf(item.device, sizeof(item.device), "thermostat");
        snprintf(item.name, sizeof(item.name), "hc%u.tempautotemp", hc);
        send(item, value);
    };
    push(makeConfirmPage(tr(Text::EndTemporary), tr(Text::EndTemporaryNote), tr(Text::End), end));
}

void CircuitPanel::written(bool ok) {
    if (inFlight_ && !ok) {
        wanted_ = NAN; // wieder den echten Wert zeigen
    }
    inFlight_ = false;
}

void CircuitPanel::background(uint8_t hc) {
    hc_ = hc;
    if (std::isnan(wanted_)) {
        return;
    }
    app::HeatingService & heating = services().heating;
    const uint32_t        waited  = lv_tick_get() - changed_;
    if (heating.link() != app::Link::Online) {
        wanted_ = NAN; // nicht später ungefragt nachholen
        unsent_ = false;
    } else if (unsent_ && waited >= kSendDelayMs) {
        if (sending()) {
            return; // zuerst muss der laufende Auftrag fertig werden, etwa für einen anderen Heizkreis
        }
        app::Item item{};
        snprintf(item.device, sizeof(item.device), "thermostat");
        snprintf(item.name, sizeof(item.name), "hc%u.seltemp", hc);
        unsent_   = false;
        inFlight_ = send(item, wanted_);
        if (!inFlight_) {
            wanted_ = NAN;
        }
    } else if (!unsent_ && (fabsf(heating.circuit(hc).roomTarget - wanted_) < 0.05f || waited >= kHoldMs)) {
        wanted_ = NAN;
    }
}

void CircuitPanel::tick(uint8_t hc, bool online) {
    const app::Settings settings = services().settings.load();
    hc_                          = hc;
    values_                      = services().heating.circuit(hc);
    char text[96];

    if (name_) {
        circuitName(hc, text, sizeof(text));
        setText(name_, text);
    }
    app::SensorState sensor;
    if (services().sensor && hc == settings.circuit) {
        sensor = services().sensor->state(lv_tick_get());
    }
    bool        own  = false;
    const float room = roomTemperature(hc, values_, &own);
    bool        wide = false; // die Warnung zum Sensor braucht den Platz der Feuchte
    if (roomCaption_) {
        char           use[32];
        app::SensorUse state = sensorUse(use, sizeof(use));
        if (hc != settings.circuit || state == app::SensorUse::Busy) {
            state = app::SensorUse::Display;
        }
        setText(roomCaption_, state != app::SensorUse::Display ? use : own ? tr(Text::SensorOnlyShown) : tr(Text::InRoom));
        setColor(roomCaption_, sensorUseColor(state));
        wide = state == app::SensorUse::Checking || state == app::SensorUse::Failed;
    }
    formatDegrees(room, text, sizeof(text));
    setText(room_, text);
    if (humidity_) {
        const float humidity = std::isnan(values_.humidity) ? sensor.humidity : values_.humidity;
        text[0]              = '\0';
        if (!std::isnan(humidity) && !wide) {
            snprintf(text, sizeof(text), "%s %.0f %%", icon::kWater, static_cast<double>(humidity));
        }
        setText(humidity_, text);
    }
    const float target = std::isnan(wanted_) ? values_.roomTarget : wanted_;
    if (isOffTarget(target)) {
        snprintf(text, sizeof(text), "%s", tr(Text::Off));
    } else {
        formatDegrees(target, text, sizeof(text));
    }
    setText(target_, text);
    const lv_opa_t opacity = changeable() ? LV_OPA_COVER : LV_OPA_30;
    if (lv_obj_get_style_opa(plus_, LV_PART_MAIN) != opacity) {
        lv_obj_set_style_opa(plus_, opacity, 0);
        lv_obj_set_style_opa(minus_, opacity, 0);
    }
    showProgram(online && hc != 0);
}

void CircuitPanel::showProgram(bool normal) {
    app::HeatingService & heating = services().heating;
    const uint32_t        time    = heating.localTime();
    hasWeek_                      = normal && heating.circuitProgram(hc_, week_);
    char text[64];
    char mode[sizeof(values_.mode)];
    snprintf(mode, sizeof(mode), "%s", normal && values_.mode[0] ? values_.mode : "–");
    capitalize(mode);
    snprintf(text, sizeof(text), shape_ == Shape::Wide ? tr(Text::Mode) : "%s", mode);
    setText(mode_, text);
    text[0] = '\0';
    if (normal) {
        programLine(values_, hasWeek_ ? &week_ : nullptr, time, wanted_, text, sizeof(text));
    }
    const bool temporary = values_.untilNextPoint && (values_.overridden || !std::isnan(wanted_));
    const bool canEnd    = text[0] && std::isnan(wanted_) && !std::isnan(values_.endTemporary);
    if (canEnd) {
        char line[sizeof(text) + 8];
        snprintf(line, sizeof(line), "%s %s", icon::kClose, text);
        setText(until_, line);
    } else {
        setText(until_, text);
    }
    lv_obj_set_clickable(until_, canEnd);
    setColor(until_, temporary ? color::kHeat : color::kText);
    drawProgram(time, values_.vacation || strcmp(values_.mode, "auto") != 0, temporary);
    if (shape_ != Shape::Wide) {
        return;
    }
    // Ohne Leiste stehen beide Texte untereinander, ein einzelner in der Mitte
    const bool line = hasWeek_ && time;
    lv_obj_align(mode_, line || text[0] ? LV_ALIGN_TOP_LEFT : LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(until_, line ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void CircuitPanel::drawProgram(uint32_t time, bool resting, bool temporary) {
    // Nur neu aufbauen, wenn sich etwas Sichtbares geändert hat
    uint32_t   sum = 2166136261u;
    const auto mix = [&sum](uint32_t value) { sum = (sum ^ value) * 16777619u; };
    mix(hasWeek_);
    mix(time / 60);
    mix(resting);
    mix(temporary);
    for (const auto & day : week_.days) {
        for (const auto & slot : day) {
            mix(slot.minutes * 256u + slot.value);
        }
    }
    if (sum == drawn_) {
        return;
    }
    drawn_ = sum;
    lv_obj_clean(program_);
    if (!hasWeek_ || time == 0) {
        return;
    }

    const int32_t width = barWidth_;
    const uint8_t today = weekday(time);
    const int32_t now   = static_cast<int32_t>(time / 60 % 1440);
    const auto    part  = [&](int32_t from, int32_t to, uint32_t color) {
        lv_obj_t * piece = box(program_);
        lv_obj_set_pos(piece, from * width / 1440, unit_ / 2);
        lv_obj_set_size(piece, (to - from) * width / 1440, 2 * unit_);
        lv_obj_set_style_bg_opa(piece, resting ? LV_OPA_30 : LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(piece, lv_color_hex(color), 0);
        return piece;
    };
    int32_t                from  = 0;
    int32_t                until = 1440; // Ende des laufenden Abschnitts
    app::WeekProgram::Slot slot;
    bool                   active = week_.current(today, 0, slot);
    while (from < 1440) {
        app::WeekProgram::Slot following;
        uint8_t                ahead = 0;
        const bool             more  = week_.next(today, static_cast<uint16_t>(from), ahead, following) && ahead == 0 && following.minutes < 1440;
        const int32_t          to    = more ? following.minutes : 1440;
        if (active) {
            char mode[12];
            programMode(week_, slot, mode, sizeof(mode));
            part(from, to, modeColor(mode));
        }
        if (now >= from && now < to) {
            until = to;
        }
        if (!more) {
            break;
        }
        from   = to;
        slot   = following;
        active = true;
    }
    if (temporary && !resting) { // so lange gilt die geänderte Temperatur
        lv_obj_t * piece = part(now, until, color::kGood);
        lv_obj_set_style_border_width(piece, 1, 0);
        lv_obj_set_style_border_color(piece, lv_color_hex(color::kText), 0);
    }
    lv_obj_t * marker = box(program_);
    lv_obj_set_size(marker, unit_ / 2 + 1, 3 * unit_);
    lv_obj_set_pos(marker, now * width / 1440 - unit_ / 4, 0);
    lv_obj_set_style_bg_opa(marker, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(marker, lv_color_hex(color::kText), 0);
}

void WaterBar::build(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t height) {
    const Metrics & m = metrics();
    bar_              = card(parent);
    lv_obj_set_pos(bar_, x, y);
    lv_obj_set_size(bar_, width, height);
    lv_obj_set_clickable(bar_, false);
    lv_obj_set_style_pad_ver(bar_, 0, 0);
    lv_obj_set_flex_flow(bar_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar_, m.pad, 0);
    label(bar_, icon::kWater, color::kWater, m.title);
    value_   = label(bar_, "", color::kText, m.title);
    caption_ = label(bar_, "", color::kMuted);
    lv_label_set_long_mode(caption_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_flex_grow(caption_, 1);
    lv_obj_set_height(caption_, lv_font_get_line_height(m.text));
    start_ = button(bar_, tr(Text::WaterOnce), [](lv_event_t *) {
        app::Item item{};
        snprintf(item.device, sizeof(item.device), "boiler");
        snprintf(item.name, sizeof(item.name), "dhw.onetime");
        send(item, "1");
    }, nullptr, color::kWater);
    lv_obj_set_size(start_, LV_SIZE_CONTENT, height - m.pad);
    lv_obj_set_style_pad_hor(start_, m.pad, 0);
    lv_obj_set_hidden(bar_, true);
}

void WaterBar::tick(float temperature, const app::PlantValues & plant) {
    char text[16];
    formatDegrees(temperature, text, sizeof(text));
    setText(value_, text);
    const bool start = plant.canHeatOnce && !plant.heatingOnce;
    const bool named = kLarge || !start; // neben dem Knopf ist auf kleinen Displays kein Platz, Symbol und Knopf sagen es auch
    setText(caption_, !named ? "" : tr(plant.charging || plant.heatingOnce ? Text::WaterHeating : Text::WarmWater));
    lv_obj_set_hidden(start_, !start);
    lv_obj_set_hidden(bar_, !plant.hasHotWater);
}

} // namespace ui
