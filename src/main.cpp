#include <Arduino.h>
#include <lvgl.h>

#include "hal/board.h"
#include "hal/display.h"
#include "ui/start_screen.h"

void setup() {
    Serial.begin(115200);
    if (!hal::displayBegin()) {
        Serial.println("Display startet nicht, Neustart in 5 s");
        delay(5000);
        ESP.restart();
    }
    ui::showStartScreen(hal::BOARD);
}

void loop() {
    const uint32_t wait = lv_timer_handler();
    delay(wait < 5 ? wait + 1 : 5);
}
