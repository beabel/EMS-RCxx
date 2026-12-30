#include <cstdio>
#include <cstring>

#include "ui/logic/schedule.h"
#include "ui/logic/view_rules.h"
#include "ui/logic/texts.h"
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

// Ohne bekannte Woche muss der Regler jeden Tag erst anzeigen. Dann geht Kopieren nur Tag für Tag.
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
        app::HeatingService & heating = services().heating;
        const uint8_t         hc      = circuitOf(item.name);
        hasWeek_                      = !strstr(item.name, "switchtime2")
                   && (hc ? heating.circuitProgram(hc, week_) : heating.program(isCirculation() ? app::Program::Circulation : app::Program::HotWater, week_));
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
    bool leavable() const override { // sonst blieben die übrigen Schaltpunkte ungespeichert
        return busy_ != Busy::Saving;
    }
    void written(bool ok) override;

  private:
    static constexpr uint32_t kReadTimeoutMs = 40000;
    static constexpr uint32_t kPauseMs       = 20000; ///< Das Gateway zählt Änderungen je Minute
    static constexpr uint8_t  kMaxWaits      = 4; ///< ohne einen einzigen Erfolg dazwischen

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
    void timeline(lv_obj_t * parent, const Schedule & plan, int32_t width) const;
    void buildWeek(lv_obj_t * parent, int32_t width);
    void selectDay(uint8_t day);
    void select(int direction);
    void save();
    bool nextDay();
    void endCopy();
    void sendSlot();
    void buildCopy(lv_obj_t * content);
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
    bool      copying_   = false; ///< Auswahl der Tage, die plan_ übernehmen
    uint8_t   copyDays_  = 0;     ///< Bit 0 = Montag
    uint8_t   shownDay_  = 0;     ///< Tag, der nach dem Kopieren wieder zu sehen ist
    bool      waiting_   = false;
    uint8_t   waits_     = 0;     ///< Pausen, weil das Gateway keine weiteren Änderungen annahm
    Busy      busy_      = Busy::No;
    uint32_t  revision_  = 0;
    uint32_t  busySince_ = 0;
};

void SchedulePage::build(lv_obj_t * root) {
    char text[80];
    formatTitle(item_, text, sizeof(text));
    lv_obj_t * content = frame(root, text);
    if (plan_.format == Schedule::Format::Unknown) {
        paragraph(content, tr(Text::ScheduleUnknown));
        paragraph(content, item_.value, color::kMuted);
    } else if (busy_ != Busy::No) {
        paragraph(content, busy_ == Busy::Saving ? tr(Text::ScheduleSaving) : tr(Text::ScheduleReading));
        if (busy_ == Busy::Saving && copying_) {
            paragraph(content, tr(Text::DayMonday, plan_.day), color::kMuted);
        }
    } else if (copying_) {
        buildCopy(content);
    } else if (!isDay() || editing_ >= 0) {
        buildPoint(content);
    } else {
        buildDay(content);
    }
}

/// Ein Tag als farbige Leiste
void SchedulePage::timeline(lv_obj_t * parent, const Schedule & plan, int32_t width) const {
    lv_obj_t * line = card(parent);
    lv_obj_set_clickable(line, false);
    lv_obj_set_size(line, width, metrics().pad * 2);
    lv_obj_set_style_pad_all(line, 0, 0);
    lv_obj_set_style_radius(line, 3, 0);
    const auto part = [line](int32_t start, int32_t end, const char * mode) {
        lv_obj_t * piece = box(line);
        lv_obj_set_pos(piece, start, 0);
        lv_obj_set_size(piece, end - start, LV_PCT(100));
        lv_obj_set_style_bg_opa(piece, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(piece, lv_color_hex(modeColor(mode)), 0);
    };
    app::WeekProgram::Slot before;
    if (kLarge && hasWeek_ && plan.count && plan.points[0].minutes != Schedule::kEmpty && week_.current(static_cast<uint8_t>((plan.day + 6) % 7), 1439, before)) {
        char mode[12]; // Bis zum ersten Punkt gilt die Stufe vom Vortag
        programMode(week_, before, mode, sizeof(mode));
        part(0, plan.points[0].minutes * width / 1440, mode);
    }
    for (uint8_t i = 0; i < plan.count; i++) {
        if (plan.points[i].minutes == Schedule::kEmpty) {
            continue;
        }
        uint8_t after = static_cast<uint8_t>(i + 1);
        while (after < plan.count && plan.points[after].minutes == Schedule::kEmpty) {
            after++;
        }
        const int32_t start = plan.points[i].minutes * width / 1440;
        const int32_t end   = after < plan.count ? plan.points[after].minutes * width / 1440 : width;
        part(start, end, plan.points[i].mode);
    }
}

void SchedulePage::buildDay(lv_obj_t * content) {
    const Metrics & m = metrics();
    lv_obj_set_style_pad_row(content, m.pad - 1, 0);
    int32_t width = area().width - 2 * m.pad;

    // Große Displays zeigen die ganze Woche, der gewählte Tag steht daneben.
    lv_obj_t * outer = content;
    if (kLarge && hasWeek_) {
        lv_obj_t * both = box(content);
        lv_obj_set_width(both, LV_PCT(100));
        lv_obj_set_flex_grow(both, 1);
        lv_obj_set_flex_flow(both, LV_FLEX_FLOW_ROW);
        const int32_t week = (width - m.pad) * 46 / 100;
        buildWeek(both, week);
        width -= week + m.pad;
        content = box(both);
        lv_obj_set_size(content, width, LV_PCT(100));
        lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    }

    lv_obj_t * days = bar(content);
    lv_obj_t * back = button(days, icon::kLeft, [](lv_event_t * e) { self(e)->select(-1); }, this);
    lv_obj_t * name = label(days, tr(Text::DayMonday, plan_.day), color::kText, m.title);
    lv_obj_t * next = button(days, icon::kRight, [](lv_event_t * e) { self(e)->select(1); }, this);
    lv_obj_set_width(back, m.button * 3 / 2);
    lv_obj_set_flex_grow(name, 1);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(next, m.button * 3 / 2);
    timeline(content, plan_, width);

    lv_obj_t * grid = box(content);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(grid, 4, 0);
    width              = (width - 4) / 2;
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
            lv_label_set_text_fmt(lv_obj_get_child(chip, 0), tr(Text::SlotFree), modeName(point.mode));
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
        lv_label_set_text_fmt(lv_obj_get_child(add, 0), tr(Text::AddTime), plan_.count, Schedule::kMaxPoints);
        lv_obj_set_size(add, width, high);
    }
    if (locked()) {
        paragraph(content, tr(Text::ScheduleReadOnly), color::kMuted);
        return;
    }
    if (plan_.fixedSlots) {
        paragraph(content, tr(Text::ScheduleFixedModes), color::kMuted);
    } else if (plan_.count == Schedule::kMaxPoints) {
        paragraph(content, tr(Text::ScheduleFull), color::kMuted);
    }

    lv_obj_t * actions = bar(outer);
    lv_obj_t * copy    = button(
        actions,
        icon::kCopy,
        [](lv_event_t * e) {
            if (self(e)->hasWeek_) {
                self(e)->copying_  = true;
                self(e)->copyDays_ = 0;
                rebuild();
                return;
            }
            clipboard = self(e)->plan_;
            snprintf(clipboardOwner, sizeof(clipboardOwner), "%s", self(e)->item_.name);
            toast(tr(Text::DayCopied), color::kGood);
            rebuild();
        },
        this);
    lv_obj_set_width(copy, m.button * 3 / 2);
    if (!hasWeek_ && clipboard.format == Schedule::Format::Day && clipboard.day != plan_.day && clipboard.fixedSlots == plan_.fixedSlots && !strcmp(clipboardOwner, item_.name)) {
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
    lv_obj_t * store = button(actions, tr(Text::Save), [](lv_event_t * e) { self(e)->save(); }, this, dirty_ ? color::kHeat : color::kCard);
    lv_obj_set_flex_grow(store, 1);
}

/// Tage antippen, dann alle in einem Zug speichern
void SchedulePage::buildCopy(lv_obj_t * content) {
    const Metrics & m = metrics();
    char            text[64];
    snprintf(text, sizeof(text), tr(Text::CopyDayTo), tr(Text::DayMonday, plan_.day));
    paragraph(content, text);
    lv_obj_t * grid = box(content);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(grid, m.pad, 0);
    const int32_t width = (area().width - 5 * m.pad) / 4;
    for (uint8_t day = 0; day < 7; day++) {
        const bool chosen = copyDays_ >> day & 1;
        lv_obj_t * key    = button(
            grid,
            tr(Text::ShortMonday, day),
            [](lv_event_t * e) {
                SchedulePage * page = self(e);
                const auto     day  = static_cast<uint8_t>(lv_obj_get_index(lv_event_get_current_target_obj(e)));
                if (day != page->plan_.day) {
                    page->copyDays_ ^= static_cast<uint8_t>(1u << day);
                    rebuild();
                }
            },
            this,
            chosen ? color::kHeat : color::kCard);
        lv_obj_set_size(key, width, m.button);
        if (day == plan_.day) {
            lv_obj_set_style_opa(key, LV_OPA_30, 0);
        }
    }
    lv_obj_t * actions = bar(content);
    lv_obj_set_flex_grow(button(
                             actions,
                             tr(Text::Cancel),
                             [](lv_event_t * e) {
                                 self(e)->copying_ = false;
                                 rebuild();
                             },
                             this),
                         1);
    lv_obj_set_flex_grow(button(
                             actions,
                             tr(Text::Save),
                             [](lv_event_t * e) {
                                 if (self(e)->copyDays_) {
                                     self(e)->save();
                                 }
                             },
                             this,
                             copyDays_ ? color::kHeat : color::kCard),
                         1);
}

void SchedulePage::buildWeek(lv_obj_t * parent, int32_t width) {
    constexpr int32_t kName = 44;
    const Metrics &   m     = metrics();
    lv_obj_t *        list  = box(parent);
    lv_obj_set_size(list, width, LV_PCT(100));
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 4, 0);
    const int32_t inner = width - 2 * (m.pad + 2) - kName;
    for (uint8_t day = 0; day < 7; day++) {
        lv_obj_t * row = card(list);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_flex_grow(row, 1);
        lv_obj_set_style_pad_ver(row, 0, 0);
        lv_obj_set_style_pad_column(row, 0, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        if (day == plan_.day) {
            lv_obj_set_style_border_width(row, 2, 0);
            lv_obj_set_style_border_color(row, lv_color_hex(color::kHeat), 0);
        }
        lv_obj_set_width(label(row, tr(Text::ShortMonday, day)), kName);
        timeline(row, day == plan_.day ? plan_ : fromWeek(week_, day), inner);
        lv_obj_add_event_cb(row, [](lv_event_t * e) { self(e)->selectDay(static_cast<uint8_t>(lv_obj_get_index(lv_event_get_current_target_obj(e)))); }, LV_EVENT_CLICKED, this);
    }
    lv_obj_t * hours = box(list); // Uhrzeiten unter den Leisten
    lv_obj_set_size(hours, LV_PCT(100), lv_font_get_line_height(&ui_font_14));
    for (int32_t hour = 0; hour <= 24; hour += 6) {
        lv_obj_t * mark = label(hours, "", color::kMuted, &ui_font_14);
        lv_label_set_text_fmt(mark, "%d", static_cast<int>(hour));
        lv_obj_set_width(mark, 24);
        lv_obj_set_style_text_align(mark, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(mark, m.pad + 2 + kName + hour * inner / 24 - 12, 0);
    }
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
        snprintf(text, sizeof(text), tr(Text::PointOf), plan_.number + 1, Schedule::kMaxNumbers);
        stepper(text, [](lv_event_t * e) {
            if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
                self(e)->select(direction(e));
            }
        });
        if (plan_.count == 0) {
            paragraph(content, tr(Text::PointFree), color::kMuted);
            lv_obj_t * line = bar(content);
            lv_obj_set_flex_grow(button(
                                     line,
                                     tr(Text::PointCreate),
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
        stepper(tr(Text::DayMonday, plan_.day), [](lv_event_t * e) {
            self(e)->plan_.day = static_cast<uint8_t>((self(e)->plan_.day + 7 + direction(e)) % 7);
            self(e)->dirty_    = true;
            lv_label_set_text(lv_obj_get_child(lv_obj_get_parent(lv_event_get_current_target_obj(e)), 1), tr(Text::DayMonday, self(e)->plan_.day));
        });
    }

    snprintf(text, sizeof(text), tr(Text::FormatTime), point.minutes / 60, point.minutes % 60);
    stepper(text, [](lv_event_t * e) {
        SchedulePage * page = self(e);
        SwitchPoint &  edit = page->plan_.points[page->editing_ >= 0 ? page->editing_ : 0];
        const int      step = page->plan_.minuteStep();
        const int      next = (edit.minutes / step * step + 1440 + direction(e) * step) % 1440;
        uint16_t       low;
        uint16_t       high;
        if (page->plan_.fixedSlots && (!fixedRange(page->plan_, static_cast<uint8_t>(page->editing_), low, high) || next < low || next > high)) {
            toast(tr(Text::TimesAscending), color::kWarning);
            return;
        }
        edit.minutes        = static_cast<uint16_t>(next);
        page->dirty_        = true;
        lv_label_set_text_fmt(lv_obj_get_child(lv_obj_get_parent(lv_event_get_current_target_obj(e)), 1), tr(Text::FormatTime), edit.minutes / 60, edit.minutes % 60);
    });

    lv_obj_t * line = bar(content);
    lv_obj_t * mode = button(line, modeName(point.mode), [](lv_event_t * e) { self(e)->changeMode(); }, this, modeColor(point.mode));
    lv_obj_set_flex_grow(mode, 1);
    if (isDay()) {
        paragraph(content, plan_.fixedSlots ? tr(Text::ModeFixed) : tr(Text::ModeTap), color::kMuted);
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
        isDay() ? tr(Text::Apply) : tr(Text::Save),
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
            toast(tr(Text::TimesNoRoom), color::kWarning);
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

/// Nur mit bekannter Woche
void SchedulePage::selectDay(uint8_t day) {
    if (dirty_ && day != plan_.day) {
        toast(tr(Text::SaveFirst), color::kWarning);
        return;
    }
    if (day != plan_.day) {
        stored_ = plan_ = fromWeek(week_, day);
        rebuild();
    }
}

void SchedulePage::select(int direction) {
    if (hasWeek_) {
        selectDay(static_cast<uint8_t>((plan_.day + 7 + direction) % 7));
        return;
    }
    if (dirty_) {
        toast(tr(Text::SaveFirst), color::kWarning);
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
        toast(tr(Text::TimesDuplicate), color::kWarning);
        return;
    }
    if ((!dirty_ && !copying_) || locked()) {
        pop();
        return;
    }
    step_     = 0;
    waits_    = 0;
    shownDay_ = plan_.day;
    writes_   = !dirty_ ? 0 : isDay() ? writeOrder(stored_, plan_, order_) : 1;
    if (writes_ || nextDay()) {
        sendSlot();
    } else if (copying_) { // alle gewählten Tage sind schon gleich
        endCopy();
        toast(tr(Text::Saved), color::kGood);
        rebuild();
    } else {
        pop();
    }
}

/// Stellt den nächsten gewählten Tag bereit. false, wenn alle geschrieben sind.
bool SchedulePage::nextDay() {
    while (copyDays_) {
        uint8_t day = 0;
        while (!(copyDays_ >> day & 1)) {
            day++;
        }
        copyDays_ = static_cast<uint8_t>(copyDays_ & ~(1u << day));
        plan_.day = day;
        stored_   = fromWeek(week_, day);
        step_     = 0;
        writes_   = writeOrder(stored_, plan_, order_);
        if (writes_) {
            return true;
        }
    }
    return false;
}

void SchedulePage::sendSlot() {
    char text[32];
    if (formatPoint(plan_, order_[step_], text, sizeof(text)) && send(item_, text, true)) {
        busy_ = Busy::Saving;
    } else {
        busy_ = Busy::No;
        endCopy();
    }
    rebuild();
}

void SchedulePage::endCopy() {
    if (copying_ && !dirty_) { // sonst scheiterte schon der Tag, der gerade bearbeitet wurde
        stored_ = plan_ = fromWeek(week_, shownDay_);
    }
    copying_ = false;
}

void SchedulePage::written(bool ok) {
    if (!ok) {
        // Mehrere Tage sind viele Aufträge. Weist das Gateway sie ab, geht es nach einer Pause weiter.
        if (busy_ == Busy::Saving && services().heating.writeResult() == core::ApiStatus::TooManyWrites && waits_ < kMaxWaits) {
            waits_++;
            busySince_ = lv_tick_get();
            waiting_   = true;
            return;
        }
        if (busy_ == Busy::Saving && (step_ > 0 || copying_)) {
            toast(tr(Text::SavedPartly), color::kError);
        }
        endCopy();
        busy_ = Busy::No;
        rebuild();
        return;
    }
    busySince_ = lv_tick_get();
    if (busy_ != Busy::Saving) {
        return;
    }
    waits_ = 0;
    if (++step_ < writes_) {
        sendSlot();
        return;
    }
    dirty_ = false;
    if (hasWeek_) {
        toWeek(plan_, week_);
        stored_ = plan_;
    }
    if (copying_ && nextDay()) {
        sendSlot();
        return;
    }
    endCopy();
    busy_ = Busy::No;
    toast(tr(Text::Saved), color::kGood);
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
    if (waiting_ && lv_tick_get() - busySince_ >= kPauseMs) {
        waiting_ = false;
        sendSlot();
        return;
    }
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
        toast(tr(Text::NotRead), color::kWarning);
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
