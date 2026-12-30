#include <cstdio>
#include <cstring>

#include "hal/board.h"
#include "ui/circuit_panel.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {

const char * linkText(app::Link link) {
    switch (link) {
    case app::Link::NotConfigured:
        return tr(Text::LinkNotConfigured);
    case app::Link::WifiConnecting:
        return tr(Text::LinkConnecting);
    case app::Link::WifiFailed:
        return tr(Text::LinkNoWifi);
    case app::Link::GatewayUnreachable:
        return tr(Text::LinkNoGateway);
    case app::Link::Unauthorized:
        return tr(Text::LinkUnauthorized);
    case app::Link::UnsupportedFirmware:
        return tr(Text::LinkOldFirmware);
    case app::Link::Online:
        return tr(Text::LinkOnline);
    }
    return "";
}

namespace {

/// Hauptseite der kleinen Displays: ein Heizkreis und der Weg zu allem anderen
class HomePage : public Page {
  public:
    void build(lv_obj_t * root) override;
    void tick() override;

    void background() override {
        panel_.background(services().settings.load().circuit);
    }
    void written(bool ok) override {
        panel_.written(ok);
    }

  private:
    void openStatus();

    app::HomeValues values_;
    CircuitPanel    panel_;

    lv_obj_t * clock_;
    lv_obj_t * name_;
    lv_obj_t * link_;
    lv_obj_t * status_;
    lv_obj_t * statusIcon_;
    lv_obj_t * statusText_;
    lv_obj_t * outdoor_;
};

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
    if (services().settings.load().demo) {
        lv_obj_align(label(root, tr(Text::Simulation), color::kWarning), LV_ALIGN_TOP_RIGHT, -m.pad, m.pad);
        lv_obj_set_hidden(link_, true);
    }

    const int32_t top    = line + 2 * m.pad;
    const int32_t status = line + 2 * m.pad;
    const int32_t middle = high - top - CircuitPanel::programHeight() - status - tiles - 4 * m.pad;
    panel_.build(root, 0, top, width, middle, CircuitPanel::Shape::Wide, [this] { openStatus(); });

    status_ = card(root);
    lv_obj_set_pos(status_, m.pad, top + middle + CircuitPanel::programHeight() + 2 * m.pad);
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
    } items[] = {{icon::kFire, tr(Text::Heating), color::kHeat}, {icon::kWater, tr(Text::HotWater), color::kWater}, {icon::kHoliday, tr(Text::Holiday), color::kGood}, {icon::kSettings, tr(Text::More), color::kMuted}};
    lv_obj_t * row = bar(root);
    lv_obj_set_size(row, width - 2 * m.pad, tiles);
    lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -m.pad);
    for (const auto & item : items) {
        lv_obj_t * tile = card(row);
        lv_obj_set_flex_grow(tile, 1);
        lv_obj_set_height(tile, LV_PCT(100));
        lv_obj_set_style_pad_all(tile, m.pad / 4, 0);
        lv_obj_align(label(tile, item.icon, item.color, &ui_font_20), LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_t * text = label(tile, item.text);
        lv_obj_align(text, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_update_layout(text); // lange Wörter bekommen mehr Platz, etwa "Riscaldamento"
        lv_obj_set_style_min_width(tile, lv_obj_get_width(text) + 2 * (m.pad / 4 + 1), 0);
        lv_obj_add_event_cb(
            tile,
            [](lv_event_t * event) {
                switch (lv_obj_get_index(lv_event_get_current_target_obj(event))) {
                case 0:
                    return push(makeEntityListPage(app::List::Circuit, tr(Text::Heating)));
                case 1:
                    return push(makeEntityListPage(app::List::HotWater, tr(Text::WarmWater)));
                case 2:
                    return push(makeEntityListPage(app::List::Holiday, tr(Text::Holiday)));
                default:
                    return push(makeSettingsPage());
                }
            },
            LV_EVENT_CLICKED,
            nullptr);
    }
    tick();
}

void HomePage::openStatus() {
    const app::Settings settings = services().settings.load();
    if (services().heating.link() != app::Link::Online) {
        push(makeSetupPage());
    } else if (settings.circuit == 0) {
        push(makeCircuitPage());
    } else if (values_.fault[0]) {
        push(makeFaultPage(values_.fault));
    } else {
        push(makeEntityListPage(app::List::Circuit, tr(Text::Heating)));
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
        snprintf(text, sizeof(text), tr(Text::Circuit), settings.circuit);
    }
    setText(name_, settings.circuit ? text : "");
    setText(link_, link == app::Link::Online ? icon::kWifi : icon::kOffline);

    Status status = statusOf(link, values_);
    core::SystemInfo system;
    // Ohne Regler, etwa nur mit Kessel oder Wärmepumpe, gibt es nichts zu wählen.
    if (link == app::Link::Online && settings.circuit == 0 && services().heating.system(system) && system.heatingCircuits) {
        status = {icon::kInfo, color::kWarning, tr(Text::ChooseCircuitFirst), false};
    }
    setText(statusIcon_, status.icon);
    lv_obj_set_style_text_color(statusIcon_, lv_color_hex(status.color), 0);
    setText(statusText_, status.text);
    panel_.tick(settings.circuit, link == app::Link::Online);
    text[0] = '\0';
    if (status.normal && !std::isnan(values_.outdoor)) {
        char degrees[12];
        formatDegrees(values_.outdoor, degrees, sizeof(degrees));
        snprintf(text, sizeof(text), tr(Text::Outdoor), degrees);
    }
    setText(outdoor_, text);
}

} // namespace

Page * makeHomePage() {
    return new HomePage;
}

} // namespace ui
