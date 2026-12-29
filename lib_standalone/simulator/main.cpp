/**
 * Bedienoberfläche am PC mit simulierter Heizungsanlage. Öffnet keine Netzwerkverbindung.
 *
 *   program [--plant 0..8] [--new] [--locked] [--frames N]     Fenster mit Mausbedienung
 *   program --script datei --out ordner [...]                  ohne Fenster, spielt ein Skript ab
 *
 * --new startet ohne Einrichtung, --locked mit dem Schreibschutz der Testfirmware.
 * Befehle im Skript: "tap Text", "hold Text ms", "keys Text", "wait ms", "shot name", "expect Text", "absent Text",
 * "written Text", "fault Text", "offline", "online", "curve Nummer", "sensor ab|an", "pin Ziffern", "webpassword Text", "level Nummer", "screenoff Minuten",
 * "name Nummer Text", "hide Heizkreise Teile" (Bits wie in app::Settings), "slow ms" (Abstand zwischen zwei Abfragen).
 * Endet mit Fehler, wenn ein Text fehlt. Bilder entstehen als PPM.
 */
#include <lvgl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>

#if LV_USE_SDL
#include <SDL2/SDL.h>
#endif

#include "MockSensorBus.h"
#include "app/room_sensor_service.h"
#include "app/heating_service_impl.h"
#include "app/remote_job.h"
#include "hal/board.h"
#include "plants.h"
#include "ui/ui.h"

namespace {

struct MemoryStore : app::SettingsStore {
    app::Settings value;

    app::Settings load() override {
        return value;
    }
    bool save(const app::Settings & settings) override {
        value = settings;
        return true;
    }
};

struct SimulatedNetwork : app::NetworkService {
    app::SettingsStore & store;
    uint32_t             scanEnds = 0;

    explicit SimulatedNetwork(app::SettingsStore & settings)
        : store(settings) {
    }
    app::NetworkState state() override {
        app::NetworkState s;
        s.connected   = store.load().wifiSsid[0] != '\0';
        s.accessPoint = !s.connected;
        snprintf(s.apSsid, sizeof(s.apSsid), "EMS-RCxx-4F2A");
        snprintf(s.ip, sizeof(s.ip), "%s", s.connected ? "192.168.1.60" : "192.168.4.1");
        s.rssi = -58;
        return s;
    }
    bool startScan() override {
        scanEnds = lv_tick_get() + 1500;
        return true;
    }
    bool scanning() override {
        return lv_tick_get() < scanEnds;
    }
    size_t networks(app::FoundNetwork * out, size_t max) override {
        const app::FoundNetwork all[] = {{"Zuhause", -48, true}, {"Zuhause-Garten", -71, true}, {"Nachbar", -80, true}, {"Gäste", -82, false}};
        size_t                  n     = 0;
        for (; n < max && n < 4; n++) {
            out[n] = all[n];
        }
        return n;
    }
};

struct SimulatedCurve : app::CurveService {
    core::CurveAdvice value;

    core::CurveAdvice advice() override {
        return value;
    }
    void show(int status) {
        value        = core::CurveAdvice{};
        value.status = static_cast<core::CurveAdvice::Status>(status);
        value.nights = status == 0 ? 3 : 8;
        if (value.status == core::CurveAdvice::Status::Suggest || value.status == core::CurveAdvice::Status::SwitchCurve) {
            value.value    = core::CurveAdvice::Value::Design;
            value.current  = 55;
            value.proposed = 52;
        }
        if (value.status == core::CurveAdvice::Status::SwitchCurve || value.status == core::CurveAdvice::Status::NeedsCold || status == 0) {
            value.reason = core::CurveAdvice::Reason::RoomControlled;
        }
    }
};

struct MemorySession : app::RemoteSessionStorage {
    core::RemoteSession value;

    bool save(const core::RemoteSession & session) override {
        value = session;
        return true;
    }
    void clear() override {
        value = {};
    }
    core::RemoteSession load() override {
        return value;
    }
};

bool     scripted = false;
uint32_t clockMs  = 0; // eigene Uhr, damit Skripte schneller als in Echtzeit laufen

} // namespace

/// Skripte laufen immer am Dienstag, 29.12.2026, ab 17:10 Uhr. Ersetzt die Uhr der C-Bibliothek nur in diesem Programm.
extern "C" time_t time(time_t * out) noexcept {
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    const time_t value = scripted ? 1798560600 + clockMs / 1000 : now.tv_sec;
    if (out) {
        *out = value;
    }
    return value;
}

namespace {

struct Simulation {
    simulator::Plant        plant;
    MemoryStore             store;
    SimulatedNetwork        network{store};
    SimulatedCurve          curve;
    MockSensorBus           sensorBus;
    app::RoomSensorService  sensor{sensorBus, store, 27, 22};
    MemorySession           session;
    app::RemoteJob          remote{sensor.manager(), store, session};
    app::HeatingServiceImpl heating;
    uint32_t                networkAt = 0;
    uint32_t                networkMs = 100;

    Simulation(int number, bool configured, bool locked)
        : heating(plant, store, locked ? core::WritePolicy::TestEntitiesOnly : core::WritePolicy::Production, hal::BOARD.maxHeatingCircuits() == 1) {
        loadPlant(plant, number);
        plant.apiKey = "simulation";
        snprintf(store.value.setupCode, sizeof(store.value.setupCode), "k7mwq4xr");
        store.value.screenOffMinutes = 0;
        if (configured) {
            snprintf(store.value.wifiSsid, sizeof(store.value.wifiSsid), "Zuhause");
            snprintf(store.value.gatewayHost, sizeof(store.value.gatewayHost), "ems-esp.local");
            snprintf(store.value.gatewayKey, sizeof(store.value.gatewayKey), "simulation");
            store.value.circuit    = number == 0 ? 2 : 1;
            store.value.viewChosen = 1;
        }
        sensorBus.part  = MockSensorBus::Part::Sht3x;
        sensorBus.frame = {0x61, 0x22, 0xC4, 0x78, 0x51, 0xC2}; // 21,4 °C, 47 %
        curve.show(0);
        heating.addJob(remote);
    }

    void step() {
        if (clockMs >= networkAt) {
            networkAt = clockMs + networkMs;
            sensor.poll(clockMs);
            heating.tick(clockMs, store.value.wifiSsid[0] ? app::WifiPhase::Connected : app::WifiPhase::NotConfigured);
        }
        ui::update();
        lv_timer_handler();
    }
};

// --- Skriptbetrieb ---

std::vector<uint16_t> screen(static_cast<size_t>(hal::BOARD.width) * hal::BOARD.height);
lv_point_t            finger{};
bool                  touching = false;

lv_obj_t * findText(lv_obj_t * parent, const std::string & text, bool exact) {
    for (int32_t i = static_cast<int32_t>(lv_obj_get_child_count(parent)) - 1; i >= 0; i--) {
        lv_obj_t * child = lv_obj_get_child(parent, i);
        if (lv_obj_check_type(child, &lv_label_class)) {
            const std::string shown = lv_label_get_text(child);
            if (exact ? shown == text : shown.find(text) != std::string::npos) {
                return child;
            }
        }
        if (lv_obj_t * found = findText(child, text, exact)) {
            return found;
        }
    }
    return nullptr;
}

lv_obj_t * findText(const std::string & text) {
    for (lv_obj_t * root : {lv_layer_top(), lv_screen_active()}) {
        for (bool exact : {true, false}) {
            if (lv_obj_t * found = findText(root, text, exact)) {
                return found;
            }
        }
    }
    return nullptr;
}

lv_obj_t * findMatrix(lv_obj_t * parent) {
    for (uint32_t i = 0; i < lv_obj_get_child_count(parent); i++) {
        lv_obj_t * child = lv_obj_get_child(parent, static_cast<int32_t>(i));
        if (lv_obj_has_class(child, &lv_buttonmatrix_class)) {
            return child;
        }
        if (lv_obj_t * found = findMatrix(child)) {
            return found;
        }
    }
    return nullptr;
}

struct Runner {
    Simulation & sim;
    std::string  out;
    int          errors = 0;
    size_t       peak   = 0;

    void wait(uint32_t ms) {
        for (const uint32_t end = clockMs + ms; clockMs < end;) {
            clockMs += 10;
            sim.step();
        }
        lv_mem_monitor_t memory;
        lv_mem_monitor(&memory);
        peak = memory.max_used > peak ? memory.max_used : peak;
    }
    void press(int32_t x, int32_t y, uint32_t ms) {
        finger   = {x, y};
        touching = true;
        wait(ms);
        touching = false;
        wait(400);
    }
    void fail(int line, const std::string & text) {
        printf("Zeile %d: %s\n", line, text.c_str());
        errors++;
    }
    void tap(int line, const std::string & text, uint32_t ms) {
        lv_obj_t * label = findText(text);
        if (!label) {
            fail(line, "nicht gefunden: " + text);
            return;
        }
        lv_area_t area;
        lv_obj_get_coords(label, &area);
        press((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, ms);
    }
    void keys(int line, const std::string & text) {
        for (const char c : text) {
            lv_obj_t *   matrix = findMatrix(lv_screen_active());
            const char * name   = nullptr;
            uint32_t     id     = 0;
            const auto   search = [&] {
                for (id = 0; matrix && (name = lv_buttonmatrix_get_button_text(matrix, id)) && *name; id++) {
                    if ((c == '\n' && !strcmp(name, LV_SYMBOL_OK)) || (name[0] == c && !name[1])) {
                        return true;
                    }
                }
                name = nullptr;
                return false;
            };
            if (!search() && matrix && lv_obj_check_type(matrix, &lv_keyboard_class)) {
                for (const lv_keyboard_mode_t mode : {LV_KEYBOARD_MODE_TEXT_LOWER, LV_KEYBOARD_MODE_TEXT_UPPER, LV_KEYBOARD_MODE_SPECIAL}) {
                    lv_keyboard_set_mode(matrix, mode);
                    if (search()) {
                        break;
                    }
                }
            }
            if (!name) {
                fail(line, std::string("Taste fehlt: ") + c);
                return;
            }
            lv_buttonmatrix_set_selected_button(matrix, id);
            lv_obj_send_event(matrix, LV_EVENT_VALUE_CHANGED, nullptr);
            wait(30);
        }
        wait(400);
    }
    void shot(const std::string & name) {
        lv_obj_invalidate(lv_screen_active());
        wait(50);
        std::ofstream file(out + "/" + name + ".ppm", std::ios::binary);
        file << "P6\n" << hal::BOARD.width << " " << hal::BOARD.height << "\n255\n";
        for (const uint16_t pixel : screen) {
            file.put(static_cast<char>((pixel >> 11) * 255 / 31));
            file.put(static_cast<char>((pixel >> 5 & 63) * 255 / 63));
            file.put(static_cast<char>((pixel & 31) * 255 / 31));
        }
    }
    void run(const char * path) {
        std::ifstream file(path);
        std::string   text;
        for (int line = 1; std::getline(file, text); line++) {
            const size_t      cut     = text.find(' ');
            const std::string command = text.substr(0, cut);
            const std::string rest    = cut == std::string::npos ? "" : text.substr(cut + 1);
            if (command.empty() || command[0] == '#') {
                continue;
            } else if (command == "tap") {
                tap(line, rest, 60);
            } else if (command == "hold") {
                const size_t last = rest.rfind(' ');
                tap(line, rest.substr(0, last), static_cast<uint32_t>(std::stoul(rest.substr(last + 1))));
            } else if (command == "at") {
                int x = 0;
                int y = 0;
                sscanf(rest.c_str(), "%d %d", &x, &y);
                press(x, y, 60);
            } else if (command == "back") {
                press(ui::area().x + 15, 15, 60);
            } else if (command == "keys") {
                keys(line, rest);
            } else if (command == "enter") {
                keys(line, "\n");
            } else if (command == "wait") {
                wait(static_cast<uint32_t>(std::stoul(rest)));
            } else if (command == "shot") {
                shot(rest);
            } else if (command == "expect") {
                if (!findText(rest)) {
                    fail(line, "erwartet, aber nicht zu sehen: " + rest);
                }
            } else if (command == "absent") {
                if (findText(rest)) {
                    fail(line, "sollte nicht zu sehen sein: " + rest);
                }
            } else if (command == "written") {
                std::string all;
                for (const std::string & write : sim.plant.busWrites) {
                    all += (all.empty() ? "" : " | ") + write;
                }
                if (all != rest) {
                    fail(line, "geschrieben: " + all);
                }
                sim.plant.busWrites.clear();
            } else if (command == "fault") {
                sim.plant.set("thermostat", "errorcode", rest.c_str());
            } else if (command == "offline" || command == "online") {
                sim.plant.offline = command == "offline" ? -1 : 0;
            } else if (command == "sensor") {
                sim.sensorBus.part = rest == "ab" ? MockSensorBus::Part::None : MockSensorBus::Part::Sht3x;
            } else if (command == "curve") {
                sim.curve.show(std::stoi(rest));
            } else if (command == "pin") {
                snprintf(sim.store.value.pin, sizeof(sim.store.value.pin), "%s", rest.c_str());
            } else if (command == "webpassword") {
                snprintf(sim.store.value.webPassword, sizeof(sim.store.value.webPassword), "%s", rest.c_str());
            } else if (command == "level") {
                sim.store.value.menuLevel = static_cast<uint8_t>(std::stoi(rest));
            } else if (command == "name") {
                const size_t hc = std::stoul(rest);
                snprintf(sim.store.value.circuitNames[(hc - 1) % 8], sizeof(sim.store.value.circuitNames[0]), "%s", rest.substr(rest.find(' ') + 1).c_str());
            } else if (command == "slow") {
                sim.networkMs = static_cast<uint32_t>(std::stoul(rest));
            } else if (command == "hide") {
                size_t next                    = 0;
                sim.store.value.hiddenCircuits = static_cast<uint8_t>(std::stoi(rest, &next));
                sim.store.value.hiddenParts    = static_cast<uint8_t>(std::stoi(rest.substr(next)));
            } else if (command == "screenoff") {
                sim.store.value.screenOffMinutes = static_cast<uint8_t>(std::stoi(rest));
            } else {
                fail(line, "unbekannter Befehl: " + command);
            }
        }
    }
};

int runScript(Simulation & sim, const ui::Services & services, const char * script, const char * out) {
    lv_tick_set_cb([] { return clockMs; });
    lv_display_t * display = lv_display_create(hal::BOARD.width, hal::BOARD.height);
    lv_display_set_buffers(display, screen.data(), nullptr, static_cast<uint32_t>(screen.size() * 2), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, [](lv_display_t * d, const lv_area_t *, uint8_t *) { lv_display_flush_ready(d); });
    lv_indev_t * touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, [](lv_indev_t *, lv_indev_data_t * data) {
        data->point = finger;
        data->state = touching ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    });
    ui::begin(services);
    Runner runner{sim, out};
    runner.wait(4000);
    runner.run(script);
    printf("%s: %d Fehler, LVGL höchstens %u Byte\n", script, runner.errors, static_cast<unsigned>(runner.peak));
    return runner.errors ? 1 : 0;
}

} // namespace

int main(int argc, char ** argv) {
    int          plant      = 0;
    bool         configured = true;
    bool         locked     = false;
    const char * script     = nullptr;
    const char * out        = ".";
    long         frames     = -1;
    for (int i = 1; i < argc; i++) {
        const bool more = i + 1 < argc;
        if (!strcmp(argv[i], "--plant") && more) {
            plant = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--new")) {
            configured = false;
        } else if (!strcmp(argv[i], "--locked")) {
            locked = true;
        } else if (!strcmp(argv[i], "--script") && more) {
            script = argv[++i];
        } else if (!strcmp(argv[i], "--out") && more) {
            out = argv[++i];
        } else if (!strcmp(argv[i], "--frames") && more) {
            frames = atol(argv[++i]);
        }
    }

    scripted = script != nullptr;
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    lv_init();
    static Simulation  sim(plant, configured, locked);
    const ui::Services services{sim.heating, sim.store, sim.network, &sim.remote, &sim.curve, &sim.sensor, [](uint8_t percent) { printf("Helligkeit %u %%\n", percent); }};
    if (script) {
        return runScript(sim, services, script, out);
    }
#if LV_USE_SDL
    lv_sdl_window_create(hal::BOARD.width, hal::BOARD.height);
    lv_sdl_mouse_create();
    ui::begin(services);
    for (long i = 0; frames < 0 || i < frames; ++i) {
        clockMs = SDL_GetTicks();
        sim.step();
        SDL_Delay(5);
    }
    return 0;
#else
    (void)frames;
    printf("Ohne SDL gebaut, bitte --script angeben\n");
    return 1;
#endif
}
