#include <Arduino.h>
#include <lvgl.h>

#include "app/demo_gateway.h"
#include "app/demo_store.h"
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

hal::NvsSettingsStore   storedSettings;
app::DemoStore          settings(storedSettings); // für alle außer dem WLAN
hal::Wifi               wifi(storedSettings);
hal::RemoteSessionNvs   remoteStore;
hal::NvsCurveStore      curveStore;
hal::OtaTarget          firmwareTarget;
hal::HttpsDownloader    downloader;
hal::FirmwareUpdater    updater(downloader, firmwareTarget, UPDATE_REPOSITORY);

bool                     displayReady = false;
app::UpdateJob           updateJob    = app::UpdateJob::None; // sonst läuft nur das Update
app::RoomSensorService * roomSensor   = nullptr; // steht, bevor Heizkurve und Webserver starten
app::RemoteService *     remoteService = nullptr; // nullptr: noch nicht angelegt, etwa im Update-Modus
app::HeatingServiceImpl * heating     = nullptr; // echtes Gateway oder erfundene Anlage, steht nach setup()
app::History *           history      = nullptr; // nur auf Displays für die ganze Anlage

float roomTemperature() {
    return roomSensor->state(millis()).temperature;
}

web::RoomReading roomReading() {
    static constexpr const char * kHealth[] = {"off", "notFound", "ok", "failed", "implausible"}; // Reihenfolge von SensorHealth
    const app::SensorState        state     = roomSensor->state(millis());
    web::RoomReading              out{state.temperature, state.humidity, kHealth[static_cast<uint8_t>(state.health)], core::sensorModelName(state.model)};
    web::addSensorUse(out, remoteService);
    return out;
}

uint32_t clockMs() {
    return millis();
}

/// Der Schreibschutz ist nur für die erfundene Anlage offen. Mit einem echten Transport ließe sich das nicht übersetzen.
app::HeatingServiceImpl & startHeating() {
    if (settings.active()) {
        static app::DemoGateway demo(settings, hal::BOARD.role == hal::DeviceRole::System, clockMs);
        return *new app::HeatingServiceImpl(demo, settings, core::WritePolicy::Production, core::kBuildSingleCircuit);
    }
    static hal::EspHttpTransport transport;
    auto &                       service = *new app::HeatingServiceImpl(transport, settings);
    transport.begin(service.gatewayHost());
    return service;
}

/// Startet neu, sobald die Simulation ein- oder ausgeschaltet wurde. Die Antwort an den Browser geht vorher noch raus.
void checkSimulation() {
    static uint32_t checkedAt = 0;
    static uint8_t  seen      = 0;
    if (millis() - checkedAt < 1000) {
        return;
    }
    checkedAt = millis();
    seen      = settings.restartNeeded() ? seen + 1 : 0;
    if (seen == 3) {
        hal::confirmFirmware(); // sonst käme nach einem Update hier die alte Fassung zurück
        ESP.restart();
    }
}

} // namespace

// Üblich sind 8 KB. Auf dem 2,8"-Display blieben beim Bedienen davon nur rund 1 KB frei (Diagnosezeile, "Anzeige").
SET_LOOP_TASK_STACK_SIZE(10 * 1024);

void setup() {
    Serial.begin(115200);
    hal::diagnosticsBegin();
    if (!storedSettings.begin()) {
        Serial.println("Einstellungen lassen sich nicht speichern");
    }
    settings.begin(core::kBuildSingleCircuit ? 1 : 0); // ein Kreis ist vorgewählt, damit die Simulation gleich etwas zeigt
    displayReady = hal::displayBegin(settings.load().flipped);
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
    const bool                      simulated = settings.active();
    static app::RemoteSessionMemory simulatedSession; // die Sitzung im Flash gehört zur echten Anlage
    static app::RemoteJob           remote(roomSensor->manager(), settings, simulated ? static_cast<app::RemoteSessionStorage &>(simulatedSession) : remoteStore);
    remoteService                      = &remote;
    heating                            = &startHeating();
    static app::HeatCurveJob heatCurve(*heating, settings, curveStore, roomTemperature);
    heating->addJob(remote);
    if (simulated) {
        Serial.println("Simulierte Anlage, keine Verbindung zum Gateway");
    } else { // die Heizkurve merkt sich etwas im Flash, das gehört nur zur echten Anlage
        heating->addJob(heatCurve);
    }
    if (displayReady) {
        if constexpr (hal::BOARD.role == hal::DeviceRole::System) {
            history = new app::History; // 40 KB, liegen im PSRAM
        }
        ui::begin({*heating, settings, wifi, remoteService, simulated ? nullptr : &heatCurve, roomSensor, hal::displayBrightness, history, hal::displayFlip, &updater, hal::deviceValues});
    }

    if (!web::begin(settings, *heating, wifi, heatCurve, updater, firmwareTarget, roomReading)) {
        Serial.println("Weboberfläche startet nicht");
    }
    if (!hal::startNetworkTask(wifi, *heating, simulated)) {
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
    hal::diagnosticsUpdate(heating->link() == app::Link::Online, displayReady);
    hal::displayButton();
    checkSimulation();
    wifi.allowRoaming(!updater.busy());
    if (!displayReady) {
        delay(5);
        return;
    }
    if (history) {
        history->tick(millis(), *heating);
    }
    ui::update();
    const uint32_t wait = lv_timer_handler();
    delay(wait < 5 ? wait + 1 : 5);
}
