#include <cstdio>

#include "hal/board.h"
#include "ui/circuit_panel.h"
#include "ui/logic/texts.h"
#include "ui/logic/view_rules.h"
#include "ui/ui.h"

namespace ui {
namespace {

constexpr int kParts = 4; // Uhr, Raum, Außen, Störung, in dieser Reihenfolge

void buildClock(lv_obj_t * standby) {
    const Metrics & m     = metrics();
    const int32_t   width = hal::BOARD.width - 2 * m.pad;
    lv_obj_set_style_bg_opa(standby, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(standby, lv_color_black(), 0);
    lv_obj_set_style_text_color(standby, lv_color_hex(color::kText), 0); // die oberste Ebene schreibt sonst schwarz
    lv_obj_set_flex_flow(standby, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(standby, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(standby, "", color::kText, kLarge ? &ui_font_160 : &ui_font_88);
    label(standby, "", color::kText, &ui_font_48);
    label(standby, "", color::kMuted, m.title);
    lv_obj_t * fault = label(standby, "", color::kText, m.title);
    lv_label_set_long_mode(fault, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(fault, width);
    lv_obj_set_style_text_align(fault, LV_TEXT_ALIGN_CENTER, 0);
}

/// Heizkreis, dessen Raum die Uhr zeigt: der des Displays, sonst der einzige sichtbare. 0 = nicht eindeutig
uint8_t shownCircuit() {
    const app::Settings settings = services().settings.load();
    core::SystemInfo    info;
    if (settings.circuit || !kLarge || !services().heating.system(info)) {
        return settings.circuit;
    }
    const uint8_t visible = visibleCircuits(info, settings);
    return countBits(visible) == 1 ? circuitAt(visible, 0) : 0;
}

/// Leere Zeilen belegen keinen Platz, die übrigen verteilen sich neu.
void show(lv_obj_t * line, const char * text) {
    setText(line, text);
    lv_obj_set_hidden(line, !text[0]);
}

} // namespace

lv_obj_t * makeStandby() {
    lv_obj_t * standby = box(lv_layer_top());
    lv_obj_set_size(standby, LV_PCT(100), LV_PCT(100));
    lv_obj_set_clickable(standby, true);
    return standby;
}

void updateStandby(lv_obj_t * standby, bool clock) {
    if (!clock) {
        lv_obj_clean(standby);
        return;
    }
    if (lv_obj_get_child_count(standby) != kParts) {
        buildClock(standby);
    }
    app::HeatingService & heating = services().heating;
    const app::HomeValues values  = heating.home();
    const app::Link       link    = heating.link();
    char                  text[sizeof(values.fault) + 40];
    char                  degrees[16];

    text[0] = '\0';
    if (const uint32_t time = heating.localTime()) {
        const unsigned minutes = time / 60 % 1440;
        snprintf(text, sizeof(text), "%02u:%02u", minutes / 60, minutes % 60);
    }
    show(lv_obj_get_child(standby, 0), text);

    // Ohne Verbindung sind die Werte vom Gateway alt, dann lieber keine zeigen. Der eigene Sensor misst weiter.
    const bool      online = link == app::Link::Online;
    const uint8_t   hc     = shownCircuit();
    app::HomeValues room; // leer: Raum unbekannt
    if (online && hc) {
        room = heating.circuit(hc);
    }
    const float temperature = roomTemperature(hc, room);
    text[0]                 = '\0';
    if (!std::isnan(temperature)) {
        formatDegrees(temperature, text, sizeof(text));
    }
    show(lv_obj_get_child(standby, 1), text);
    text[0] = '\0';
    if (online && !std::isnan(values.outdoor)) {
        formatDegrees(values.outdoor, degrees, sizeof(degrees));
        snprintf(text, sizeof(text), tr(Text::Outdoor), degrees);
    }
    show(lv_obj_get_child(standby, 2), text);

    const Status status = statusOf(link, values);
    text[0]             = '\0';
    if (!status.normal) {
        snprintf(text, sizeof(text), "%s %s", status.icon, status.text);
    }
    lv_obj_t * fault = lv_obj_get_child(standby, 3);
    lv_obj_set_style_text_color(fault, lv_color_hex(status.color), 0);
    show(fault, text);
}

} // namespace ui
