#include "hal/network_task.h"

#include <Arduino.h>
#include <sys/time.h>

#include <ctime>

#include "hal/http_transport.h"

namespace hal {
namespace {

constexpr uint32_t kStackBytes = 8 * 1024;
constexpr time_t   kClockValid = 1767225600; // 2026: davor wurde die Uhr noch nicht gestellt

struct Context {
    Wifi *                    wifi;
    app::HeatingServiceImpl * heating;
    bool                      simulated;
} context;

TaskHandle_t task = nullptr;

void run(void *) {
    context.wifi->begin();
    app::Link shown = app::Link::NotConfigured;
    while (true) {
        networkAlive();
        const app::WifiPhase phase = context.wifi->tick(millis(), context.heating->writeState() != app::WriteState::Pending);
        if (context.wifi->switching()) { // wenige Sekunden warten, statt Anfragen scheitern zu lassen
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        context.heating->tick(millis(), context.simulated ? app::WifiPhase::Connected : phase);

        context.wifi->useGatewayTimeServer(context.heating->gatewayTimeServer());

        const app::Link link = context.heating->link();
        if (link == app::Link::Online && time(nullptr) < kClockValid && context.heating->gatewayClock() > kClockValid) {
            // Ohne Internet erreicht das Display keinen Zeitserver. Meldet er sich später doch, gilt dessen Zeit.
            const timeval clock = {.tv_sec = static_cast<time_t>(context.heating->gatewayClock()), .tv_usec = 0};
            settimeofday(&clock, nullptr);
        }
        if (link != shown) { // nur Zustand und Speicher, nie Adressen oder Zugangsdaten
            shown = link;
            Serial.printf("Verbindung: %u, Heap frei %u, Stapelreserve %u\n", static_cast<unsigned>(link), static_cast<unsigned>(ESP.getFreeHeap()),
                          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

} // namespace

bool startNetworkTask(Wifi & wifi, app::HeatingServiceImpl & heating, bool simulated) {
    context = {&wifi, &heating, simulated};
    // Kern 0 wie das Funkmodul, loop() mit der Oberfläche läuft auf Kern 1
    return xTaskCreatePinnedToCore(run, "netz", kStackBytes, nullptr, 1, &task, 0) == pdPASS;
}

uint32_t networkStackReserve() {
    return task ? uxTaskGetStackHighWaterMark(task) : 0;
}

} // namespace hal
