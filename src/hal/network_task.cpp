#include "hal/network_task.h"

#include <Arduino.h>

namespace hal {
namespace {

constexpr uint32_t kStackBytes = 8 * 1024;

struct Context {
    Wifi *                    wifi;
    app::HeatingServiceImpl * heating;
} context;

void run(void *) {
    context.wifi->begin();
    app::Link shown = app::Link::NotConfigured;
    while (true) {
        const app::WifiPhase phase = context.wifi->tick(millis());
        context.heating->tick(millis(), phase);

        const app::Link link = context.heating->link();
        if (link != shown) { // nur Zustand und Speicher, nie Adressen oder Zugangsdaten
            shown = link;
            Serial.printf("Verbindung: %u, Heap frei %u, Stapelreserve %u\n", static_cast<unsigned>(link), static_cast<unsigned>(ESP.getFreeHeap()),
                          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

} // namespace

bool startNetworkTask(Wifi & wifi, app::HeatingServiceImpl & heating) {
    context = {&wifi, &heating};
    // Kern 0 wie das Funkmodul, loop() mit der Oberfläche läuft auf Kern 1
    return xTaskCreatePinnedToCore(run, "netz", kStackBytes, nullptr, 1, nullptr, 0) == pdPASS;
}

} // namespace hal
