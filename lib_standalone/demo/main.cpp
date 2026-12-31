/**
 * Live-Demo im Browser: die Oberfläche des Displays und die Endpunkte der Weboberfläche mit einer simulierten Anlage.
 * Beide teilen sich Einstellungen und Heizung wie auf dem Gerät. Läuft als WebAssembly und öffnet keine Netzwerkverbindung.
 *
 * Die Seite website/demo/ ruft die Funktionen mit "demo_" auf. Gebaut wird mit scripts/build_demo.py.
 */
#include <emscripten.h>
#include <lvgl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "MockSensorBus.h"
#include "app/demo_gateway.h"
#include "app/heating_service_impl.h"
#include "app/remote_job.h"
#include "app/room_sensor_service.h"
#include "hal/board.h"
#include "simulator/plants.h"
#include "simulator/services.h"
#include "ui/app.h"
#include "ui/ui.h"
#include "version.h"
#include "web/web_api.h"

// Aufrufe an die Seite
EM_JS(void, pageBrightness, (int percent), { Module.onBrightness(percent); });
EM_JS(void, pageFlip, (int flipped), { Module.onFlip(flipped); });
EM_JS(void, pageRestart, (), { Module.onRestart(); });

namespace {

constexpr bool     kWholePlant   = hal::BOARD.role == hal::DeviceRole::System;
constexpr uint32_t kGatewayMs    = 100; // Abstand zwischen zwei Abfragen
constexpr uint32_t kRestartMs    = 1500; // so lange bleibt die Antwort der Weboberfläche stehen
constexpr int      kHistorySteps = 3 * app::History::kPerDay;

/// Das Board, für das die Demo steht. hal::BOARD beschreibt nur den Simulator ohne Sensorpins.
constexpr const hal::BoardCapabilities & kShownBoard = kWholePlant ? hal::ESP32_8048S050C : hal::ESP32_2432S028;

constexpr uint32_t kSkipMs    = 10 * 1000; // Abstand der Abfragen auf dem Gerät, siehe HeatingServiceImpl::kHomeMs
constexpr int      kSkipSteps = 3; // zwei Fehlversuche, oder die längste Pause bis zum nächsten Verbinden

uint32_t skippedMs = 0;
int      skipSteps = 0;

/// Zeit seit dem Laden für LVGL
uint32_t tick() {
    return static_cast<uint32_t>(emscripten_get_now());
}
/// Uhr des Geräts. Sie springt vor, wenn die Seite die Verbindung ändert, damit niemand auf die nächsten Abfragen warten muss.
uint32_t millis() {
    return tick() + skippedMs;
}

/// Das Gateway hinter dem Display: die lebendige Anlage der Firmware oder eine der Anlagen mit festen Werten.
/// Auf Wunsch der Seite ist es nicht erreichbar.
class Gateway : public core::HttpTransport {
  public:
    simulator::Plant plant;
    app::DemoGateway living;
    bool             lively  = false; ///< die lebendige Anlage antwortet
    bool             offline = false;

    explicit Gateway(app::SettingsStore & store)
        : living(store, kWholePlant, millis) {
    }
    int open(const core::HttpRequest & request) override {
        // Die Mitschriften für Tests würden in einer langen Sitzung immer weiter wachsen.
        plant.received.clear();
        plant.busWrites.clear();
        plant.commands.clear();
        return offline ? -1 : source().open(request);
    }
    core::BodyReader & body() override {
        return source().body();
    }
    void close() override {
        source().close();
    }

  private:
    core::HttpTransport & source() {
        return lively ? static_cast<core::HttpTransport &>(living) : plant;
    }
};

class BrowserPlatform : public web::Platform {
  public:
    uint32_t restartAt = 0;

    void random(uint8_t * out, size_t size) override {
        std::random_device source;
        while (size--) {
            *out++ = static_cast<uint8_t>(source());
        }
    }
    /// Nur eine einfache Streuung für die Demo, das Display nimmt PBKDF2.
    bool hash(const char * password, const char * salt, uint8_t (&out)[kHashSize]) override {
        for (size_t i = 0; i < kHashSize; i++) {
            out[i] = static_cast<uint8_t>(std::hash<std::string>{}(std::to_string(i) + salt + password));
        }
        return true;
    }
    uint32_t now() override {
        return millis();
    }
    uint32_t freeHeap() override {
        return 74 * 1024;
    }
    void restart() override {
        restartAt = (millis() + kRestartMs) | 1;
    }
};

web::RoomReading roomReading();

struct Demo {
    simulator::MemoryStore   store;
    Gateway                  gateway{store};
    simulator::SimulatedNetwork network{store};
    simulator::SimulatedCurve   curve;
    MockSensorBus            sensorBus;
    app::RoomSensorService   sensor{sensorBus, store, kShownBoard.sensorDataPin, kShownBoard.sensorSclPin};
    app::RemoteSessionMemory session;
    app::RemoteJob           remote{sensor.manager(), store, session};
    app::HeatingServiceImpl  heating{gateway, store, !kWholePlant};
    app::History             history;
    simulator::SimulatedUpdater updater;
    BrowserPlatform          platform;
    web::WebApi              api{store, heating, network, curve, updater, roomReading, platform, kShownBoard};
    uint32_t                 gatewayAt = 0;
    bool                     simulated = false; ///< "Ohne Gateway testen" war beim Start gewählt
};

Demo *                demo = nullptr;
std::vector<uint16_t> frame(static_cast<size_t>(hal::BOARD.width) * hal::BOARD.height);
std::vector<uint32_t> pixels(frame.size()); ///< RGBA für das Canvas
bool                  changed = false;

lv_point_t finger{};
bool       touching = false;
bool       tapped   = false; ///< ein kurzer Tipp zwischen zwei Abfragen darf nicht verloren gehen

web::RoomReading roomReading() {
    static constexpr const char * kHealth[] = {"off", "notFound", "ok", "failed", "implausible"}; // Reihenfolge von SensorHealth
    const app::SensorState        state     = demo->sensor.state(millis());
    web::RoomReading             reading{state.temperature, state.humidity, kHealth[static_cast<uint8_t>(state.health)], core::sensorModelName(state.model)};
    web::addSensorUse(reading, &demo->remote);
    return reading;
}

void copyArea(lv_display_t * display, const lv_area_t * area, uint8_t *) {
    for (int32_t y = area->y1; y <= area->y2; y++) {
        const size_t row = static_cast<size_t>(y) * hal::BOARD.width;
        for (int32_t x = area->x1; x <= area->x2; x++) {
            const uint32_t p     = frame[row + x];
            const uint32_t red   = (p >> 11) * 255 / 31;
            const uint32_t green = (p >> 5 & 63) * 255 / 63;
            const uint32_t blue  = (p & 31) * 255 / 31;
            pixels[row + x]      = 0xFF000000u | blue << 16 | green << 8 | red;
        }
    }
    changed = true;
    lv_display_flush_ready(display);
}

void configure(app::Settings & s, int plant, bool fresh, const char * language) {
    snprintf(s.setupCode, sizeof(s.setupCode), "k7mwq4xr");
    s.screenOffMinutes = 0;
    snprintf(s.language, sizeof(s.language), "%s", fresh ? "" : language);
    if (fresh) {
        return;
    }
    snprintf(s.wifiSsid, sizeof(s.wifiSsid), "Zuhause");
    snprintf(s.wifiPassword, sizeof(s.wifiPassword), "nur-ein-beispiel");
    snprintf(s.gatewayHost, sizeof(s.gatewayHost), "ems-esp.local");
    snprintf(s.gatewayKey, sizeof(s.gatewayKey), "simulation");
    s.circuit    = plant < 0 ? app::DemoGateway::kFreeCircuit : 1; // dort lässt sich der Raumsensor ausprobieren
    s.viewChosen = 1; // "demo" bleibt aus, damit das Display WLAN und Gateway wie im echten Betrieb anzeigt
}

} // namespace

extern "C" {

/// Einmal aufrufen. Anlage -1 ist die lebendige Anlage aus der Firmware, alle anderen stehen in plants.h. "sensor": Raumsensor angeschlossen. Mit "saved" (demo_settings einer früheren Instanz) startet das Display neu, statt von vorn zu beginnen.
EMSCRIPTEN_KEEPALIVE void demo_start(int plant, int sensor, int fresh, const char * language, const app::Settings * saved) {
    lv_init();
    lv_tick_set_cb(tick);
    demo = new Demo;
    Demo & d = *demo;
    simulator::loadPlant(d.gateway.plant, plant);
    if (saved) {
        d.store.value = *saved;
    } else {
        configure(d.store.value, plant, fresh, language);
    }
    d.simulated       = d.store.value.demo;
    d.gateway.lively  = plant < 0 || d.simulated;
    d.sensorBus.part  = sensor ? MockSensorBus::Part::Sht3x : MockSensorBus::Part::None;
    d.sensorBus.pin   = kShownBoard.sensorDataPin;
    d.sensorBus.scl   = kShownBoard.sensorSclPin;
    d.sensorBus.frame = {0x61, 0x22, 0xC4, 0x78, 0x51, 0xC2}; // 21,4 °C, 47 %
    d.curve.show(static_cast<int>(core::CurveAdvice::Status::Suggest));
    d.heating.addJob(d.remote);
    if (kWholePlant) {
        const uint32_t seconds = d.heating.localTime() % 86400;
        simulator::recordHistory(d.history, kHistorySteps, static_cast<float>(seconds) / 3600);
    }

    d.updater.add(false, "9.9.9");
    d.updater.add(true, "9.9.9-dev.1");

    lv_display_t * display = lv_display_create(hal::BOARD.width, hal::BOARD.height);
    lv_display_set_buffers(display, frame.data(), nullptr, static_cast<uint32_t>(frame.size() * 2), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, copyArea);
    lv_indev_t * touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, [](lv_indev_t *, lv_indev_data_t * data) {
        data->point = finger;
        data->state = touching || tapped ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        tapped      = false;
    });
    ui::begin({d.heating, d.store, d.network, &d.remote, &d.curve, &d.sensor, [](uint8_t percent) { pageBrightness(percent); }, kWholePlant ? &d.history : nullptr,
               [](bool flipped) { pageFlip(flipped); }, &d.updater, simulator::simulatedDevice});
    pageFlip(d.store.value.flipped);
}

/// Ein Durchlauf von loop(). @return 1, wenn sich das Bild geändert hat
EMSCRIPTEN_KEEPALIVE int demo_step() {
    Demo & d = *demo;
    if (skipSteps > 0) {
        skipSteps--;
        skippedMs += kSkipMs;
    }
    const uint32_t now = millis();
    if (now - d.gatewayAt >= kGatewayMs) {
        d.gatewayAt            = now;
        d.gateway.plant.apiKey = d.store.value.gatewayKey; // in der Einrichtung passt jeder Schlüssel
        d.sensor.poll(now);
        const app::WifiPhase wifi = !d.store.value.wifiSsid[0] ? app::WifiPhase::NotConfigured : d.network.lost ? app::WifiPhase::Failed : app::WifiPhase::Connected;
        d.heating.tick(now, d.simulated ? app::WifiPhase::Connected : wifi);
    }
    if (d.updater.step()) {
        d.platform.restart();
    }
    d.api.update();
    if (d.simulated != (d.store.value.demo != 0) && !d.platform.restartAt) {
        d.platform.restart(); // wie auf dem Gerät, wenn die Simulation ein- oder ausgeschaltet wird
    }
    if (kWholePlant) {
        d.history.tick(now, d.heating);
    }
    ui::update();
    lv_timer_handler();
    if (d.platform.restartAt && static_cast<int32_t>(now - d.platform.restartAt) >= 0) {
        d.platform.restartAt = 0;
        pageRestart();
    }
    const bool result = changed;
    changed           = false;
    return result;
}

EMSCRIPTEN_KEEPALIVE int demo_width() {
    return hal::BOARD.width;
}
EMSCRIPTEN_KEEPALIVE int demo_height() {
    return hal::BOARD.height;
}
EMSCRIPTEN_KEEPALIVE const uint32_t * demo_pixels() {
    return pixels.data();
}

EMSCRIPTEN_KEEPALIVE void demo_touch(int x, int y, int down) {
    finger = {x, y};
    tapped = tapped || (down && !touching);
    touching = down;
}

EMSCRIPTEN_KEEPALIVE void demo_offline(int offline) {
    skipSteps             = demo->gateway.offline != (offline != 0) ? kSkipSteps : skipSteps;
    demo->gateway.offline = offline;
}
/// 0 = guter Empfang, 1 = schwach, 2 = getrennt
EMSCRIPTEN_KEEPALIVE void demo_wifi(int state) {
    skipSteps          = demo->network.lost != (state == 2) ? kSkipSteps : skipSteps;
    demo->network.lost = state == 2;
    demo->network.rssi = state == 1 ? -84 : -58;
}

EMSCRIPTEN_KEEPALIVE const app::Settings * demo_settings() {
    return &demo->store.value;
}
EMSCRIPTEN_KEEPALIVE int demo_settings_size() {
    return sizeof(app::Settings);
}
EMSCRIPTEN_KEEPALIVE int demo_minimal() {
    return ui::minimal();
}
/// Version der Firmware und Git-Stand, z. B. "0.2.0-dev.1, b771568"
EMSCRIPTEN_KEEPALIVE const char * demo_version() {
    return DEMO_COMMIT[0] ? APP_VERSION ", " DEMO_COMMIT : APP_VERSION;
}
EMSCRIPTEN_KEEPALIVE const char * demo_setup_code() {
    return demo->store.value.setupCode;
}

/// Eine Anfrage der Weboberfläche. @return HTTP-Status, Inhalt und Cookie, je durch einen Zeilenumbruch getrennt
EMSCRIPTEN_KEEPALIVE const char * demo_request(int post, const char * path, const char * cookie, const char * body) {
    static std::string answer;
    web::Response      response;
    demo->api.handle({post != 0, path, "demo", "http://demo", cookie, body}, response);
    answer = std::to_string(response.status) + "\n" + response.cookie + "\n" + response.body;
    return answer.c_str();
}

/// Prüft eine hochgeladene Firmware wie das Display. @return Fehlerkennung, "" wenn alles stimmt
EMSCRIPTEN_KEEPALIVE const char * demo_upload(const char * cookie, const char * md5, const uint8_t * data, int size) {
    if (demo->api.authorizeUpload({true, "/api/firmware", "demo", "http://demo", cookie, ""}) != 200) {
        return "login";
    }
    app::FirmwareReceiver receiver(demo->updater.target, app::firmwareMarker());
    app::FirmwareError    error = receiver.begin(static_cast<size_t>(size), md5);
    if (error == app::FirmwareError::None) {
        error = receiver.write(data, static_cast<size_t>(size));
    }
    if (error == app::FirmwareError::None) {
        error = receiver.finish();
    }
    if (error == app::FirmwareError::None) {
        demo->platform.restart();
    }
    return web::firmwareErrorName(error);
}

} // extern "C"
