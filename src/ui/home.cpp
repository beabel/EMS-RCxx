#include <cstdio>
#include <cstring>

#include "hal/board.h"
#include "ui/logic/schedule.h"
#include "ui/ui.h"

namespace ui {

const char * linkText(app::Link link) {
    switch (link) {
    case app::Link::NotConfigured:
        return "Noch nicht eingerichtet";
    case app::Link::WifiConnecting:
        return "Verbindung wird aufgebaut ...";
    case app::Link::WifiFailed:
        return "Kein WLAN. Name und Passwort prüfen";
    case app::Link::GatewayUnreachable:
        return "Gateway nicht erreichbar";
    case app::Link::Unauthorized:
        return "API-Schlüssel fehlt oder ist falsch";
    case app::Link::UnsupportedFirmware:
        return "EMS-ESP zu alt, nötig ist 3.7";
    case app::Link::Online:
        return "Verbunden";
    }
    return "";
}

namespace {

class HomePage : public Page {
  public:
    void build(lv_obj_t * root) override;
    void tick() override;
    void background() override;

    void written(bool ok) override {
        if (!ok) {
            wanted_ = NAN; // wieder den echten Wert zeigen
        }
    }

  private:
    static constexpr uint32_t kSendDelayMs = 1500;  // erst senden, wenn niemand mehr tippt
    static constexpr uint32_t kHoldMs      = 45000; // so lange kann es dauern, bis das Gateway den neuen Wert meldet

    void change(int direction);
    void showProgram(bool normal);
    void drawProgram(uint32_t time, bool resting, bool temporary);
    void openStatus();

    float    wanted_  = NAN; ///< am Display gewählt, vom Gateway noch nicht bestätigt
    bool     unsent_  = false;
    uint32_t changed_ = 0;
    app::HomeValues values_;

    lv_obj_t * clock_;
    lv_obj_t * name_;
    lv_obj_t * link_;
    lv_obj_t * room_;
    lv_obj_t * roomCaption_;
    lv_obj_t * humidity_;
    lv_obj_t * target_;
    lv_obj_t * minus_;
    lv_obj_t * plus_;
    lv_obj_t * status_;
    lv_obj_t * statusIcon_;
    lv_obj_t * statusText_;
    app::WeekProgram week_;
    bool             hasWeek_ = false;
    uint32_t         drawn_   = 0; ///< Prüfsumme der gezeichneten Leiste
    lv_obj_t *       program_;
    lv_obj_t *       until_;
    lv_obj_t * mode_;
    lv_obj_t * outdoor_;
};

float targetStep() {
    core::SystemInfo info;
    return services().heating.system(info) && info.fahrenheit ? 1.0f : 0.5f;
}

void formatDegrees(float value, char * out, size_t size) {
    if (std::isnan(value)) {
        snprintf(out, size, "–");
        return;
    }
    formatNumber(targetStep() == 1 ? roundf(value) : value, targetStep(), "", out, size);
    const size_t length = strlen(out);
    snprintf(out + length, size - length, "°");
}

void HomePage::build(lv_obj_t * root) {
    const Metrics & m     = metrics();
    const int32_t   width = hal::BOARD.width;
    const int32_t   high  = hal::BOARD.height;
    const int32_t   line  = lv_font_get_line_height(m.text);
    const int32_t   tiles = high * 18 / 100;

    clock_ = label(root, "", color::kMuted);
    lv_obj_align(clock_, LV_ALIGN_TOP_LEFT, m.pad, m.pad);
    name_ = label(root, "", color::kMuted);
    lv_obj_align(name_, LV_ALIGN_TOP_MID, 0, m.pad);
    link_ = label(root, "", color::kMuted);
    lv_obj_align(link_, LV_ALIGN_TOP_RIGHT, -m.pad, m.pad);

    // Raumtemperatur links, Wunschtemperatur mit großen Tasten rechts
    const int32_t top    = line + 2 * m.pad;
    const int32_t status = line + 2 * m.pad;
    const int32_t plan   = line + 5 * m.pad;
    const int32_t middle = high - top - plan - status - tiles - 4 * m.pad;

    lv_obj_t * left = box(root);
    lv_obj_set_pos(left, m.pad, top);
    lv_obj_set_size(left, width / 2 - 2 * m.pad, middle);
    roomCaption_ = label(left, "", color::kMuted);
    lv_obj_align(roomCaption_, LV_ALIGN_TOP_LEFT, 2, 0);
    room_ = label(left, "", color::kText, &ui_font_48);
    lv_obj_align(room_, LV_ALIGN_LEFT_MID, 0, line / 2);
    humidity_ = label(left, "", color::kMuted);
    lv_obj_align(humidity_, LV_ALIGN_TOP_RIGHT, -m.pad, 0);

    lv_obj_t * right = box(root);
    lv_obj_set_pos(right, width / 2, top);
    lv_obj_set_size(right, width / 2 - m.pad, middle);
    lv_obj_t * caption = label(right, "Wunsch", color::kMuted);
    lv_obj_align(caption, LV_ALIGN_TOP_LEFT, 2, 0);
    target_ = label(right, "", color::kHeat, m.title);
    lv_obj_align(target_, LV_ALIGN_TOP_RIGHT, -2, 0);
    const int32_t size = middle - lv_font_get_line_height(m.title) - m.pad;
    minus_             = repeatButton(right, icon::kMinus, [](lv_event_t * e) { static_cast<HomePage *>(lv_event_get_user_data(e))->change(-1); }, this);
    plus_              = repeatButton(right, icon::kPlus, [](lv_event_t * e) { static_cast<HomePage *>(lv_event_get_user_data(e))->change(1); }, this);
    for (lv_obj_t * key : {minus_, plus_}) {
        lv_obj_set_size(key, (width / 2 - 2 * m.pad) / 2, size);
    }
    lv_obj_align(minus_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_align(plus_, LV_ALIGN_BOTTOM_RIGHT, 0, 0);

    // Betriebsart, was gerade gilt und bis wann, darunter der heutige Tag
    lv_obj_t * program = card(root);
    lv_obj_set_pos(program, m.pad, top + middle + m.pad);
    lv_obj_set_size(program, width - 2 * m.pad, plan);
    lv_obj_set_style_pad_ver(program, m.pad / 2, 0);
    lv_obj_add_event_cb(program, [](lv_event_t * e) { static_cast<HomePage *>(lv_event_get_user_data(e))->openStatus(); }, LV_EVENT_CLICKED, this);
    mode_ = label(program, "", color::kHeat);
    lv_obj_align(mode_, LV_ALIGN_TOP_LEFT, 0, 0);
    until_ = label(program, "");
    lv_obj_align(until_, LV_ALIGN_TOP_RIGHT, 0, 0);
    program_ = box(program);
    lv_obj_set_size(program_, LV_PCT(100), 3 * m.pad);
    lv_obj_align(program_, LV_ALIGN_BOTTOM_MID, 0, 0);
    drawn_ = 0;

    status_ = card(root);
    lv_obj_set_pos(status_, m.pad, top + middle + plan + 2 * m.pad);
    lv_obj_set_size(status_, width - 2 * m.pad, status);
    lv_obj_set_style_pad_ver(status_, 0, 0);
    lv_obj_set_flex_flow(status_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(status_, [](lv_event_t * e) { static_cast<HomePage *>(lv_event_get_user_data(e))->openStatus(); }, LV_EVENT_CLICKED, this);
    statusIcon_ = label(status_, "");
    statusText_ = label(status_, "");
    lv_label_set_long_mode(statusText_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_flex_grow(statusText_, 1);
    lv_obj_set_height(statusText_, line);
    outdoor_ = label(status_, "", color::kMuted);

    const struct {
        const char * icon;
        const char * text;
        uint32_t     color;
    } items[] = {{icon::kFire, "Heizung", color::kHeat}, {icon::kWater, "Wasser", color::kWater}, {icon::kHoliday, "Urlaub", color::kGood}, {icon::kSettings, "Mehr", color::kMuted}};
    lv_obj_t * row = bar(root);
    lv_obj_set_size(row, width - 2 * m.pad, tiles);
    lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -m.pad);
    for (const auto & item : items) {
        lv_obj_t * tile = card(row);
        lv_obj_set_flex_grow(tile, 1);
        lv_obj_set_height(tile, LV_PCT(100));
        lv_obj_set_style_pad_all(tile, m.pad / 4, 0);
        lv_obj_align(label(tile, item.icon, item.color, &ui_font_20), LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_align(label(tile, item.text), LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_add_event_cb(
            tile,
            [](lv_event_t * event) {
                switch (lv_obj_get_index(lv_event_get_current_target_obj(event))) {
                case 0:
                    return push(makeEntityListPage(app::List::Circuit, "Heizung"));
                case 1:
                    return push(makeEntityListPage(app::List::HotWater, "Warmwasser"));
                case 2:
                    return push(makeEntityListPage(app::List::Holiday, "Urlaub"));
                default:
                    return push(makeSettingsPage());
                }
            },
            LV_EVENT_CLICKED,
            nullptr);
    }
    tick();
}

void HomePage::change(int direction) {
    if (!values_.roomTargetWritable || (std::isnan(wanted_) && std::isnan(values_.roomTarget))) {
        toast("Die Temperatur lässt sich gerade nicht ändern", color::kWarning);
        return;
    }
    const float step = targetStep();
    const float base = std::isnan(wanted_) ? values_.roomTarget : wanted_;
    const float low  = fmaxf(std::isnan(values_.roomTargetMin) ? 5 : values_.roomTargetMin, step == 1 ? 41 : 5);
    const float high = fminf(std::isnan(values_.roomTargetMax) ? 99 : values_.roomTargetMax, step == 1 ? 86 : 30);
    wanted_          = fminf(high, fmaxf(low, roundf((base + direction * step) / step) * step));
    changed_         = lv_tick_get();
    unsent_          = true;
    tick();
}

void HomePage::openStatus() {
    const app::Settings settings = services().settings.load();
    if (services().heating.link() != app::Link::Online) {
        push(makeSetupPage());
    } else if (settings.circuit == 0) {
        push(makeCircuitPage());
    } else if (values_.fault[0]) {
        push(makeConfirmPage("Störung", values_.fault, "Verstanden", pop, color::kCard));
    } else {
        push(makeEntityListPage(app::List::Circuit, "Heizung"));
    }
}

/// Sendet die gewählte Temperatur, auch wenn inzwischen eine andere Seite offen ist.
void HomePage::background() {
    if (std::isnan(wanted_)) {
        return;
    }
    app::HeatingService & heating = services().heating;
    const uint32_t        waited  = lv_tick_get() - changed_;
    if (heating.link() != app::Link::Online) {
        wanted_ = NAN; // nicht später ungefragt nachholen
        unsent_ = false;
    } else if (unsent_ && waited >= kSendDelayMs) {
        app::Item item{};
        snprintf(item.device, sizeof(item.device), "thermostat");
        snprintf(item.name, sizeof(item.name), "hc%u.seltemp", services().settings.load().circuit);
        unsent_ = false;
        if (!send(item, wanted_)) {
            wanted_ = NAN;
        }
    } else if (!unsent_ && (fabsf(heating.home().roomTarget - wanted_) < 0.05f || waited >= kHoldMs)) {
        wanted_ = NAN;
    }
}

void HomePage::tick() {
    app::HeatingService & heating  = services().heating;
    const app::Link       link     = heating.link();
    const app::Settings   settings = services().settings.load();
    values_                        = heating.home();
    char text[96];

    const uint32_t time = heating.localTime();
    text[0]             = '\0';
    if (time) {
        const unsigned minutes = time / 60 % 1440;
        snprintf(text, sizeof(text), "%02u:%02u", minutes / 60, minutes % 60);
    }
    setText(clock_, text);
    if (settings.circuit) {
        snprintf(text, sizeof(text), "Heizkreis %u", settings.circuit);
    }
    setText(name_, settings.circuit ? text : "");
    setText(link_, link == app::Link::Online ? icon::kWifi : icon::kOffline);

    // Meldet das Gateway keine Raumtemperatur, zeigt das Display die des eigenen Sensors.
    app::SensorState sensor;
    if (services().sensor) {
        sensor = services().sensor->state(lv_tick_get());
    }
    const bool own = std::isnan(values_.room) && !std::isnan(sensor.temperature);
    setText(roomCaption_, own ? "Raumsensor" : "Im Raum");
    formatDegrees(own ? (targetStep() == 1 ? sensor.temperature * 1.8f + 32 : sensor.temperature) : values_.room, text, sizeof(text));
    setText(room_, text);
    const float humidity = std::isnan(values_.humidity) ? sensor.humidity : values_.humidity;
    text[0] = '\0';
    if (!std::isnan(humidity)) {
        snprintf(text, sizeof(text), "%s %.0f %%", icon::kWater, static_cast<double>(humidity));
    }
    setText(humidity_, text);
    formatDegrees(std::isnan(wanted_) ? values_.roomTarget : wanted_, text, sizeof(text));
    setText(target_, text);
    const lv_opa_t opacity = values_.roomTargetWritable ? LV_OPA_COVER : LV_OPA_30;
    if (lv_obj_get_style_opa(plus_, LV_PART_MAIN) != opacity) {
        lv_obj_set_style_opa(plus_, opacity, 0);
        lv_obj_set_style_opa(minus_, opacity, 0);
    }

    const char * symbol      = icon::kOk;
    uint32_t     symbolColor = color::kMuted;
    const char * message     = "Heizung ruht";
    bool         normal      = false;
    if (link != app::Link::Online) {
        symbol      = icon::kOffline;
        symbolColor = color::kWarning;
        message     = linkText(link);
    } else if (settings.circuit == 0) {
        symbol      = icon::kInfo;
        symbolColor = color::kWarning;
        message     = "Bitte Heizkreis wählen";
    } else if (values_.fault[0]) {
        symbol      = icon::kWarning;
        symbolColor = color::kError;
        message     = values_.fault;
    } else {
        normal = true;
        if (values_.heating) {
            symbol      = icon::kFire;
            symbolColor = color::kHeat;
            message     = "Heizt gerade";
        }
    }
    setText(statusIcon_, symbol);
    lv_obj_set_style_text_color(statusIcon_, lv_color_hex(symbolColor), 0);
    setText(statusText_, message);
    showProgram(link == app::Link::Online && settings.circuit != 0);
    text[0] = '\0';
    if (normal && !std::isnan(values_.outdoor)) {
        char degrees[12];
        formatDegrees(values_.outdoor, degrees, sizeof(degrees));
        snprintf(text, sizeof(text), "Außen %s", degrees);
    }
    setText(outdoor_, text);
}

void HomePage::showProgram(bool normal) {
    app::HeatingService & heating = services().heating;
    const uint32_t        time    = heating.localTime();
    hasWeek_                      = normal && heating.program(app::Program::Circuit, week_);
    char text[64];
    char mode[sizeof(values_.mode)];
    snprintf(mode, sizeof(mode), "%s", normal && values_.mode[0] ? values_.mode : "–");
    capitalize(mode);
    snprintf(text, sizeof(text), "Betriebsart: %s", mode);
    setText(mode_, text);
    text[0] = '\0';
    if (normal) {
        programLine(values_, hasWeek_ ? &week_ : nullptr, time, wanted_, text, sizeof(text));
    }
    setText(until_, text);
    // Ohne Leiste stehen beide Texte untereinander, ein einzelner in der Mitte
    const bool line = hasWeek_ && time;
    lv_obj_align(mode_, line || text[0] ? LV_ALIGN_TOP_LEFT : LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(until_, line ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_BOTTOM_LEFT, 0, 0);
    const bool temporary = values_.untilNextPoint && (values_.overridden || !std::isnan(wanted_));
    lv_obj_set_style_text_color(until_, lv_color_hex(temporary ? color::kHeat : color::kText), 0);
    drawProgram(time, values_.vacation || strcmp(values_.mode, "auto") != 0, temporary);
}

void HomePage::drawProgram(uint32_t time, bool resting, bool temporary) {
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

    const Metrics & m     = metrics();
    const int32_t   width = hal::BOARD.width - 2 * m.pad - 2 * lv_obj_get_style_pad_left(lv_obj_get_parent(program_), LV_PART_MAIN);
    const uint8_t   today = weekday(time);
    const int32_t   now   = static_cast<int32_t>(time / 60 % 1440);
    const auto      part  = [&](int32_t from, int32_t to, uint32_t color) {
        lv_obj_t * piece = box(program_);
        lv_obj_set_pos(piece, from * width / 1440, m.pad / 2);
        lv_obj_set_size(piece, (to - from) * width / 1440, 2 * m.pad);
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
    lv_obj_set_size(marker, m.pad / 2 + 1, 3 * m.pad);
    lv_obj_set_pos(marker, now * width / 1440 - m.pad / 4, 0);
    lv_obj_set_style_bg_opa(marker, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(marker, lv_color_hex(color::kText), 0);
}

} // namespace

Page * makeHomePage() {
    return new HomePage;
}

} // namespace ui
