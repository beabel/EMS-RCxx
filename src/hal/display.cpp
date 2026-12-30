#include "display.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <lvgl.h>

#include "board.h"
#include "panel.h"

namespace {

Panel   panel;
uint8_t upright = 0; ///< Drehung von LovyanGFX, in der das Bild bei üblichem Einbau aufrecht steht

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

#if defined(BOARD_ESP32_2432S028)

constexpr uint8_t  kBootButton = 0;
constexpr uint32_t kHoldMs     = 3000;

app::DisplayModel model = app::DisplayModel::St7789;

/// Sendet einen Befehl und liest danach "bits" Bit. Von Hand getaktet, weil das Modell vor dem Start des SPI-Busses feststehen muss.
uint32_t readRegister(uint8_t command, uint8_t skip, uint8_t bits) {
    const auto clock = [](bool level) {
        digitalWrite(Panel::kSclk, level);
        delayMicroseconds(2);
    };
    digitalWrite(Panel::kDc, LOW);
    digitalWrite(Panel::kCs, LOW);
    for (uint8_t mask = 0x80; mask; mask >>= 1) {
        digitalWrite(Panel::kMosi, (command & mask) != 0);
        clock(true);
        clock(false);
    }
    digitalWrite(Panel::kDc, HIGH);
    uint32_t value = 0;
    for (uint8_t i = 0; i < skip + bits; i++) {
        value = value << 1 | static_cast<uint32_t>(digitalRead(Panel::kMiso)); // vor der steigenden Flanke, danach gibt manches Display die Leitung frei
        clock(true);
        clock(false);
    }
    digitalWrite(Panel::kCs, HIGH);
    return bits < 32 ? value & ((1UL << bits) - 1) : value;
}

/// Ein von Hand gewähltes Modell hat Vorrang vor der Kennung des Displays.
void chooseModel() {
    for (const gpio_num_t pin : {Panel::kCs, Panel::kDc, Panel::kSclk, Panel::kMosi}) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, pin == Panel::kCs);
    }
    pinMode(Panel::kMiso, INPUT_PULLDOWN); // ohne Antwort 0
    pinMode(kBootButton, INPUT_PULLUP);
    readRegister(0x01, 0, 0); // zurücksetzen, das Display hat keine eigene Reset-Leitung
    delay(120);
    const uint32_t id     = readRegister(0x04, 1, 24);
    const uint32_t chipId = readRegister(0xD3, 0, 32);
    model                 = app::detectDisplay(id, chipId);

    Preferences prefs;
    bool        manual = false;
    if (prefs.begin("display", true)) {
        const uint8_t saved = prefs.getUChar("model", app::kDisplayModels);
        manual              = saved < app::kDisplayModels;
        if (manual) {
            model = static_cast<app::DisplayModel>(saved);
        }
        prefs.end();
    }
    Serial.printf("Display: Kennung %06lX, %08lX, %s%s\n", static_cast<unsigned long>(id), static_cast<unsigned long>(chipId),
                  app::displayModelName(model), manual ? " (von Hand)" : "");
    panel.use(model);
}

#endif

} // namespace

namespace hal {

void displayButton() {
#if defined(BOARD_ESP32_2432S028)
    static uint32_t since = 0;
    const uint32_t  now   = millis();
    if (digitalRead(kBootButton) == HIGH) {
        since = 0;
    } else if (since == 0) {
        since = now | 1; // 0 heißt nicht gedrückt
    } else if (now - since >= kHoldMs) {
        Preferences prefs;
        if (prefs.begin("display", false)) {
            prefs.putUChar("model", static_cast<uint8_t>(app::nextDisplayModel(model)));
            prefs.end();
        }
        ESP.restart();
    }
#endif
}

const char * displayPanel() {
#if defined(BOARD_ESP32_2432S028)
    return app::isIli9341(model) ? "ILI9341" : "ST7789";
#else
    return "";
#endif
}

bool displayBegin(bool flipped) {
#if defined(BOARD_ESP32_2432S028)
    chooseModel();
#endif
    if (!panel.init()) {
        return false;
    }
    upright = panel.width() < panel.height() ? 1 : 0; // das 2,8"-Panel startet im Hochformat
    panel.setRotation(flipped ? upright + 2 : upright);
    displayBrightness(80);
    if constexpr (BOARD.hasPsram) {
        // Listen und Oberfläche bestehen aus vielen kleinen Blöcken. Ohne diese Grenze füllten sie das interne RAM,
        // das WLAN und Bildausgabe brauchen.
        heap_caps_malloc_extmem_enable(64);
    }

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

void displayFlip(bool flipped) {
    panel.setRotation(flipped ? upright + 2 : upright);
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
}

void displayBrightness(uint8_t percent) {
    panel.setBrightness(percent >= 100 ? 255 : percent * 255 / 100);
}

} // namespace hal
