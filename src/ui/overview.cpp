#include <cstdio>
#include <cstring>

#include "ui/circuit_panel.h"
#include "ui/logic/view_rules.h"
#include "ui/logic/texts.h"

namespace ui {
namespace {

/// Startseite großer Displays: alle ausgewählten Heizkreise und darunter der Rest der Anlage.
class OverviewPage : public Page {
  public:
    void build(lv_obj_t * root) override;
    void tick() override;

    void background() override {
        for (uint8_t hc = 1; hc <= core::kMaxHeatingCircuits; hc++) {
            panels_[hc - 1].background(hc);
        }
    }
    void written(bool ok) override {
        for (CircuitPanel & panel : panels_) {
            panel.written(ok);
        }
    }

  private:
    static constexpr uint8_t kPerPage   = 4;
    static constexpr int32_t kTileHigh  = 74;
    static constexpr uint8_t kMaxTiles  = 3;

    /// Was den Aufbau der Seite bestimmt. Ändert es sich, wird neu gebaut.
    struct Layout {
        bool    known    = false;
        uint8_t circuits = 0;
        uint8_t parts    = 0;
        bool    heatPump = false;
        char    names[app::Settings::kNamedCircuits][sizeof(app::Settings::circuitNames[0])] = {}; ///< auch über das Handy änderbar

        bool operator==(const Layout & other) const {
            return known == other.known && circuits == other.circuits && parts == other.parts && heatPump == other.heatPump && !memcmp(names, other.names, sizeof(names));
        }
    };
    struct Tile {
        Part       part;
        lv_obj_t * title;
        lv_obj_t * value;
        lv_obj_t * detail;
    };

    static Layout readLayout();
    uint8_t       pages() const {
        return static_cast<uint8_t>((countBits(layout_.circuits) + kPerPage - 1) / kPerPage);
    }
    void          buildCircuits(lv_obj_t * root, int32_t top, int32_t height);
    void          buildTiles(lv_obj_t * root);
    void          fillTile(Tile & tile, const app::PlantValues & plant, float hotWater);
    void          openStatus();

    Layout          layout_;
    app::HomeValues common_;
    CircuitPanel    panels_[core::kMaxHeatingCircuits];
    uint8_t         shown_[kPerPage] = {}; ///< Heizkreise auf dieser Seite
    uint8_t         shownCount_      = 0;
    uint8_t         page_            = 0;
    Tile            tiles_[kMaxTiles];
    uint8_t         tileCount_ = 0;
    WaterBar        water_; ///< statt der Kacheln, nur bei "Minimal"
    bool            minimal_ = false;

    lv_obj_t * clock_;
    lv_obj_t * date_;
    bool       demo_ = false;
    lv_obj_t * outdoor_;
    lv_obj_t * statusIcon_;
    lv_obj_t * statusText_;
};

OverviewPage::Layout OverviewPage::readLayout() {
    Layout           layout;
    core::SystemInfo info;
    layout.known = services().heating.system(info);
    if (layout.known) {
        const app::Settings settings = services().settings.load();
        layout.circuits              = visibleCircuits(info, settings);
        layout.parts                 = visibleParts(info, services().heating.plant().hasHotWater, settings);
        layout.heatPump              = info.hasDevice("heatpump");
        memcpy(layout.names, settings.circuitNames, sizeof(layout.names));
    }
    return layout;
}

void OverviewPage::build(lv_obj_t * root) {
    const Metrics & m     = metrics();
    const Area      space = area();
    const int32_t   line  = lv_font_get_line_height(m.text);
    layout_               = readLayout();
    minimal_              = minimal();
    page_                 = page_ < pages() ? page_ : 0;
    rail(root);

    // Kopfzeile: Uhr, Datum, Zustand der Anlage, Außentemperatur
    lv_obj_t * head = box(root);
    lv_obj_set_pos(head, space.x + m.pad, 4);
    lv_obj_set_size(head, space.width - 2 * m.pad, m.header - 8);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(head, m.pad * 3 / 2, 0);
    clock_             = label(head, "", color::kText, m.title);
    date_              = label(head, "", color::kMuted);
    demo_              = services().settings.load().demo;
    if (demo_) { // statt des Datums, sonst fehlt dem Zustand der Platz
        lv_label_set_text(date_, tr(Text::Simulation));
        lv_obj_set_style_text_color(date_, lv_color_hex(color::kWarning), 0);
    }
    lv_obj_t * status = card(head);
    lv_obj_set_height(status, LV_PCT(100));
    lv_obj_set_flex_grow(status, 1);
    lv_obj_set_style_pad_ver(status, 0, 0);
    lv_obj_set_flex_flow(status, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(status, [](lv_event_t * e) { static_cast<OverviewPage *>(lv_event_get_user_data(e))->openStatus(); }, LV_EVENT_CLICKED, this);
    statusIcon_ = label(status, "");
    statusText_ = label(status, "");
    lv_label_set_long_mode(statusText_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_flex_grow(statusText_, 1);
    lv_obj_set_height(statusText_, line);
    outdoor_ = label(head, "");
    if (countBits(layout_.circuits) > kPerPage) {
        lv_obj_t * more = button(
            head,
            "",
            [](lv_event_t * event) {
                auto * self = static_cast<OverviewPage *>(lv_event_get_user_data(event));
                self->page_++;
                rebuild();
            },
            this);
        lv_label_set_text_fmt(lv_obj_get_child(more, 0), "%u/%u  %s", page_ + 1u, static_cast<unsigned>(pages()), icon::kRight);
        lv_obj_set_size(more, 90, LV_PCT(100));
        lv_obj_set_hidden(date_, true);
    }

    tileCount_          = 0;
    shownCount_         = 0;
    const int32_t top   = m.header;
    const uint8_t tiles = layout_.parts & (minimal_ ? PartHotWater : PartHotWater | PartGenerator | PartSolar);
    int32_t       high  = space.height - top - m.pad;
    if (tiles) {
        if (minimal_) {
            water_.build(root, space.x + m.pad, space.height - kTileHigh - m.pad, space.width - 2 * m.pad, kTileHigh);
        } else {
            buildTiles(root);
        }
        high -= kTileHigh + m.pad;
    }
    if (layout_.circuits) {
        buildCircuits(root, top, high);
    } else {
        lv_obj_t * hint = paragraph(root, layout_.known ? tr(Text::NoCircuits) : tr(Text::Reading), color::kMuted);
        lv_obj_set_width(hint, space.width - 4 * m.pad);
        lv_obj_set_pos(hint, space.x + 2 * m.pad, top + 2 * m.pad);
    }
    tick();
}

void OverviewPage::buildCircuits(lv_obj_t * root, int32_t top, int32_t height) {
    const Metrics & m     = metrics();
    const Area      space = area();
    const uint8_t   total = countBits(layout_.circuits);
    while (shownCount_ < kPerPage) {
        const uint8_t hc = circuitAt(layout_.circuits, static_cast<size_t>(page_) * kPerPage + shownCount_);
        if (hc == 0) {
            break;
        }
        shown_[shownCount_++] = hc;
    }

    // Blättert man, bleibt die Anordnung auf allen Seiten gleich.
    const bool    grid    = total > 3;
    const uint8_t columns = grid ? 2 : total;
    const int32_t width   = (space.width - (columns + 1) * m.pad) / columns;
    const int32_t high    = grid ? (height - m.pad) / 2 : height;
    if (total == 1) {
        const uint8_t hc   = shown_[0];
        lv_obj_t *    name = button(root, "", [](lv_event_t * e) { openCircuit(static_cast<OverviewPage *>(lv_event_get_user_data(e))->shown_[0]); }, this);
        char          text[32];
        circuitName(hc, text, sizeof(text));
        lv_label_set_text_fmt(lv_obj_get_child(name, 0), "%s  %s", text, minimal_ ? "" : icon::kRight);
        lv_obj_set_clickable(name, !minimal_);
        lv_obj_set_pos(name, space.x + m.pad, top);
        lv_obj_set_size(name, space.width - 2 * m.pad, 44);
        const int32_t from = top + 44 + m.pad;
        panels_[hc - 1].build(root, space.x, from, space.width, height - 44 - 2 * m.pad - CircuitPanel::programHeight(), CircuitPanel::Shape::Wide, [hc] { openCircuit(hc); });
        return;
    }
    for (uint8_t i = 0; i < shownCount_; i++) {
        const uint8_t hc = shown_[i];
        panels_[hc - 1].build(root,
                              space.x + m.pad + (i % columns) * (width + m.pad),
                              top + (i / columns) * (high + m.pad),
                              width,
                              high,
                              grid ? CircuitPanel::Shape::Compact : CircuitPanel::Shape::Tall,
                              [hc] { openCircuit(hc); });
    }
}

void OverviewPage::buildTiles(lv_obj_t * root) {
    const Metrics & m     = metrics();
    const Area      space = area();
    const struct {
        Part         part;
        const char * icon;
        const char * text;
        uint32_t     color;
    } items[kMaxTiles] = {{PartHotWater, icon::kWater, tr(Text::WarmWater), color::kWater},
                          {PartGenerator, layout_.heatPump ? icon::kPump : icon::kFire, layout_.heatPump ? tr(Text::HeatPump) : tr(Text::Heating), color::kHeat},
                          {PartSolar, icon::kSolar, tr(Text::Solar), color::kWarning}};
    lv_obj_t * row = bar(root);
    lv_obj_set_size(row, space.width - 2 * m.pad, kTileHigh);
    lv_obj_set_pos(row, space.x + m.pad, space.height - kTileHigh - m.pad);
    for (const auto & item : items) {
        if (!(layout_.parts & item.part)) {
            continue;
        }
        lv_obj_t * tile = card(row);
        lv_obj_set_flex_grow(tile, 1);
        lv_obj_set_height(tile, LV_PCT(100));
        lv_obj_align(label(tile, item.icon, item.color, &ui_font_28), LV_ALIGN_LEFT_MID, 0, 0);
        Tile & entry = tiles_[tileCount_++];
        entry.part   = item.part;
        entry.title  = label(tile, item.text, color::kMuted, &ui_font_14);
        lv_obj_align(entry.title, LV_ALIGN_TOP_LEFT, 42, 0);
        entry.value  = label(tile, "");
        entry.detail = label(tile, "", color::kMuted, &ui_font_14);
        lv_obj_align(entry.value, LV_ALIGN_BOTTOM_LEFT, 42, 0);
        const bool narrow = item.part == PartHotWater; // kurzer Wert, dafür eine lange Überschrift
        lv_obj_align(entry.detail, narrow ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_TOP_RIGHT, 0, narrow ? -2 : 0);
        lv_obj_set_user_data(tile, reinterpret_cast<void *>(static_cast<uintptr_t>(item.part)));
        lv_obj_add_event_cb(
            tile,
            [](lv_event_t * event) {
                switch (reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(event)))) {
                case PartHotWater:
                    openSection(Section::HotWater);
                    return;
                case PartGenerator:
                    return push(makeEntityListPage(app::List::Generator, tr(Text::Generator)));
                default:
                    return push(makeEntityListPage(app::List::Solar, tr(Text::Solar)));
                }
            },
            LV_EVENT_CLICKED,
            nullptr);
    }
}

void OverviewPage::fillTile(Tile & tile, const app::PlantValues & plant, float hotWater) {
    char degrees[16];
    char value[80]  = "";
    char detail[80] = "";
    switch (tile.part) {
    case PartHotWater:
        formatDegrees(hotWater, value, sizeof(value));
        if (plant.charging) {
            snprintf(detail, sizeof(detail), "%s", tr(Text::WaterHeating));
        } else if (!std::isnan(plant.hotWaterTarget)) {
            formatDegrees(plant.hotWaterTarget, degrees, sizeof(degrees));
            snprintf(detail, sizeof(detail), tr(Text::WaterTarget), degrees);
        }
        break;
    case PartGenerator:
        formatDegrees(plant.flow, degrees, sizeof(degrees));
        snprintf(value, sizeof(value), tr(Text::Flow), degrees);
        if (!std::isnan(plant.pressure)) {
            formatNumber(plant.pressure, 0.1f, "bar", detail, sizeof(detail));
        }
        break;
    default:
        formatDegrees(plant.collector, degrees, sizeof(degrees));
        snprintf(value, sizeof(value), tr(Text::Collector), degrees);
        if (!std::isnan(plant.solarToday)) {
            formatNumber(plant.solarToday / 1000, 0.1f, "kWh", degrees, sizeof(degrees));
            snprintf(detail, sizeof(detail), tr(Text::SolarToday), degrees);
        } else {
            snprintf(detail, sizeof(detail), "%s", plant.solarPump ? tr(Text::SolarRunning) : tr(Text::SolarIdle));
        }
        break;
    }
    if (!strcmp(lv_label_get_text(tile.value), value) && !strcmp(lv_label_get_text(tile.detail), detail)) {
        return;
    }
    // Manche Sprachen brauchen mehr Platz. Dann wird der Wert kleiner, oder die Überschrift entfällt, das Symbol genügt.
    setText(tile.detail, detail);
    lv_label_set_text(tile.value, value);
    lv_obj_set_style_text_font(tile.value, metrics().text, 0);
    lv_obj_set_hidden(tile.title, false);
    lv_obj_update_layout(tile.title);
    const int32_t room = lv_obj_get_content_width(lv_obj_get_parent(tile.title)) - 42;
    const int32_t side = lv_obj_get_width(tile.detail) + 6;
    fit(tile.value, tile.part == PartHotWater ? room - side : room);
    lv_obj_set_hidden(tile.title, tile.part != PartHotWater && lv_obj_get_width(tile.title) + side > room);
}

void OverviewPage::openStatus() {
    if (minimal_) {
        openMinimalStatus(services().heating.link(), common_);
    } else if (services().heating.link() != app::Link::Online) {
        push(makeSetupPage());
    } else if (common_.fault[0]) {
        push(makeFaultPage(common_.fault));
    } else if (services().remote && services().remote->use() == app::SensorUse::Failed) {
        openSensorLost();
    } else if (layout_.parts & PartGenerator) {
        push(makeEntityListPage(app::List::Generator, tr(Text::Generator)));
    }
}

void OverviewPage::tick() {
    app::HeatingService & heating = services().heating;
    const app::Link       link    = heating.link();
    if (!(readLayout() == layout_)) {
        rebuild();
        return;
    }
    common_ = heating.home();

    char           line[80];
    const uint32_t time = heating.localTime();
    formatLocalTime(time, line, sizeof(line));
    setText(clock_, line);
    line[0] = '\0';
    if (time) {
        const Date date = dateFromTime(time);
        char       day[16];
        formatDate(date, tr(Text::FormatDate), day, sizeof(day));
        snprintf(line, sizeof(line), tr(Text::WeekdayDate), tr(Text::ShortMonday, weekday(time)), day);
    }
    if (!demo_) {
        setText(date_, line);
    }

    const Status status = statusOf(link, common_, true);
    setText(statusIcon_, status.icon);
    setColor(statusIcon_, status.color);
    setText(statusText_, status.text);
    formatOutdoor(common_.outdoor, line, sizeof(line));
    setText(outdoor_, line);

    for (uint8_t i = 0; i < shownCount_; i++) {
        panels_[shown_[i] - 1].tick(shown_[i], link == app::Link::Online);
    }
    const app::PlantValues plant = heating.plant();
    for (uint8_t i = 0; i < tileCount_; i++) {
        fillTile(tiles_[i], plant, common_.hotWater);
    }
    if (minimal_ && layout_.parts & PartHotWater) {
        water_.tick(common_.hotWater, plant);
    }
}

} // namespace

Page * makeOverviewPage() {
    return kLarge ? new OverviewPage : nullptr;
}

} // namespace ui
