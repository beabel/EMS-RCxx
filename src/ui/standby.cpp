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
    lv_obj_set_style_text_color(standby, lv_color_hex(color::kText), 0); // die oberste Ebene schreibt sonst schwarz
    lv_obj_set_style_pad_all(standby, m.pad, 0);
    lv_obj_set_flex_flow(standby, LV_FLEX_FLOW_COLUMN);
    label(standby, "", color::kText, kLarge ? &ui_font_160 : &ui_font_88);
    label(standby, "", color::kText, &ui_font_48);
    label(standby, "", color::kMuted, m.title);
    lv_obj_t * fault = label(standby, "", color::kText, m.title);
    lv_label_set_long_mode(fault, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(fault, width);
}

/// Was stundenlang an einer Stelle steht, bleibt auf dem Display danach schwach sichtbar. Darum steht jede Minute alles woanders.
void wander(lv_obj_t * standby) {
    constexpr lv_flex_align_t down[]   = {LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END};
    constexpr lv_flex_align_t across[] = {LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END};
    const uint32_t            place    = lv_tick_get() / 60000 % 9;
    const lv_flex_align_t     y        = down[place % 3];
    const lv_flex_align_t     x        = across[(place + place / 3) % 3];
    if (lv_obj_get_style_flex_main_place(standby, LV_PART_MAIN) != y || lv_obj_get_style_flex_cross_place(standby, LV_PART_MAIN) != x) {
        lv_obj_set_flex_align(standby, y, x, x);
        lv_obj_set_style_text_align(standby, x == LV_FLEX_ALIGN_START ? LV_TEXT_ALIGN_LEFT : x == LV_FLEX_ALIGN_END ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER, 0);
    }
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
    lv_obj_set_style_bg_opa(standby, LV_OPA_COVER, 0); // auch bei dunklem Bildschirm, sonst prägt sich die Startseite darunter ein
    lv_obj_set_style_bg_color(standby, lv_color_black(), 0);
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
    wander(standby);
    app::HeatingService & heating = services().heating;
    const app::HomeValues values  = heating.home();
    const app::Link       link    = heating.link();
    char                  text[sizeof(values.fault) + 40];

    formatLocalTime(heating.localTime(), text, sizeof(text));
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
    formatOutdoor(online ? values.outdoor : NAN, text, sizeof(text));
    show(lv_obj_get_child(standby, 2), text);

    const Status status = statusOf(link, values, true);
    text[0]             = '\0';
    if (!status.normal) {
        snprintf(text, sizeof(text), "%s %s", status.icon, status.text);
    }
    lv_obj_t * fault = lv_obj_get_child(standby, 3);
    setColor(fault, status.color);
    show(fault, text);
}

} // namespace ui
