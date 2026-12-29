#include <Arduino.h>
#include <lvgl.h>

#include "app/heating_service_impl.h"
#include "app/remote_job.h"
#include "hal/board.h"
#include "hal/display.h"
#include "hal/http_transport.h"
#include "hal/network_task.h"
#include "hal/remote_session_nvs.h"
#include "hal/room_sensor.h"
#include "hal/settings_store.h"
#include "hal/wifi.h"
#include "ui/start_screen.h"

namespace {

hal::NvsSettingsStore   settings;
hal::EspHttpTransport   transport;
hal::Wifi               wifi(settings);
app::HeatingServiceImpl heating(transport, settings);
hal::RemoteSessionNvs   remoteStore;

} // namespace

void setup() {
    Serial.begin(115200);
    if (!settings.begin()) {
        Serial.println("Einstellungen lassen sich nicht speichern");
    }
    transport.begin(heating.gatewayHost());
    if (!hal::displayBegin()) {
        Serial.println("Display startet nicht, Neustart in 5 s");
        delay(5000);
        ESP.restart();
    }
    ui::showStartScreen(hal::BOARD);

    // Der Sensor braucht die geladenen Einstellungen, das Fernthermostat den Sensor.
    app::RoomSensorService & roomSensor = hal::roomSensorBegin(settings);
    static app::RemoteJob    remote(roomSensor.manager(), settings, remoteStore);
    heating.addJob(remote);

    if (!hal::startNetworkTask(wifi, heating)) {
        Serial.println("Netzwerk-Task startet nicht");
    }
}

void loop() {
    const uint32_t wait = lv_timer_handler();
    delay(wait < 5 ? wait + 1 : 5);
}
