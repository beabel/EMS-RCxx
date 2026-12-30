#include <cstdio>

#include "ui/logic/connection.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

/// Es gibt immer nur eine Anzeige: auf kleinen Displays auf der Startseite, auf großen unten in der Leiste.
struct Badge {
    lv_obj_t * box     = nullptr;
    lv_obj_t * wifi    = nullptr;
    lv_obj_t * gateway = nullptr;
    Connection shown{};
};
Badge badge;

/// Farbe und Zeichen, damit der Zustand auch ohne Farbe zu erkennen ist
void show(lv_obj_t * label, const char * name, Health health) {
    static constexpr struct {
        uint32_t     color;
        const char * mark;
    } kLooks[] = {{color::kMuted, ""}, {color::kWarning, " ..."}, {color::kGood, ""}, {color::kWarning, " \uf071"}, {color::kError, " \uf00d"}}; // Reihenfolge von Health
    const auto & look = kLooks[static_cast<uint8_t>(health)];
    lv_label_set_text_fmt(label, "%s%s", name, look.mark);
    lv_obj_set_style_text_color(label, lv_color_hex(look.color), 0);
}

Connection current() {
    return connectionOf(services().network.state(), services().heating.link(), services().settings.load());
}

void paint(const Connection & connection) {
    badge.shown = connection;
    show(badge.wifi, icon::kWifi, connection.wifi);
    if (!kLarge && services().settings.load().demo) { // große Displays sagen es neben der Uhr
        lv_label_set_text(badge.gateway, tr(Text::Simulation));
        lv_obj_set_style_text_color(badge.gateway, lv_color_hex(color::kWarning), 0);
    } else {
        show(badge.gateway, "EMS", connection.gateway);
    }
}

} // namespace

lv_obj_t * connectionBadge(lv_obj_t * parent, void (*onClick)(lv_event_t *)) {
    lv_obj_t * obj = box(parent);
    lv_obj_set_size(obj, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(obj, 6, 0);
    lv_obj_set_clickable(obj, true);
    lv_obj_set_ext_click_area(obj, metrics().pad * 2);
    lv_obj_add_event_cb(obj, onClick, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(obj, [](lv_event_t * event) {
        if (lv_event_get_target_obj(event) == badge.box) {
            badge = {};
        }
    }, LV_EVENT_DELETE, nullptr);
    badge.box     = obj;
    badge.wifi    = label(obj, "", color::kText, kLarge ? &ui_font_20 : &ui_font_14);
    badge.gateway = label(obj, "", color::kText, &ui_font_14);
    paint(current());
    return obj;
}

void tickConnectionBadge() {
    if (!badge.box) {
        return;
    }
    const Connection now = current();
    if (!(now == badge.shown)) {
        paint(now);
    }
}

} // namespace ui
