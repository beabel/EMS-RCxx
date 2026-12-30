#include <algorithm>
#include <cstdio>
#include <cstring>

#include "app/heat_plan.h"
#include "ui/logic/schedule.h"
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

uint32_t levelColor(bool absolute, uint8_t level) {
    char mode[12];
    app::levelName(absolute, level, mode, sizeof(mode));
    return modeColor(mode);
}

namespace {

using app::DayPlan;
using app::HeatPeriod;
using app::HeatPlan;
using app::ProgramId;
using app::ProgramPoints;
using app::ProgramState;
using app::WeekProgram;

/// Zeitprogramm als Heizzeiten von bis. Geändert wird für alle gewählten Tage zugleich und erst am Ende gespeichert.
/// Kleine Displays gehen in drei Schritten vor: Woche, Tage, Heizzeit. Große zeigen alles nebeneinander.
class ProgramPage : public Page {
  public:
    ProgramPage(ProgramId id, app::List list)
        : id_(id)
        , list_(list) {
        programs().open(id_);
        load();
    }

    app::List list() const override {
        return list_;
    }
    bool unsaved() const override {
        return changed();
    }
    bool back() override;
    void build(lv_obj_t * root) override;
    void tick() override;

  private:
    enum class View : uint8_t { Week, Days, Period };
    static constexpr int8_t kNone = -1;
    static constexpr int32_t kTrashWidth = 48;
    static constexpr int8_t kRest = -2; ///< nur bei Temperaturen: die übrige Zeit
    static constexpr int kAdd  = 100; ///< Felder neben den Heizzeiten, siehe buildCells()
    static constexpr int kNext = 101;

    static app::ProgramService & programs() {
        return *services().heating.programs();
    }
    static ProgramPage * self(lv_event_t * event) {
        return static_cast<ProgramPage *>(lv_event_get_user_data(event));
    }
    static uint8_t indexOf(lv_event_t * event) {
        return static_cast<uint8_t>(lv_obj_get_index(lv_event_get_current_target_obj(event)));
    }
    /// Was hinter der Schaltfläche steckt, als kleine Zahl
    static void   tag(lv_obj_t * target, int value) {
        lv_obj_set_user_data(target, reinterpret_cast<void *>(static_cast<intptr_t>(value)));
    }
    static int tagOf(lv_event_t * event) {
        return static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(event))));
    }

    void     load();
    void     select(uint8_t day);
    HeatPlan shown() const {
        HeatPlan plan = base_;
        app::applyDay(plan, mask_, draft_);
        return plan;
    }
    uint8_t firstDay() const { ///< erster gewählter Tag
        uint8_t day = 0;
        while (day < 6 && !(mask_ >> day & 1)) {
            day++;
        }
        return mask_ ? day : 0;
    }
    bool changed() const;
    bool locked() const {
        return !points_.editable || !fits_;
    }
    const char * noun() const {
        return tr(id_.kind == ProgramId::Kind::Circulation ? Text::RunPeriod : Text::HeatPeriod);
    }
    void title(char * out, size_t size) const;

    void buildState(lv_obj_t * content);
    void buildWeek(lv_obj_t * content);
    void buildDays(lv_obj_t * content, int32_t width);
    void buildPeriod(lv_obj_t * content, int32_t width);
    void buildRows(lv_obj_t * parent, int32_t width);
    void buildFooter(lv_obj_t * parent);
    void buildChips(lv_obj_t * parent);
    void buildCells(lv_obj_t * parent, int32_t width);
    void stepper(lv_obj_t * parent, const char * text, uint8_t row);
    void levels(lv_obj_t * parent);

    lv_obj_t * line(lv_obj_t * parent, int32_t width);
    void       draw(lv_obj_t * line, const HeatPlan & plan, uint8_t day, bool mark);
    void       refresh();
    void       stepValue(uint8_t row, int direction);
    void       toggleDay(uint8_t day);
    void       tapCell(int cell);
    void       nextRest();
    void       discard();
    void       save();

    ProgramId     id_;
    app::List     list_;
    ProgramPoints points_;   ///< wie im Regler
    HeatPlan      base_;     ///< dasselbe als Heizzeiten
    DayPlan       draft_;    ///< gilt für alle Tage in mask_
    uint8_t       mask_     = 0;
    View          view_     = View::Week;
    int8_t        period_   = kNone;
    uint8_t       page_     = 0; ///< Seite der Woche oder der Heizzeiten
    bool          loaded_   = false;
    bool          fits_     = true;
    bool          sendWhenReady_ = false; ///< Inzwischen war ein anderes Programm offen
    ProgramState  state_;

    // Gültig, solange die Seite oben liegt
    lv_obj_t * rows_[7]  = {};
    lv_obj_t * line_     = nullptr;
    lv_obj_t * cell_     = nullptr; ///< Beschriftung der gewählten Heizzeit
    lv_obj_t * values_[2] = {};
    lv_obj_t * footer_   = nullptr;
    lv_obj_t * progress_ = nullptr;
};

/// Übernimmt, was der Dienst gelesen hat. Begonnene Änderungen bleiben.
void ProgramPage::load() {
    state_ = programs().state();
    if (!(state_.id == id_) || !programs().points(points_)) {
        return;
    }
    const bool keep = loaded_ && changed();
    fits_           = app::planFromPoints(points_, base_);
    loaded_         = true;
    if (!keep) {
        const uint32_t time = services().heating.localTime();
        select(mask_ || !time ? firstDay() : weekday(time));
    }
}

void ProgramPage::select(uint8_t day) {
    mask_  = app::sameDays(base_, day);
    draft_ = base_.days[day];
    if (period_ >= draft_.count || !kLarge) {
        period_ = kNone;
    }
    if (kLarge && period_ == kNone && draft_.count) {
        period_ = 0;
    }
}

bool ProgramPage::changed() const {
    for (uint8_t day = 0; day < 7; day++) {
        if ((mask_ >> day & 1) && base_.days[day] != draft_) {
            return true;
        }
    }
    return false;
}

bool ProgramPage::back() {
    if (kLarge || !loaded_) {
        return false;
    }
    if (view_ == View::Period) {
        view_   = View::Days;
        period_ = kNone;
        return true;
    }
    if (view_ == View::Days && !changed()) {
        view_ = View::Week;
        page_ = 0;
        return true;
    }
    return false;
}

void ProgramPage::title(char * out, size_t size) const {
    char days[40];
    if (view_ != View::Week) {
        formatDays(mask_, days, sizeof(days));
        if (view_ == View::Days || period_ == kRest) {
            snprintf(out, size, "%s", days);
        } else {
            snprintf(out, size, "%s %s", noun(), days);
        }
        return;
    }
    char name[40];
    if (id_.hc == 0) {
        snprintf(name, sizeof(name), "%s", tr(id_.kind == ProgramId::Kind::Circulation ? Text::Circulation : Text::WarmWater));
    } else if (kLarge) {
        circuitName(id_.hc, name, sizeof(name));
    } else {
        snprintf(out, size, "%s%s", tr(Text::GroupSchedule), id_.kind == ProgramId::Kind::Second ? " 2" : "");
        return;
    }
    char program[64];
    snprintf(program, sizeof(program), "%s%s", tr(Text::GroupSchedule), id_.kind == ProgramId::Kind::Second ? " 2" : "");
    snprintf(out, size, tr(Text::OfCircuit), name, program);
}

void ProgramPage::build(lv_obj_t * root) {
    std::fill(std::begin(rows_), std::end(rows_), nullptr);
    line_ = cell_ = footer_ = progress_ = values_[0] = values_[1] = nullptr;
    char text[120];
    title(text, sizeof(text));
    lv_obj_t * content = frame(root, text);
    if (!loaded_ || !fits_) {
        buildState(content);
        return;
    }
    const int32_t width = area().width - 2 * metrics().pad;
    if (kLarge) {
        lv_obj_t * both = box(content);
        lv_obj_set_width(both, LV_PCT(100));
        lv_obj_set_flex_grow(both, 1);
        lv_obj_set_flex_flow(both, LV_FLEX_FLOW_ROW);
        const int32_t week = (width - metrics().pad) * 43 / 100;
        const int32_t rest = width - metrics().pad - week;
        buildRows(both, week);
        lv_obj_t * column = box(both);
        lv_obj_set_size(column, rest, LV_PCT(100));
        lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(column, 6, 0);
        buildDays(column, rest);
        buildPeriod(column, rest);
        buildFooter(column);
    } else if (view_ == View::Week) {
        buildWeek(content);
    } else if (view_ == View::Days) {
        buildDays(content, width);
        buildFooter(content);
    } else {
        buildPeriod(content, width);
    }
    refresh();
}

/// Statt des Programms, solange es keines zu zeigen gibt
void ProgramPage::buildState(lv_obj_t * content) {
    if (loaded_) {
        paragraph(content, tr(Text::ScheduleComplex));
        return;
    }
    if (state_.id == id_ && state_.load == ProgramState::Load::Failed) {
        paragraph(content, state_.error == core::ApiStatus::TransportError || state_.error == core::ApiStatus::BlockedBySafetyGuard || state_.error == core::ApiStatus::TooManyWrites ? apiError(state_.error)
                                                                                                                                                         : tr(Text::ScheduleUnknown));
        lv_obj_t * again = button(
            bar(content),
            tr(Text::WifiAgain),
            [](lv_event_t * e) {
                programs().open(self(e)->id_);
                self(e)->state_ = programs().state();
                rebuild();
            },
            this);
        lv_obj_set_flex_grow(again, 1);
        return;
    }
    paragraph(content, tr(Text::ScheduleReading));
    if (state_.total) {
        paragraph(content, tr(Text::SchedulePoints), color::kMuted);
        progress_ = label(content, "", color::kHeat, metrics().title);
    }
}

// --- Farbige Leiste eines Tages ---

lv_obj_t * ProgramPage::line(lv_obj_t * parent, int32_t width) {
    lv_obj_t * out = box(parent);
    lv_obj_set_size(out, width, kLarge ? 20 : 10);
    lv_obj_set_style_radius(out, 4, 0);
    lv_obj_set_style_clip_corner(out, false, 0);
    return out;
}

void ProgramPage::draw(lv_obj_t * line, const HeatPlan & plan, uint8_t day, bool mark) {
    app::DaySegment segments[app::kMaxSegments];
    const uint8_t   count = app::daySegments(plan, day, segments);
    const int32_t   width = lv_obj_get_style_width(line, LV_PART_MAIN);
    lv_obj_clean(line);
    const auto part = [&](int32_t from, int32_t to) {
        lv_obj_t * piece = box(line);
        lv_obj_set_pos(piece, from * width / 1440, 0);
        lv_obj_set_size(piece, to * width / 1440 - from * width / 1440, LV_PCT(100));
        return piece;
    };
    for (uint8_t i = 0; i < count; i++) {
        lv_obj_t * piece = part(segments[i].start, segments[i].end);
        lv_obj_set_style_bg_opa(piece, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(piece, lv_color_hex(levelColor(points_.absolute, segments[i].level)), 0);
    }
    if (mark && period_ >= 0 && period_ < draft_.count) {
        lv_obj_t * frame = part(draft_.periods[period_].start, std::min<int32_t>(draft_.periods[period_].end, 1440));
        lv_obj_set_style_border_width(frame, 2, 0);
        lv_obj_set_style_border_color(frame, lv_color_hex(color::kText), 0);
    }
}

// --- Woche ---

/// Kleine Displays: gleiche Tage stehen zusammen auf einer Karte
void ProgramPage::buildWeek(lv_obj_t * content) {
    const Metrics & m       = metrics();
    const int32_t   text    = lv_font_get_line_height(m.text);
    const int32_t   high    = text + 10 + 4 * m.pad;
    const int32_t   width   = area().width - 2 * m.pad;
    const uint8_t   perPage = 3;
    uint8_t         groups  = 0;
    uint8_t         seen    = 0;
    for (uint8_t day = 0; day < 7; day++) {
        if (seen >> day & 1) {
            continue;
        }
        const uint8_t days = app::sameDays(base_, day);
        seen |= days;
        const uint8_t index = groups++;
        if (index / perPage != page_) {
            continue;
        }
        lv_obj_t * group = card(content);
        lv_obj_set_size(group, LV_PCT(100), high);
        char name[40];
        formatDays(days, name, sizeof(name));
        lv_obj_t * title = label(group, name, color::kText, m.text);
        lv_obj_align(title, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_update_layout(title);

        // Zeiten, so viele Platz haben, sonst nur ihre Zahl
        const DayPlan & plan = base_.days[day];
        char            times[64];
        size_t          length = 0;
        times[0]               = '\0';
        for (uint8_t i = 0; i < plan.count && length + 16 < sizeof(times); i++) {
            char one[16];
            formatPeriod(plan.periods[i].start, plan.periods[i].end, one, sizeof(one));
            length += static_cast<size_t>(snprintf(times + length, sizeof(times) - length, "%s%s", i ? "  " : "", one));
        }
        if (plan.count == 0) {
            formatLevel(points_.absolute, plan.rest, times, sizeof(times));
        }
        const int32_t room = width - 2 * (m.pad + 2) - lv_obj_get_width(title) - 2 * m.pad;
        lv_point_t    size;
        lv_text_get_size(&size, times, m.text, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x > room || (plan.count && length < plan.count * 12u)) {
            snprintf(times, sizeof(times), "%u × %s", plan.count, noun());
        }
        lv_obj_t * right = label(group, times);
        lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
        lv_obj_t * bar = line(group, width - 2 * (m.pad + 2));
        lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -m.pad / 2);
        draw(bar, base_, day, false);
        if (points_.editable) {
            tag(group, day);
            lv_obj_add_event_cb(
                group,
                [](lv_event_t * e) {
                    ProgramPage * page = self(e);
                    if (page->state_.save == ProgramState::Save::Running) {
                        toast(tr(Text::StillSaving), color::kWarning);
                        return;
                    }
                    page->select(static_cast<uint8_t>(tagOf(e)));
                    page->view_ = View::Days;
                    page->page_ = 0;
                    rebuild();
                },
                LV_EVENT_CLICKED,
                this);
        } else {
            lv_obj_set_clickable(group, false);
        }
    }
    lv_obj_t * spacer = box(content);
    lv_obj_set_flex_grow(spacer, 1);
    if (state_.id == id_ && state_.save == ProgramState::Save::Running) {
        progress_ = paragraph(content, "", color::kHeat);
    } else if (groups > perPage) {
        lv_obj_t * pager = bar(content);
        lv_obj_t * next  = button(
            pager,
            "",
            [](lv_event_t * e) {
                self(e)->page_ = static_cast<uint8_t>(tagOf(e));
                rebuild();
            },
            this);
        const uint8_t pages = static_cast<uint8_t>((groups + perPage - 1) / perPage);
        char          text[24];
        snprintf(text, sizeof(text), tr(Text::PageOf), page_ + 1u, static_cast<unsigned>(pages));
        lv_label_set_text_fmt(lv_obj_get_child(next, 0), "%s   %s", text, icon::kRight);
        lv_obj_set_flex_grow(next, 1);
        tag(next, (page_ + 1) % pages);
    } else {
        paragraph(content, tr(points_.editable ? Text::ScheduleTap : Text::ScheduleReadOnly), color::kMuted);
    }
}

/// Große Displays: sieben Tage untereinander. Antippen wählt alle gleichen Tage.
void ProgramPage::buildRows(lv_obj_t * parent, int32_t width) {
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
        lv_obj_set_style_border_width(row, 2, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(mask_ >> day & 1 ? color::kHeat : color::kCard), 0);
        lv_obj_set_width(label(row, tr(Text::ShortMonday, day)), kName);
        rows_[day] = line(row, inner);
        lv_obj_add_event_cb(
            row,
            [](lv_event_t * e) {
                ProgramPage * page = self(e);
                if (page->changed()) {
                    toast(tr(Text::SaveFirst), color::kWarning);
                    return;
                }
                page->period_ = kNone;
                page->page_   = 0;
                page->select(indexOf(e));
                rebuild();
            },
            LV_EVENT_CLICKED,
            this);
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

// --- Tage und ihre Heizzeiten ---

void ProgramPage::buildDays(lv_obj_t * content, int32_t width) {
    buildChips(content);
    if (!kLarge) {
        line_ = line(content, width);
    }
    buildCells(content, width);
}

void ProgramPage::buildChips(lv_obj_t * parent) {
    lv_obj_t * chips = bar(parent);
    lv_obj_set_height(chips, metrics().button - (kLarge ? 12 : 4));
    lv_obj_set_style_pad_column(chips, 4, 0);
    for (uint8_t day = 0; day < 7; day++) {
        const bool chosen = mask_ >> day & 1;
        lv_obj_t * chip   = button(chips, tr(Text::ShortMonday, day), [](lv_event_t * e) { self(e)->toggleDay(indexOf(e)); }, this, chosen ? color::kText : color::kCard);
        lv_obj_set_flex_grow(chip, 1);
        lv_obj_set_height(chip, LV_PCT(100));
        if (!chosen) {
            lv_obj_set_style_text_color(chip, lv_color_hex(color::kMuted), 0);
        }
        if (locked()) {
            lv_obj_set_clickable(chip, false);
        }
    }
}

void ProgramPage::toggleDay(uint8_t day) {
    const auto next = static_cast<uint8_t>(mask_ ^ 1u << day);
    if (next) { // ein Tag bleibt immer gewählt
        mask_ = next;
        rebuild();
    }
}

/// Zwei Spalten: jede Heizzeit, dann hinzufügen, dann die übrige Zeit
void ProgramPage::buildCells(lv_obj_t * parent, int32_t width) {
    constexpr int kSlots = kLarge ? 4 : 6;

    const Metrics & m       = metrics();
    const bool      list    = points_.kind == ProgramPoints::Kind::List;
    const bool      canAdd  = !locked() && (list || draft_.count < ProgramPoints::kSlots / 2);
    int             cells[DayPlan::kMax + 2];
    int             count = 0;
    for (int i = 0; i < draft_.count; i++) {
        cells[count++] = i;
    }
    if (canAdd) {
        cells[count++] = kAdd;
    }
    cells[count++] = kRest;

    const bool paged   = count > kSlots;
    const int  perPage = paged ? kSlots - 1 : kSlots;
    const int  pages   = (count + perPage - 1) / perPage;
    page_              = page_ < pages ? page_ : 0;

    lv_obj_t * grid = box(parent);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(grid, 4, 0);
    const int32_t high = kLarge ? m.button : count > 4 ? m.button - 4 : m.button + 14;
    const int     rows = std::min(kSlots / 2, (std::min(count, kSlots) + 1) / 2);
    lv_obj_set_height(grid, rows * (high + 4) - 4);
    if (!kLarge) {
        lv_obj_set_flex_grow(grid, 1);
    }

    char       text[80];
    char       part[40];
    const auto add = [&](int what, uint32_t edge) {
        lv_obj_t * cell = button(grid, "", [](lv_event_t * e) { self(e)->tapCell(tagOf(e)); }, this);
        lv_obj_set_size(cell, (width - 4) / 2, high);
        tag(cell, what);
        if (edge) {
            lv_obj_set_style_border_width(cell, 4, 0);
            lv_obj_set_style_border_side(cell, LV_BORDER_SIDE_LEFT, 0);
            lv_obj_set_style_border_color(cell, lv_color_hex(edge), 0);
        }
        if (locked() && what != kNext) {
            lv_obj_set_clickable(cell, false);
        }
        return cell;
    };
    for (int i = page_ * perPage; i < count && i < (page_ + 1) * perPage; i++) {
        const int what = cells[i];
        lv_obj_t * cell;
        if (what == kAdd) {
            cell = add(what, 0);
            if (list) {
                snprintf(text, sizeof(text), "+ %s", noun());
            } else {
                snprintf(text, sizeof(text), "+ %s (%u/%u)", noun(), draft_.count, ProgramPoints::kSlots / 2u);
            }
            lv_obj_set_style_text_color(cell, lv_color_hex(color::kHeat), 0);
        } else if (what == kRest) {
            cell = add(what, levelColor(points_.absolute, draft_.rest));
            formatLevel(points_.absolute, draft_.rest, part, sizeof(part));
            snprintf(text, sizeof(text), tr(Text::Otherwise), part);
        } else {
            const HeatPeriod & period = draft_.periods[what];
            cell                      = add(what, levelColor(points_.absolute, period.level));
            formatPeriod(period.start, period.end, text, sizeof(text));
        }
        lv_obj_t * caption = lv_obj_get_child(cell, 0);
        lv_label_set_text(caption, text);
        fit(caption, (width - 4) / 2 - 12);
        if (kLarge && what == period_) {
            lv_obj_set_style_bg_color(cell, lv_color_hex(color::kPressed), 0);
            cell_ = what >= 0 ? caption : nullptr;
        }
    }
    if (paged) {
        lv_label_set_text_fmt(lv_obj_get_child(add(kNext, 0), 0), "%u/%u  %s", page_ + 1u, static_cast<unsigned>(pages), icon::kRight);
    }
}

void ProgramPage::tapCell(int cell) {
    if (cell == kRest) {
        nextRest();
        return;
    }
    if (cell == kNext) { // weiterblättern, buildCells() fängt nach der letzten Seite von vorn an
        page_++;
    } else if (cell == kAdd) {
        const int added = app::addPeriod(points_, base_, mask_, draft_);
        if (added < 0) {
            toast(tr(Text::TimesNoRoom), color::kWarning);
            return;
        }
        period_ = static_cast<int8_t>(added);
        view_   = View::Period;
    } else {
        period_ = static_cast<int8_t>(cell);
        view_   = View::Period;
    }
    if (kLarge) {
        view_ = View::Week;
    }
    rebuild();
}

/// Antippen schaltet die Stufe der übrigen Zeit weiter, Temperaturen haben Tasten.
void ProgramPage::nextRest() {
    if (points_.absolute) {
        period_ = kRest;
        view_   = kLarge ? View::Week : View::Period;
        rebuild();
        return;
    }
    uint8_t       choice[WeekProgram::Other];
    const uint8_t count = app::programLevels(points_, choice);
    if (count < 3) { // nur Komfort und Absenken oder An und Aus: Da bleibt für die übrige Zeit nur eine
        return;
    }
    uint8_t at = 0;
    while (at < count && choice[at] != draft_.rest) {
        at++;
    }
    draft_.rest = choice[(at + 1) % (count - 1)]; // die wärmste ist den Heizzeiten vorbehalten
    rebuild();
}

// --- Eine Heizzeit ---

void ProgramPage::buildPeriod(lv_obj_t * content, int32_t width) {
    if (locked() || period_ == kNone || period_ >= draft_.count) {
        return;
    }
    const Metrics & m = metrics();
    if (!kLarge) {
        line_ = line(content, width);
    }
    char text[80];
    if (period_ == kRest) {
        snprintf(text, sizeof(text), tr(Text::Otherwise), "");
        paragraph(content, text, color::kMuted);
        stepper(content, "", 0);
    } else {
        stepper(content, tr(Text::From), 0);
        stepper(content, tr(Text::Until), 1);
        levels(content);
    }
    const auto remove = [](lv_event_t * e) {
        ProgramPage * page = self(e);
        app::removePeriod(page->draft_, static_cast<uint8_t>(page->period_));
        page->period_ = kLarge && page->draft_.count ? 0 : kNone;
        page->view_   = kLarge ? View::Week : View::Days;
        page->page_   = 0;
        rebuild();
    };
    if (kLarge) {
        if (period_ >= 0) { // neben die Stufen
            lv_obj_t * line = lv_obj_get_child(content, -1);
            lv_obj_set_style_pad_right(line, 0, 0);
            lv_obj_set_size(button(line, icon::kTrash, remove, this), kTrashWidth, LV_PCT(100));
        }
        return;
    }
    lv_obj_t * spacer = box(content);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_t * actions = bar(content);
    if (period_ >= 0) {
        lv_obj_set_width(button(actions, icon::kTrash, remove, this), m.button * 3 / 2);
    }
    lv_obj_set_flex_grow(button(actions, tr(Text::Done), [](lv_event_t *) { pop(); }, this, color::kHeat), 1);
}

/// Beschriftung, Minus, Wert, Plus. row 0 = Von, 1 = Bis
void ProgramPage::stepper(lv_obj_t * parent, const char * text, uint8_t row) {
    const Metrics & m    = metrics();
    lv_obj_t *      line = bar(parent);
    lv_obj_set_height(line, m.button + (kLarge ? -8 : 6));
    lv_obj_t * name = label(line, text, color::kMuted);
    lv_obj_set_width(name, kLarge ? 74 : 44);
    fit(name, kLarge ? 74 : 44);
    const auto key = [&](const char * symbol, int direction) {
        lv_obj_t * out = repeatButton(line, symbol, [](lv_event_t * e) { self(e)->stepValue(static_cast<uint8_t>(tagOf(e) >> 1), tagOf(e) & 1 ? 1 : -1); }, this);
        lv_obj_set_size(out, m.button * 7 / 4, LV_PCT(100));
        tag(out, row * 2 + (direction > 0));
        return out;
    };
    key(icon::kMinus, -1);
    values_[row] = label(line, "", color::kText, m.title); // ui_font_28 kostet auf 2,8" 70 KB Flash
    lv_obj_set_flex_grow(values_[row], 1);
    lv_obj_set_style_text_align(values_[row], LV_TEXT_ALIGN_CENTER, 0);
    key(icon::kPlus, 1);
}

void ProgramPage::levels(lv_obj_t * parent) {
    const Metrics & m    = metrics();
    lv_obj_t *      line = bar(parent);
    lv_obj_set_height(line, m.button - (kLarge ? 8 : 4));
    HeatPeriod & period = draft_.periods[period_];
    char         text[40];
    if (points_.absolute) {
        const auto key = [&](const char * symbol, int direction) {
            lv_obj_t * out = repeatButton(
                line,
                symbol,
                [](lv_event_t * e) {
                    self(e)->stepValue(2, tagOf(e));
                    char shown[16];
                    formatLevel(true, self(e)->draft_.periods[self(e)->period_].level, shown, sizeof(shown));
                    lv_label_set_text(lv_obj_get_child(lv_obj_get_parent(lv_event_get_current_target_obj(e)), 1), shown);
                },
                this);
            lv_obj_set_size(out, m.button * 7 / 4, LV_PCT(100));
            tag(out, direction);
        };
        formatLevel(true, period.level, text, sizeof(text));
        key(icon::kMinus, -1);
        lv_obj_t * value = label(line, text, color::kHeat, m.title);
        lv_obj_set_flex_grow(value, 1);
        lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_CENTER, 0);
        key(icon::kPlus, 1);
        return;
    }
    uint8_t       choice[WeekProgram::Other];
    const uint8_t count = app::programLevels(points_, choice);
    if (count == 0) { // feste Stufen
        formatLevel(false, period.level, text, sizeof(text));
        lv_obj_set_flex_grow(label(line, text, color::kMuted), 1);
        return;
    }
    for (uint8_t i = count; i-- > 0;) { // die wärmste zuerst
        formatLevel(false, choice[i], text, sizeof(text));
        lv_obj_t * key = button(
            line,
            text,
            [](lv_event_t * e) {
                ProgramPage * page                      = self(e);
                page->draft_.periods[page->period_].level = static_cast<uint8_t>(tagOf(e));
                rebuild();
            },
            this,
            choice[i] == period.level ? levelColor(false, choice[i]) : color::kCard);
        lv_obj_set_flex_grow(key, 1);
        lv_obj_set_height(key, LV_PCT(100));
        tag(key, choice[i]);
    }
    if (kLarge) { // daneben kommt noch das Löschen
        lv_obj_set_style_pad_right(line, kTrashWidth + 6, 0);
    }
    lv_obj_set_style_pad_column(line, 6, 0);
    lv_obj_update_layout(line);
    for (uint8_t i = 0; i < count; i++) {
        lv_obj_t * key = lv_obj_get_child(line, i);
        fit(lv_obj_get_child(key, 0), lv_obj_get_width(key) - 4);
    }
}

/// row 0 = Von, 1 = Bis, 2 = Temperatur der Heizzeit. Bei der übrigen Zeit ist es immer die Temperatur.
void ProgramPage::stepValue(uint8_t row, int direction) {
    if (row == 2 || period_ == kRest) {
        uint8_t & level = period_ == kRest ? draft_.rest : draft_.periods[period_].level;
        level           = static_cast<uint8_t>(std::max(10, std::min(60, level + direction))); // 5 bis 30 °C
        refresh();
        return;
    }
    const int    step   = points_.step();
    HeatPeriod & period = draft_.periods[period_];
    uint16_t &   value  = row ? period.end : period.start;
    uint16_t     low;
    uint16_t     high;
    app::periodRange(base_, mask_, draft_, static_cast<uint8_t>(period_), row != 0, static_cast<uint8_t>(step), low, high);
    const int next = direction > 0 ? value / step * step + step : (value + step - 1) / step * step - step; // auch von krummen Zeiten ins Raster
    if (next < low || next > high) {
        toast(tr(Text::TimesNoRoom), color::kWarning);
        return;
    }
    value = static_cast<uint16_t>(next);
    refresh();
}

/// Neue Werte zeigen, ohne die Tasten unter dem Finger auszutauschen
void ProgramPage::refresh() {
    const HeatPlan plan = shown();
    if (line_) {
        draw(line_, plan, firstDay(), view_ == View::Period);
    }
    for (uint8_t i = 0; i < 7; i++) {
        if (rows_[i]) {
            draw(rows_[i], plan, i, false);
        }
    }
    char text[24];
    if (period_ == kRest && values_[0]) {
        formatLevel(true, draft_.rest, text, sizeof(text));
        setText(values_[0], text);
    } else if (period_ >= 0 && period_ < draft_.count && values_[0]) {
        const HeatPeriod & period = draft_.periods[period_];
        formatClock(period.start, text, sizeof(text));
        setText(values_[0], text);
        formatClock(period.end, text, sizeof(text));
        setText(values_[1], text);
        if (cell_) {
            formatPeriod(period.start, period.end, text, sizeof(text));
            setText(cell_, text);
        }
    }
    if (progress_) {
        lv_label_set_text_fmt(progress_, "%s%s%u / %u", loaded_ ? tr(Text::ScheduleSaving) : "", loaded_ ? "  " : "", state_.done, state_.total);
    }
    if (footer_) {
        const bool dirty = changed();
        lv_obj_set_hidden(lv_obj_get_child(footer_, 0), dirty);
        lv_obj_set_hidden(lv_obj_get_child(footer_, 1), !dirty);
        lv_obj_set_hidden(lv_obj_get_child(footer_, 2), !dirty);
    }
}

/// Hinweis oder, sobald etwas geändert ist, Verwerfen und Speichern
void ProgramPage::buildFooter(lv_obj_t * parent) {
    footer_ = bar(parent);
    char       text[128];
    const bool saving = state_.id == id_ && state_.save == ProgramState::Save::Running;
    text[0]           = '\0';
    if (locked()) {
        snprintf(text, sizeof(text), "%s", tr(Text::ScheduleReadOnly));
    } else if (points_.kind == ProgramPoints::Kind::Fixed) {
        snprintf(text, sizeof(text), "%s", tr(Text::ScheduleFixedModes));
    }
    lv_obj_t * hint = label(footer_, text, saving ? color::kHeat : color::kMuted);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_flex_grow(hint, 1);
    if (saving) {
        progress_ = hint;
    }
    lv_obj_t * cancel = button(footer_, tr(Text::Discard), [](lv_event_t * e) { self(e)->discard(); }, this);
    lv_obj_t * store  = button(footer_, tr(Text::Save), [](lv_event_t * e) { self(e)->save(); }, this, color::kHeat);
    lv_obj_set_flex_grow(cancel, 2);
    lv_obj_set_flex_grow(store, 3);
    lv_obj_set_hidden(hint, true);
    lv_obj_update_layout(footer_);
    fit(lv_obj_get_child(cancel, 0), lv_obj_get_width(cancel) - 4);
}

void ProgramPage::discard() {
    period_ = kNone;
    select(firstDay());
    rebuild();
}

void ProgramPage::save() {
    const HeatPlan plan = shown();
    switch (programs().save(id_, plan)) {
    case app::SaveResult::Started:
    case app::SaveResult::Unchanged:
        base_  = plan; // schon zeigen, was gleich gilt. Klappt es nicht, wird neu gelesen.
        state_ = programs().state();
        view_  = View::Week;
        page_  = 0;
        if (!kLarge) {
            period_ = kNone;
        }
        rebuild();
        return;
    case app::SaveResult::NotLoaded: // die Weboberfläche hat inzwischen ein anderes geöffnet
        sendWhenReady_ = programs().open(id_);
        if (sendWhenReady_) {
            return;
        }
        break;
    case app::SaveResult::TooMany:
    case app::SaveResult::Invalid:
        toast(tr(Text::ScheduleTooMany), color::kWarning);
        return;
    case app::SaveResult::ReadOnly:
        toast(tr(Text::ScheduleReadOnly), color::kWarning);
        return;
    case app::SaveResult::Busy:
        break;
    }
    toast(tr(Text::ErrorBusy), color::kWarning);
}

void ProgramPage::tick() {
    const ProgramState state = programs().state();
    if (!(state.id == id_)) {
        if (!loaded_) {
            programs().open(id_); // sobald das andere Programm gespeichert ist
        }
        return;
    }
    // Nach einem Fehler wieder zeigen, was wirklich gilt
    const bool failed = state.save != state_.save && state.save == ProgramState::Save::Failed;
    const bool fresh  = (state.revision != state_.revision || failed) && state.load == ProgramState::Load::Ready;
    const bool other = state.load != state_.load || state.save != state_.save || (state.total != 0) != (state_.total != 0);
    const bool moved = state.done != state_.done;
    state_           = state;
    if (state.load == ProgramState::Load::None && state.save == ProgramState::Save::Failed) {
        programs().open(id_); // was im Regler steht, ist unklar
        state_ = programs().state();
    }
    if (fresh) {
        load();
        if (sendWhenReady_) {
            sendWhenReady_ = false;
            save();
            return;
        }
    }
    if (fresh || other) {
        rebuild();
    } else if (moved && progress_) {
        refresh();
    }
}

} // namespace

Page * makeProgramPage(app::ProgramId id, app::List list) {
    return new ProgramPage(id, list);
}

} // namespace ui
