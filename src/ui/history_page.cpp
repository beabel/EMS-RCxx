#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/history.h"
#include "ui/logic/chart_scale.h"
#include "ui/logic/texts.h"
#include "ui/logic/view_rules.h"
#include "ui/ui.h"

namespace ui {
namespace {

/// Verlaufskurven: die ganze Anlage oder ein Heizkreis, über einen Tag oder eine Woche.
class HistoryPage : public Page {
  public:
    void build(lv_obj_t * root) override;

    void tick() override {
        if (services().history->revision() != revision_) {
            rebuild();
        }
    }

  private:
    static constexpr uint8_t kCurves = 4;
    static constexpr int32_t kLeft   = 52; ///< Platz für die Zahlen links

    struct Curve {
        uint8_t  series;
        Text     name;
        bool     withValue; ///< Der Text enthält schon einen Platz für den Wert
        uint32_t color;
    };

    static HistoryPage * self(lv_event_t * event) {
        return static_cast<HistoryPage *>(lv_event_get_user_data(event));
    }
    void    controls(lv_obj_t * content);
    uint8_t curves(Curve (&out)[kCurves]) const;
    void    chart(lv_obj_t * area, const Curve * curves, uint8_t count, const Scale & scale);
    void    timeMarks(lv_obj_t * area, int32_t width, int32_t height) const;
    void    legend(lv_obj_t * content, const Curve * curves, uint8_t count) const;

    size_t points() const {
        return week_ ? app::History::kPoints : app::History::kPerDay;
    }

    uint8_t  circuit_  = 0; ///< 0 = ganze Anlage
    bool     week_     = false;
    uint32_t revision_ = 0;
};

uint8_t HistoryPage::curves(Curve (&out)[kCurves]) const {
    if (circuit_) {
        out[0] = {static_cast<uint8_t>(app::History::Target + circuit_ - 1), Text::Target, false, color::kMuted};
        out[1] = {static_cast<uint8_t>(app::History::Room + circuit_ - 1), Text::InRoom, false, color::kHeat};
        return 2;
    }
    out[0] = {app::History::Outdoor, Text::Outdoor, true, color::kWater};
    out[1] = {app::History::Flow, Text::Flow, true, color::kHeat};
    out[2] = {app::History::HotWater, Text::WarmWater, false, color::kGood};
    out[3] = {app::History::Collector, Text::Collector, true, color::kWarning};
    return 4;
}

void HistoryPage::build(lv_obj_t * root) {
    const app::History & history = *services().history;
    revision_                    = history.revision();
    lv_obj_t * content           = frame(root, tr(Text::History));
    controls(content);

    Curve   wanted[kCurves];
    Curve   shown[kCurves];
    uint8_t count = 0;
    float   low   = NAN;
    float   high  = NAN;
    const uint8_t all = curves(wanted);
    for (uint8_t i = 0; i < all; i++) {
        size_t found = 0;
        for (size_t age = 0; age < points() && age < history.size(); age++) {
            const float value = history.at(wanted[i].series, age);
            if (!std::isnan(value)) {
                low  = fminf(value, low); // NAN zählt bei fminf und fmaxf nicht
                high = fmaxf(value, high);
                found++;
            }
        }
        if (found > 1) { // ein einzelner Punkt ergibt keine Linie
            shown[count++] = wanted[i];
        }
    }
    if (count == 0) {
        paragraph(content, history.size() < 2 ? tr(Text::HistoryEmpty) : tr(Text::NoValues), color::kMuted);
        return;
    }
    lv_obj_t * area = box(content);
    lv_obj_set_width(area, LV_PCT(100));
    lv_obj_set_flex_grow(area, 1);
    legend(content, shown, count);
    lv_obj_update_layout(area); // erst mit der Legende steht die Höhe fest
    chart(area, shown, count, scaleFor(low, high));
}

void HistoryPage::controls(lv_obj_t * content) {
    const Metrics & m    = metrics();
    lv_obj_t *      line = bar(content);
    const auto      turn = [](lv_event_t * event) {
        HistoryPage *    page = self(event);
        core::SystemInfo system;
        services().heating.system(system);
        const uint8_t circuits = visibleCircuits(system, services().settings.load());
        const bool    back     = lv_obj_get_index(lv_event_get_current_target_obj(event)) == 0;
        // Reihe: Anlage, dann alle sichtbaren Heizkreise
        do {
            page->circuit_ = static_cast<uint8_t>((page->circuit_ + (back ? core::kMaxHeatingCircuits : 1)) % (core::kMaxHeatingCircuits + 1));
        } while (page->circuit_ && !(circuits >> (page->circuit_ - 1) & 1));
        rebuild();
    };
    lv_obj_set_width(button(line, icon::kLeft, turn, this), m.button * 3 / 2);
    char name[48];
    snprintf(name, sizeof(name), "%s", tr(Text::Plant));
    if (circuit_) {
        circuitName(circuit_, name, sizeof(name));
    }
    lv_obj_t * title = label(line, name, color::kText);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(title, lv_font_get_line_height(m.text));
    lv_obj_set_flex_grow(title, 1);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(button(line, icon::kRight, turn, this), m.button * 3 / 2);
    for (const bool week : {false, true}) {
        lv_obj_t * key = button(
            line,
            week ? tr(Text::History7) : tr(Text::History24),
            [](lv_event_t * event) {
                self(event)->week_ = lv_obj_get_index(lv_event_get_current_target_obj(event)) == 4;
                rebuild();
            },
            this,
            week == week_ ? color::kHeat : color::kCard);
        lv_obj_set_width(key, 140);
    }
}

void HistoryPage::chart(lv_obj_t * area, const Curve * curves, uint8_t count, const Scale & scale) {
    const app::History & history = *services().history;
    const int32_t line   = lv_font_get_line_height(&ui_font_14);
    const int32_t width  = lv_obj_get_width(area) - kLeft - metrics().pad;
    const int32_t height = lv_obj_get_height(area) - 2 * line;

    for (uint8_t i = 0; i <= Scale::kSteps; i++) {
        const int32_t y = line / 2 + height - i * height / Scale::kSteps;
        lv_obj_t *    rule = box(area);
        lv_obj_set_pos(rule, kLeft, y);
        lv_obj_set_size(rule, width, 1);
        lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(rule, lv_color_hex(color::kPressed), 0);
        char text[16];
        formatNumber(scale.low + i * scale.step, scale.step, "", text, sizeof(text));
        lv_obj_t * number = label(area, "", color::kMuted, &ui_font_14);
        lv_label_set_text_fmt(number, "%s°", text);
        lv_obj_set_size(number, kLeft - 8, line);
        lv_obj_set_style_text_align(number, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(number, 0, y - line / 2);
    }
    timeMarks(area, width, height);

    // Mehr Punkte als nötig kosten nur Zeit beim Zeichnen. Eine Woche fasst deshalb je vier Abschnitte zusammen.
    const size_t join  = week_ ? 4 : 1;
    const size_t total = points() / join;
    lv_obj_t *   plot  = lv_chart_create(area);
    lv_obj_remove_style_all(plot);
    lv_obj_set_pos(plot, kLeft, line / 2);
    lv_obj_set_size(plot, width, height + 1);
    lv_obj_set_clickable(plot, false);
    lv_obj_set_style_line_width(plot, 3, LV_PART_ITEMS);
    lv_chart_set_type(plot, LV_CHART_TYPE_LINE);
    lv_chart_set_div_line_count(plot, 0, 0);
    lv_chart_set_point_count(plot, static_cast<uint32_t>(total));
    lv_chart_set_axis_range(plot, LV_CHART_AXIS_PRIMARY_Y, lroundf(scale.low * 10), lroundf(scale.high() * 10));
    for (uint8_t i = 0; i < count; i++) {
        lv_chart_series_t * series = lv_chart_add_series(plot, lv_color_hex(curves[i].color), LV_CHART_AXIS_PRIMARY_Y);
        for (size_t point = 0; point < total; point++) {
            float  sum   = 0;
            size_t found = 0;
            for (size_t k = 0; k < join; k++) {
                const float value = history.at(curves[i].series, (total - 1 - point) * join + k);
                if (!std::isnan(value)) {
                    sum += value;
                    found++;
                }
            }
            lv_chart_set_series_value_by_id(plot, series, static_cast<uint32_t>(point), found ? static_cast<int32_t>(lroundf(sum * 10 / found)) : LV_CHART_POINT_NONE);
        }
    }
}

/// Senkrechte Linien alle 6 Stunden oder an jeder Mitternacht. Ohne gestellte Uhr bleiben sie weg.
void HistoryPage::timeMarks(lv_obj_t * area, int32_t width, int32_t height) const {
    const uint32_t now = services().heating.localTime();
    if (now == 0) {
        return;
    }
    const uint32_t span  = static_cast<uint32_t>(points()) * (app::History::kStepMs / 1000);
    const uint32_t end   = now - services().history->sinceLast(lv_tick_get()) / 1000;
    const uint32_t every = week_ ? 24 * 3600 : 6 * 3600;
    const int32_t  line  = lv_font_get_line_height(&ui_font_14);
    for (uint32_t time = end / every * every; time > end - span; time -= every) {
        const int32_t x    = kLeft + static_cast<int32_t>(static_cast<int64_t>(time - (end - span)) * width / span);
        lv_obj_t *    mark = box(area);
        lv_obj_set_pos(mark, x, line / 2);
        lv_obj_set_size(mark, 1, height);
        lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(mark, lv_color_hex(color::kPressed), 0);
        lv_obj_t * text = label(area, "", color::kMuted, &ui_font_14);
        if (week_) {
            setText(text, tr(Text::ShortMonday, weekday(time)));
        } else {
            lv_label_set_text_fmt(text, "%02u:00", static_cast<unsigned>(time / 3600 % 24));
        }
        lv_obj_set_width(text, 48);
        lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
        const int32_t left = x - 24;
        const int32_t last = kLeft + width + metrics().pad - 48;
        lv_obj_set_pos(text, left < kLeft ? kLeft : left > last ? last : left, line / 2 + height + 4);
    }
}

/// Name und letzter Wert in der Farbe der Kurve
void HistoryPage::legend(lv_obj_t * content, const Curve * curves, uint8_t count) const {
    lv_obj_t * line = box(content);
    lv_obj_set_size(line, LV_PCT(100), lv_font_get_line_height(metrics().text));
    lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    for (uint8_t i = 0; i < count; i++) {
        char        number[16] = "–";
        const float value      = services().history->at(curves[i].series, 0);
        if (!std::isnan(value)) {
            formatNumber(value, 0.5f, "", number, sizeof(number) - 2);
            snprintf(number + strlen(number), 3, "°");
        }
        char text[64];
        if (curves[i].withValue) {
            snprintf(text, sizeof(text), tr(curves[i].name), number);
        } else {
            snprintf(text, sizeof(text), "%s %s", tr(curves[i].name), number);
        }
        label(line, text, curves[i].color);
    }
}

} // namespace

Page * makeHistoryPage() {
    return kLarge && services().history ? new HistoryPage : nullptr;
}

} // namespace ui
