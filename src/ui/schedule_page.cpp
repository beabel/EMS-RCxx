#include <cstdio>
#include <cstring>

#include "hal/board.h"
#include "ui/logic/schedule.h"
#include "ui/ui.h"

namespace ui {

uint32_t modeColor(const char * mode) {
    float temperature;
    if (!strcmp(mode, "comfort") || !strcmp(mode, "on") || (mode[0] == 'T' && mode[1] > '1') || (parseNumber(mode, temperature) && temperature >= 20)) {
        return color::kHeat;
    }
    return !strcmp(mode, "off") ? color::kMuted : color::kWater;
}

namespace {

constexpr const char * kDayNames[] = {"Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag", "Sonntag"};

Schedule clipboard; // kopierter Tag, bleibt über Seiten hinweg erhalten
char     clipboardOwner[sizeof(app::Item::name)]; // nur im selben Programm einfügen, Stufen und Plätze unterscheiden sich

/// Ein Tag des Zeitprogramms, bei RC30 und RC35 ein einzelner Schaltpunkt.
/// Der Regler nimmt nur einen Punkt je Auftrag an. Gespeichert wird deshalb Platz für Platz.
class SchedulePage : public Page {
  public:
    SchedulePage(const app::Item & item, app::List list)
        : item_(item)
        , list_(list) {
        parseSchedule(item.value, plan_);
        revision_ = services().heating.listRevision();
        // Kennt das Gateway die ganze Woche, geht das Blättern ohne Auftrag an den Regler.
        const app::Program which = strncmp(item.name, "dhw", 3) ? app::Program::Circuit : isCirculation() ? app::Program::Circulation : app::Program::HotWater;
        hasWeek_                 = !strstr(item.name, "switchtime2") && services().heating.program(which, week_);
        if (hasWeek_) {
            const uint32_t time = services().heating.localTime();
            stored_ = plan_ = fromWeek(week_, time ? weekday(time) : 0);
        }
    }

    app::List list() const override {
        return list_;
    }

    void build(lv_obj_t * root) override;
    void tick() override;
    void written(bool ok) override;

  private:
    static constexpr uint32_t kReadTimeoutMs = 40000;

    enum class Busy : uint8_t { No, Selecting, Saving };

    bool isDay() const {
        return plan_.format == Schedule::Format::Day;
    }
    bool isCirculation() const {
        return !strcmp(entityKey(item_), "circswitchtime");
    }

    static SchedulePage * self(lv_event_t * event) {
        return static_cast<SchedulePage *>(lv_event_get_user_data(event));
    }

    /// Linke Taste einer Reihe zählt zurück, rechte vor.
    static int direction(lv_event_t * event) {
        return lv_obj_get_index(lv_event_get_current_target_obj(event)) == 0 ? -1 : 1;
    }

    void buildDay(lv_obj_t * content);
    void buildPoint(lv_obj_t * content);
    void timeline(lv_obj_t * parent);
    void select(int direction);
    void save();
    void sendSlot();
    void changeMode();
    void addPoint();
    void edit(uint8_t index);
    bool locked() const {
        return hasWeek_ && !week_.editable;
    }
    bool readBack(Schedule & out);

    app::Item item_;
    app::List list_;
    Schedule  plan_;
    Schedule  wanted_; ///< Tag oder Punkt, der gerade angefordert ist
    int8_t    editing_   = -1; ///< geöffneter Punkt, -1 = Tagesansicht
    uint8_t   order_[Schedule::kMaxPoints] = {}; ///< Plätze in der Reihenfolge, in der sie geschrieben werden
    uint8_t   writes_    = 0;
    uint8_t   step_      = 0;
    bool      hasWeek_   = false;
    app::WeekProgram week_;
    Schedule  stored_; ///< Tag, wie ihn der Regler kennt
    bool      dirty_     = false;
    Busy      busy_      = Busy::No;
    uint32_t  revision_  = 0;
    uint32_t  busySince_ = 0;
};

void SchedulePage::build(lv_obj_t * root) {
    char text[80];
    formatLabel(item_, text, sizeof(text));
    lv_obj_t * content = frame(root, text);
    if (plan_.format == Schedule::Format::Unknown) {
        paragraph(content, "Das Gateway hat dieses Zeitprogramm noch nicht gelesen oder meldet es in einem unbekannten Aufbau.");
        paragraph(content, item_.value, color::kMuted);
    } else if (busy_ != Busy::No) {
        paragraph(content, busy_ == Busy::Saving ? "Wird gespeichert ..." : "Wird gelesen ...");
    } else if (!isDay() || editing_ >= 0) {
        buildPoint(content);
    } else {
        buildDay(content);
    }
}

void SchedulePage::timeline(lv_obj_t * parent) {
    const int32_t width = hal::BOARD.width - 2 * metrics().pad;
    lv_obj_t *    line  = card(parent);
    lv_obj_set_clickable(line, false);
    lv_obj_set_size(line, LV_PCT(100), metrics().pad * 2);
    lv_obj_set_style_pad_all(line, 0, 0);
    lv_obj_set_style_radius(line, 3, 0);
    for (uint8_t i = 0; i < plan_.count; i++) {
        if (plan_.points[i].minutes == Schedule::kEmpty) {
            continue;
        }
        uint8_t after = static_cast<uint8_t>(i + 1);
        while (after < plan_.count && plan_.points[after].minutes == Schedule::kEmpty) {
            after++;
        }
        const int32_t start = plan_.points[i].minutes * width / 1440;
        const int32_t end   = after < plan_.count ? plan_.points[after].minutes * width / 1440 : width;
        lv_obj_t *    part  = box(line);
        lv_obj_set_pos(part, start, 0);
        lv_obj_set_size(part, end - start, LV_PCT(100));
        lv_obj_set_style_bg_opa(part, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(part, lv_color_hex(modeColor(plan_.points[i].mode)), 0);
    }
}

void SchedulePage::buildDay(lv_obj_t * content) {
    const Metrics & m = metrics();
    lv_obj_set_style_pad_row(content, m.pad - 1, 0);

    lv_obj_t * days = bar(content);
    lv_obj_t * back = button(days, icon::kLeft, [](lv_event_t * e) { self(e)->select(-1); }, this);
    lv_obj_t * name = label(days, kDayNames[plan_.day], color::kText, m.title);
    lv_obj_t * next = button(days, icon::kRight, [](lv_event_t * e) { self(e)->select(1); }, this);
    lv_obj_set_width(back, m.button * 3 / 2);
    lv_obj_set_flex_grow(name, 1);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(next, m.button * 3 / 2);
    timeline(content);

    lv_obj_t * grid = box(content);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(grid, 4, 0);
    const int32_t width = (hal::BOARD.width - 2 * m.pad - 4) / 2;
    const int32_t high  = m.button - 8;
    for (uint8_t i = 0; i < plan_.count; i++) {
        const SwitchPoint & point = plan_.points[i];
        lv_obj_t *          chip  = button(
            grid,
            "",
            [](lv_event_t * e) {
                self(e)->edit(static_cast<uint8_t>(lv_obj_get_index(lv_event_get_current_target_obj(e))));
            },
            this);
        if (point.minutes == Schedule::kEmpty) {
            lv_label_set_text_fmt(lv_obj_get_child(chip, 0), "frei  %s", modeName(point.mode));
            lv_obj_set_style_text_color(lv_obj_get_child(chip, 0), lv_color_hex(color::kMuted), 0);
        } else {
            lv_label_set_text_fmt(lv_obj_get_child(chip, 0), "%02u:%02u  %s", point.minutes / 60, point.minutes % 60, modeName(point.mode));
        }
        lv_obj_set_size(chip, width, high);
        lv_obj_set_style_border_width(chip, 3, 0);
        lv_obj_set_style_border_side(chip, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_color(chip, lv_color_hex(modeColor(point.mode)), 0);
    }
    if (!locked() && plan_.count < Schedule::kMaxPoints) {
        lv_obj_t * add = button(grid, "", [](lv_event_t * e) { self(e)->addPoint(); }, this);
        lv_label_set_text_fmt(lv_obj_get_child(add, 0), "+ Zeit (%u von %u)", plan_.count, Schedule::kMaxPoints);
        lv_obj_set_size(add, width, high);
    }
    if (locked()) {
        paragraph(content, "Dieses Programm lässt sich über EMS-ESP nur ansehen.", color::kMuted);
        return;
    }
    if (plan_.fixedSlots) {
        paragraph(content, "Der Regler gibt die Stufen fest vor.", color::kMuted);
    } else if (plan_.count == Schedule::kMaxPoints) {
        paragraph(content, "Höchstens 6 Zeiten je Tag möglich", color::kMuted);
    }

    lv_obj_t * actions = bar(content);
    lv_obj_t * copy    = button(
        actions,
        icon::kCopy,
        [](lv_event_t * e) {
            clipboard = self(e)->plan_;
            snprintf(clipboardOwner, sizeof(clipboardOwner), "%s", self(e)->item_.name);
            toast("Tag kopiert. Anderen Tag wählen und einfügen", color::kGood);
            rebuild();
        },
        this);
    lv_obj_set_width(copy, m.button * 3 / 2);
    if (clipboard.format == Schedule::Format::Day && clipboard.day != plan_.day && clipboard.fixedSlots == plan_.fixedSlots && !strcmp(clipboardOwner, item_.name)) {
        lv_obj_t * paste = button(
            actions,
            icon::kPaste,
            [](lv_event_t * e) {
                const uint8_t day   = self(e)->plan_.day;
                self(e)->plan_      = clipboard;
                self(e)->plan_.day  = day;
                self(e)->dirty_     = true;
                rebuild();
            },
            this);
        lv_obj_set_width(paste, m.button * 3 / 2);
    }
    lv_obj_t * store = button(actions, "Speichern", [](lv_event_t * e) { self(e)->save(); }, this, dirty_ ? color::kHeat : color::kCard);
    lv_obj_set_flex_grow(store, 1);
}

void SchedulePage::buildPoint(lv_obj_t * content) {
    const Metrics & m     = metrics();
    const uint8_t   index = editing_ >= 0 ? static_cast<uint8_t>(editing_) : 0;
    SwitchPoint &   point = plan_.points[index];

    const auto stepper = [&](const char * text, lv_event_cb_t change) {
        lv_obj_t * line = bar(content);
        lv_obj_t * less = repeatButton(line, icon::kLeft, change, this);
        lv_obj_t * name = label(line, text, color::kText, m.title);
        lv_obj_t * more = repeatButton(line, icon::kRight, change, this);
        lv_obj_set_width(less, m.button * 3 / 2);
        lv_obj_set_width(more, m.button * 3 / 2);
        lv_obj_set_flex_grow(name, 1);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        return name;
    };
    char text[32];
    if (!isDay()) {
        snprintf(text, sizeof(text), "Punkt %u von %u", plan_.number + 1, Schedule::kMaxNumbers);
        stepper(text, [](lv_event_t * e) {
            if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
                self(e)->select(direction(e));
            }
        });
        if (plan_.count == 0) {
            paragraph(content, "Dieser Platz ist frei.", color::kMuted);
            lv_obj_t * line = bar(content);
            lv_obj_set_flex_grow(button(
                                     line,
                                     "Schaltpunkt anlegen",
                                     [](lv_event_t * e) {
                                         self(e)->plan_.count     = 1;
                                         self(e)->plan_.points[0] = {6 * 60, "on"};
                                         self(e)->dirty_          = true;
                                         rebuild();
                                     },
                                     this),
                                 1);
            return;
        }
        stepper(kDayNames[plan_.day], [](lv_event_t * e) {
            self(e)->plan_.day = static_cast<uint8_t>((self(e)->plan_.day + 7 + direction(e)) % 7);
            self(e)->dirty_    = true;
            lv_label_set_text(lv_obj_get_child(lv_obj_get_parent(lv_event_get_current_target_obj(e)), 1), kDayNames[self(e)->plan_.day]);
        });
    }

    snprintf(text, sizeof(text), "%02u:%02u Uhr", point.minutes / 60, point.minutes % 60);
    stepper(text, [](lv_event_t * e) {
        SchedulePage * page = self(e);
        SwitchPoint &  edit = page->plan_.points[page->editing_ >= 0 ? page->editing_ : 0];
        const int      step = page->plan_.minuteStep();
        const int      next = (edit.minutes / step * step + 1440 + direction(e) * step) % 1440;
        uint16_t       low;
        uint16_t       high;
        if (page->plan_.fixedSlots && (!fixedRange(page->plan_, static_cast<uint8_t>(page->editing_), low, high) || next < low || next > high)) {
            toast("Die Uhrzeiten müssen aufsteigen", color::kWarning);
            return;
        }
        edit.minutes        = static_cast<uint16_t>(next);
        page->dirty_        = true;
        lv_label_set_text_fmt(lv_obj_get_child(lv_obj_get_parent(lv_event_get_current_target_obj(e)), 1), "%02u:%02u Uhr", edit.minutes / 60, edit.minutes % 60);
    });

    lv_obj_t * line = bar(content);
    lv_obj_t * mode = button(line, modeName(point.mode), [](lv_event_t * e) { self(e)->changeMode(); }, this, modeColor(point.mode));
    lv_obj_set_flex_grow(mode, 1);
    if (isDay()) {
        paragraph(content, plan_.fixedSlots ? "Die Stufe liegt bei diesem Regler fest." : "Antippen wechselt die Stufe.", color::kMuted);
    }

    lv_obj_t * spacer = box(content);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_t * actions = bar(content);
    lv_obj_t * remove  = button(
        actions,
        icon::kTrash,
        [](lv_event_t * e) {
            SchedulePage * page = self(e);
            Schedule &     plan = page->plan_;
            page->dirty_        = true;
            if (plan.fixedSlots) {
                plan.points[page->editing_].minutes = Schedule::kEmpty;
                page->editing_                      = -1;
                rebuild();
            } else if (page->isDay()) {
                for (uint8_t i = static_cast<uint8_t>(page->editing_); i + 1 < plan.count; i++) {
                    plan.points[i] = plan.points[i + 1];
                }
                plan.count--;
                page->editing_ = -1;
                rebuild();
            } else {
                plan.count = 0;
                page->save();
            }
        },
        this);
    lv_obj_set_width(remove, m.button * 3 / 2);
    lv_obj_t * done = button(
        actions,
        isDay() ? "Übernehmen" : "Speichern",
        [](lv_event_t * e) {
            SchedulePage * page = self(e);
            if (page->isDay()) {
                sortPoints(page->plan_);
                page->editing_ = -1;
                rebuild();
            } else {
                page->save();
            }
        },
        this,
        color::kHeat);
    lv_obj_set_flex_grow(done, 1);
}

void SchedulePage::edit(uint8_t index) {
    if (locked()) {
        return;
    }
    SwitchPoint & point = plan_.points[index];
    if (point.minutes == Schedule::kEmpty) {
        uint16_t low;
        uint16_t high;
        if (!fixedRange(plan_, index, low, high)) {
            toast("Zwischen den Nachbarzeiten ist kein Platz", color::kWarning);
            return;
        }
        point.minutes = low + 45 < high ? static_cast<uint16_t>(low + 45) : low;
        dirty_        = true;
    }
    editing_ = static_cast<int8_t>(index);
    rebuild();
}

void SchedulePage::addPoint() {
    const bool     first = plan_.count == 0;
    const uint16_t after = first ? 5 * 60 : plan_.points[plan_.count - 1].minutes;
    SwitchPoint &  point = plan_.points[plan_.count];
    point.minutes        = after + 60 <= 23 * 60 ? after + 60 : 23 * 60;
    const char * mode    = isCirculation() ? "on" : !first ? plan_.points[plan_.count - 1].mode : hasWeek_ && week_.absolute ? "20.0" : "comfort";
    if (&point.mode[0] != mode) {
        snprintf(point.mode, sizeof(point.mode), "%s", mode);
    }
    editing_ = static_cast<int8_t>(plan_.count++);
    dirty_   = true;
    rebuild();
}

void SchedulePage::changeMode() {
    if (plan_.fixedSlots) {
        return;
    }
    constexpr const char * levels[]   = {"comfort", "eco", "off"};
    constexpr const char * switches[] = {"on", "off"};
    constexpr const char * steps[]    = {"T1", "T2", "T3", "T4"};

    SwitchPoint & point = plan_.points[editing_ >= 0 ? editing_ : 0];
    const auto    next  = [&point](const char * const * names, size_t count) {
        size_t i = 0;
        while (i < count && strcmp(names[i], point.mode) != 0) {
            i++;
        }
        snprintf(point.mode, sizeof(point.mode), "%s", names[(i + 1) % count]);
    };
    float temperature;
    if (parseNumber(point.mode, temperature)) { // Schaltzeiten mit Temperatur statt Stufe
        temperature = temperature >= 25 ? 15 : temperature + 0.5f;
        snprintf(point.mode, sizeof(point.mode), "%.1f", static_cast<double>(temperature));
    } else if (point.mode[0] == 'T') {
        next(steps, 4);
    } else if (!isDay() || isCirculation() || !strcmp(point.mode, "on")) {
        next(switches, 2);
    } else {
        next(levels, 3);
    }
    dirty_ = true;
    rebuild();
}

void SchedulePage::select(int direction) {
    if (dirty_) {
        toast("Bitte zuerst speichern oder mit Zurück verwerfen", color::kWarning);
        return;
    }
    if (hasWeek_) {
        stored_ = plan_ = fromWeek(week_, static_cast<uint8_t>((plan_.day + 7 + direction) % 7));
        rebuild();
        return;
    }
    wanted_ = plan_;
    if (isDay()) {
        wanted_.day = static_cast<uint8_t>((plan_.day + 7 + direction) % 7);
    } else {
        wanted_.number = static_cast<uint8_t>((plan_.number + Schedule::kMaxNumbers + direction) % Schedule::kMaxNumbers);
    }
    char text[8];
    formatSelect(wanted_, text, sizeof(text));
    if (send(item_, text, true)) {
        busy_      = Busy::Selecting;
        busySince_ = 0; // zählt erst, wenn das Gateway den Auftrag angenommen hat
        revision_  = services().heating.listRevision();
        rebuild();
    }
}

void SchedulePage::save() {
    if (hasDuplicateTimes(plan_)) {
        toast("Zwei Schaltzeiten liegen auf derselben Uhrzeit", color::kWarning);
        return;
    }
    if (!dirty_ || locked()) {
        pop();
        return;
    }
    step_   = 0;
    writes_ = isDay() ? writeOrder(stored_, plan_, order_) : 1;
    if (writes_ == 0) {
        pop();
        return;
    }
    sendSlot();
}

void SchedulePage::sendSlot() {
    char text[32];
    if (formatPoint(plan_, order_[step_], text, sizeof(text)) && send(item_, text, true)) {
        busy_ = Busy::Saving;
    } else {
        busy_ = Busy::No;
    }
    rebuild();
}

void SchedulePage::written(bool ok) {
    if (!ok) {
        if (busy_ == Busy::Saving && step_ > 0) {
            toast("Nur ein Teil wurde gespeichert. Bitte erneut speichern", color::kError);
        }
        busy_ = Busy::No;
        rebuild();
        return;
    }
    busySince_ = lv_tick_get();
    if (busy_ != Busy::Saving) {
        return;
    }
    if (++step_ < writes_) {
        sendSlot();
        return;
    }
    busy_  = Busy::No;
    dirty_ = false;
    if (hasWeek_) {
        toWeek(plan_, week_);
        stored_ = plan_;
    }
    toast("Gespeichert", color::kGood);
    rebuild();
}

bool SchedulePage::readBack(Schedule & out) {
    app::HeatingService & heating = services().heating;
    app::Item             item;
    for (size_t i = 0; i < heating.listSize(); i++) {
        if (heating.item(i, item) && !strcmp(item.name, item_.name) && !strcmp(item.device, item_.device)) {
            return parseSchedule(item.value, out);
        }
    }
    return false;
}

void SchedulePage::tick() {
    if (busy_ != Busy::Selecting || busySince_ == 0) {
        return;
    }
    Schedule   read;
    const bool arrived = services().heating.listRevision() != revision_ && readBack(read)
                         && (isDay() ? read.day == wanted_.day : read.number == wanted_.number);
    if (arrived) {
        plan_ = read;
    } else if (lv_tick_get() - busySince_ < kReadTimeoutMs) {
        return;
    } else {
        toast("Nicht gelesen. Bitte noch einmal versuchen", color::kWarning);
    }
    revision_  = services().heating.listRevision();
    busySince_ = 0;
    busy_      = Busy::No;
    rebuild();
}

} // namespace

Page * makeSchedulePage(const app::Item & item, app::List list) {
    return new SchedulePage(item, list);
}

} // namespace ui
