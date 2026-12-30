#include <Arduino.h>
#include <lvgl.h>

#include "app/heat_curve_job.h"
#include "app/heating_service_impl.h"
#include "app/remote_job.h"
#include "hal/board.h"
#include "hal/curve_store.h"
#include "hal/diagnostics.h"
#include "hal/display.h"
#include "hal/firmware_update.h"
#include "hal/http_transport.h"
#include "hal/network_task.h"
#include "hal/remote_session_nvs.h"
#include "hal/room_sensor.h"
#include "hal/settings_store.h"
#include "hal/wifi.h"
#include "ui/app.h"
#include "version.h"
#include "web/web_server.h"

namespace {

hal::NvsSettingsStore   settings;
hal::EspHttpTransport   transport;
hal::Wifi               wifi(settings);
app::HeatingServiceImpl heating(transport, settings);
hal::RemoteSessionNvs   remoteStore;
hal::NvsCurveStore      curveStore;
hal::OtaTarget          firmwareTarget;
hal::HttpsDownloader    downloader;
hal::FirmwareUpdater    updater(downloader, firmwareTarget, UPDATE_REPOSITORY);

bool                     displayReady = false;
app::UpdateJob           updateJob    = app::UpdateJob::None; // sonst läuft nur das Update
app::RoomSensorService * roomSensor   = nullptr; // steht, bevor Heizkurve und Webserver starten

app::History *           history      = nullptr; // nur auf Displays für die ganze Anlage

float roomTemperature() {
    return roomSensor->state(millis()).temperature;
}

web::RoomReading roomReading() {
    static constexpr const char * kHealth[] = {"off", "notFound", "ok", "failed", "implausible"}; // Reihenfolge von SensorHealth
    const app::SensorState        state     = roomSensor->state(millis());
    return {state.temperature, state.humidity, kHealth[static_cast<uint8_t>(state.health)], core::sensorModelName(state.model)};
}

app::HeatCurveJob heatCurve(heating, settings, curveStore, roomTemperature);

} // namespace

void setup() {
    Serial.begin(115200);
    hal::diagnosticsBegin();
    if (!settings.begin()) {
        Serial.println("Einstellungen lassen sich nicht speichern");
    }
    transport.begin(heating.gatewayHost());
    displayReady = hal::displayBegin();
    updateJob = hal::takeUpdateJob(updater);
    if (updateJob != app::UpdateJob::None) {
        Serial.println("Update-Modus");
        if (displayReady) {
            ui::showUpdateNotice(settings.load().language);
        }
        wifi.begin();
        hal::watchdogBegin();
        return;
    }
    if (!displayReady) {
        Serial.println("Display startet nicht, Netz und Weboberfläche laufen weiter");
    }

    // Der Sensor braucht die geladenen Einstellungen, das Fernthermostat den Sensor.
    roomSensor = &hal::roomSensorBegin(settings);
    static app::RemoteJob remote(roomSensor->manager(), settings, remoteStore);
    heating.addJob(remote);
    heating.addJob(heatCurve);
    if (displayReady) {
        if constexpr (hal::BOARD.role == hal::DeviceRole::System) {
            history = new app::History; // 40 KB, liegen im PSRAM
        }
        ui::begin({heating, settings, wifi, &remote, &heatCurve, roomSensor, hal::displayBrightness, history});
    }

    if (!web::begin(settings, heating, wifi, heatCurve, updater, firmwareTarget, roomReading)) {
        Serial.println("Weboberfläche startet nicht");
    }
    if (!hal::startNetworkTask(wifi, heating)) {
        Serial.println("Netzwerk-Task startet nicht");
    }
    hal::watchdogBegin();
}

void loop() {
    if (updateJob != app::UpdateJob::None) {
        const bool connected = wifi.tick(millis()) == app::WifiPhase::Connected;
        hal::diagnosticsUpdate(false, displayReady);
        if (displayReady) {
            lv_timer_handler();
        }
        delay(20);
        hal::updateModeLoop(updater, updateJob, connected);
        return;
    }
    web::loop();
    hal::diagnosticsUpdate(heating.link() == app::Link::Online, displayReady);
    hal::displayButton();
    if (!displayReady) {
        delay(5);
        return;
    }
    if (history) {
        history->tick(millis(), heating);
    }
    ui::update();
    const uint32_t wait = lv_timer_handler();
    delay(wait < 5 ? wait + 1 : 5);
}
