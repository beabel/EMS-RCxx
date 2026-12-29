#include "ui/start_screen.h"

#include <lvgl.h>

namespace ui {

void showStartScreen(const hal::BoardCapabilities & board) {
    lv_obj_t * screen = lv_screen_active();
    lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(screen, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t * title = lv_label_create(screen);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_label_set_text_static(title, "EMS-RCxx");

    lv_obj_t * info = lv_label_create(screen);
    lv_label_set_text_fmt(info, "%s, %u x %u", board.name, board.width, board.height);
}

} // namespace ui
