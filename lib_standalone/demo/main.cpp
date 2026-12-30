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

#include "MockRelease.h"
#include "MockSensorBus.h"
#include "app/demo_gateway.h"
#include "app/heating_service_impl.h"
#include "app/remote_job.h"
#include "app/room_sensor_service.h"
#include "hal/board.h"
#include "simulator/plants.h"
#include "simulator/services.h"
#include "ui/app.h"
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

uint32_t millis() {
    return static_cast<uint32_t>(emscripten_get_now());
}

/// Das Gateway hinter dem Display: die lebendige Anlage der Firmware, wenn in den Einstellungen die Simulation an ist,
/// sonst eine der Anlagen mit festen Werten. Auf Wunsch der Seite ist es nicht erreichbar.
class Gateway : public core::SimulatedTransport {
  public:
    simulator::Plant plant;
    app::DemoGateway living;
    bool             simulation = false;
    bool             offline    = false;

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
    core::SimulatedTransport & source() {
        return simulation ? static_cast<core::SimulatedTransport &>(living) : plant;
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

/// Prüft nachgestellte Releases. Der Auftrag läuft erst im nächsten Durchlauf, einen eigenen Task gibt es hier nicht.
class DemoUpdater : public app::Updater {
  public:
    using app::Updater::Updater;
    bool pending = false;

  protected:
    bool launch() override {
        pending = true;
        return true;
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
    simulator::MemorySession session;
    app::RemoteJob           remote{sensor.manager(), store, session};
    app::HeatingServiceImpl  heating{gateway, store, core::WritePolicy::Production, !kWholePlant};
    app::History             history;
    MockDownloader           downloader;
    MockFirmwareTarget       target;
    DemoUpdater              updater{downloader, target, UPDATE_REPOSITORY};
    BrowserPlatform          platform;
    web::WebApi              api{store, heating, network, curve, updater, roomReading, platform, kShownBoard};
    uint32_t                 gatewayAt = 0;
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
    return {state.temperature, state.humidity, kHealth[static_cast<uint8_t>(state.health)], core::sensorModelName(state.model)};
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
    s.circuit    = 1;
    s.viewChosen = 1;
    s.demo       = plant < 0;
}

} // namespace

extern "C" {

/// Einmal aufrufen. Anlage -1 ist die Simulation der Firmware, alle anderen stehen in plants.h. Mit "saved" (demo_settings einer früheren Instanz) startet das Display neu, statt von vorn zu beginnen.
EMSCRIPTEN_KEEPALIVE void demo_start(int plant, int fresh, const char * language, const app::Settings * saved) {
    lv_init();
    lv_tick_set_cb(millis);
    demo = new Demo;
    Demo & d = *demo;
    simulator::loadPlant(d.gateway.plant, plant);
    if (saved) {
        d.store.value = *saved;
    } else {
        configure(d.store.value, plant, fresh, language);
    }
    d.gateway.simulation = d.store.value.demo;
    d.sensorBus.part  = MockSensorBus::Part::Sht3x;
    d.sensorBus.frame = {0x61, 0x22, 0xC4, 0x78, 0x51, 0xC2}; // 21,4 °C, 47 %
    d.curve.show(static_cast<int>(core::CurveAdvice::Status::Suggest));
    if (!d.gateway.simulation) {
        d.heating.addJob(d.remote);
    }
    if (kWholePlant) {
        const uint32_t seconds = d.heating.localTime() % 86400;
        simulator::recordHistory(d.history, kHistorySteps, static_cast<float>(seconds) / 3600);
    }

    const std::string base  = std::string("https://github.com/") + UPDATE_REPOSITORY + "/releases/";
    const std::string image = '\xE9' + std::string(200 * 1000, 'x') + app::firmwareMarker();
    d.downloader.addRelease(base, "v9.9.9", "9.9.9", app::firmwareBoard(), image);
    d.downloader.addRelease(base, "dev", "9.9.9-dev.1", app::firmwareBoard(), image);
    d.target.room = 2 * 1024 * 1024;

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
    // Ein simuliertes Raumgerät passt wie auf dem Gerät nicht zur Simulation der Firmware.
    ui::begin({d.heating, d.store, d.network, d.gateway.simulation ? nullptr : &d.remote, &d.curve, &d.sensor, [](uint8_t percent) { pageBrightness(percent); }, kWholePlant ? &d.history : nullptr,
               [](bool flipped) { pageFlip(flipped); }});
    pageFlip(d.store.value.flipped);
}

/// Ein Durchlauf von loop(). @return 1, wenn sich das Bild geändert hat
EMSCRIPTEN_KEEPALIVE int demo_step() {
    Demo &         d   = *demo;
    const uint32_t now = millis();
    if (now - d.gatewayAt >= kGatewayMs) {
        d.gatewayAt            = now;
        d.gateway.plant.apiKey = d.store.value.gatewayKey; // in der Einrichtung passt jeder Schlüssel
        d.sensor.poll(now);
        d.heating.tick(now, d.store.value.wifiSsid[0] ? app::WifiPhase::Connected : app::WifiPhase::NotConfigured);
    }
    if (d.updater.pending) {
        d.updater.pending = false;
        if (d.updater.run()) {
            d.platform.restart();
        }
    }
    d.api.update();
    if (d.gateway.simulation != (d.store.value.demo != 0) && !d.platform.restartAt) {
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
    demo->gateway.offline = offline;
}

EMSCRIPTEN_KEEPALIVE const app::Settings * demo_settings() {
    return &demo->store.value;
}
EMSCRIPTEN_KEEPALIVE int demo_settings_size() {
    return sizeof(app::Settings);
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
    app::FirmwareReceiver receiver(demo->target, app::firmwareMarker());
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
