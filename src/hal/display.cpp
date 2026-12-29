#include "display.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <lvgl.h>

#include "board.h"
#include "panel.h"

namespace {

Panel panel;

/// Zeilen je Teilpuffer: ein Zehntel der Bildschirmhöhe.
constexpr uint32_t BUFFER_LINES = hal::BOARD.height / 10;
constexpr uint32_t BUFFER_BYTES = hal::BOARD.width * BUFFER_LINES * sizeof(uint16_t);

void flush(lv_display_t * display, const lv_area_t * area, uint8_t * pixels) {
    panel.pushImage(area->x1, area->y1, lv_area_get_width(area), lv_area_get_height(area), reinterpret_cast<lgfx::rgb565_t *>(pixels));
    lv_display_flush_ready(display);
}

void readTouch(lv_indev_t *, lv_indev_data_t * data) {
    int32_t x = 0;
    int32_t y = 0;
    if (panel.getTouch(&x, &y)) {
        data->point.x = x;
        data->point.y = y;
        data->state   = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

uint32_t tick() {
    return millis();
}

} // namespace

namespace hal {

bool displayBegin() {
    if (!panel.init()) {
        return false;
    }
    if (panel.width() < panel.height()) {
        panel.setRotation(1); // das 2,8"-Panel startet im Hochformat
    }
    displayBrightness(80);

    // Puffer einmal beim Start anlegen und behalten; internes RAM ist deutlich schneller als PSRAM.
    void * buffer = heap_caps_malloc(BUFFER_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (buffer == nullptr) {
        return false;
    }

    lv_init();
    lv_tick_set_cb(tick);

    lv_display_t * display = lv_display_create(BOARD.width, BOARD.height);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, buffer, nullptr, BUFFER_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);

    lv_indev_t * touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, readTouch);
    return true;
}

void displayBrightness(uint8_t percent) {
    panel.setBrightness(percent >= 100 ? 255 : percent * 255 / 100);
}

} // namespace hal
