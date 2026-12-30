/**
 * Bedienoberfläche am PC mit simulierter Heizungsanlage. Öffnet keine Netzwerkverbindung.
 *
 *   program [--plant -1..8] [--lang de] [--new] [--locked] [--frames N]     Fenster mit Mausbedienung
 *   program --script datei --out ordner [...]                  ohne Fenster, spielt ein Skript ab
 *
 * --new startet ohne Einrichtung, --locked mit dem Schreibschutz der Testfirmware.
 * --lang wählt die Sprache. Skripte sind deutsch geschrieben: Texte des Displays übersetzt der Simulator dabei
 * selbst, so laufen dieselben Skripte in jeder Sprache. "shot" meldet Texte, die nicht passen oder Zeichen ohne Schrift haben.
 * Befehle im Skript: "tap Text", "hold Text ms", "keys Text", "wait ms", "shot name", "expect Text", "absent Text",
 * "written Text", "fault Text", "offline", "online", "curve Nummer", "sensor ab|an", "pin Ziffern", "webpassword Text", "level Nummer", "screenoff Minuten",
 * "turned 0|1" und "simulation 0|1" (erwartete Einstellung), "name Nummer Text", "hide Heizkreise Teile" (Bits wie in app::Settings), "slow ms" (Abstand zwischen zwei Abfragen), "refuse Status" (HTTP-Status für alle Änderungen, 0 = annehmen).
 * Endet mit Fehler, wenn ein Text fehlt. Bilder entstehen als PPM.
 */
#include <lvgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <regex>
#include <string>
#include <vector>

#if LV_USE_SDL
#include <SDL2/SDL.h>
#endif

#include "MockSensorBus.h"
#include "app/demo_gateway.h"
#include "app/room_sensor_service.h"
#include "app/heating_service_impl.h"
#include "app/remote_job.h"
#include "hal/board.h"
#include "plants.h"
#include "ui/logic/texts.h"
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

bool     flipped  = false; // zuletzt an das Display gemeldete Drehung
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
    app::DemoGateway        demo;
    MemoryStore             store;
    SimulatedNetwork        network{store};
    SimulatedCurve          curve;
    MockSensorBus           sensorBus;
    app::RoomSensorService  sensor{sensorBus, store, 27, 22};
    MemorySession           session;
    app::RemoteJob          remote{sensor.manager(), store, session};
    app::HeatingServiceImpl heating;
    app::History            history;
    uint32_t                networkAt = 0;
    uint32_t                networkMs = 100;

    /// Anlage -1 ist die aus der Firmware, siehe demo_gateway.h
    Simulation(int number, bool configured, bool locked)
        : demo(store, hal::BOARD.role == hal::DeviceRole::System, [] { return clockMs; })
        , heating(number < 0 ? static_cast<core::SimulatedTransport &>(demo) : plant, store, locked ? core::WritePolicy::TestEntitiesOnly : core::WritePolicy::Production, hal::BOARD.maxHeatingCircuits() == 1) {
        loadPlant(plant, number);
        plant.apiKey = "simulation";
        snprintf(store.value.setupCode, sizeof(store.value.setupCode), "k7mwq4xr");
        store.value.screenOffMinutes = 0;
        if (configured) {
            snprintf(store.value.wifiSsid, sizeof(store.value.wifiSsid), "Zuhause");
            snprintf(store.value.gatewayHost, sizeof(store.value.gatewayHost), "ems-esp.local");
            snprintf(store.value.gatewayKey, sizeof(store.value.gatewayKey), "simulation");
            store.value.circuit    = number == 0 ? 2 : number < 0 ? 0 : 1;
            store.value.viewChosen = 1;
            store.value.demo       = number < 0;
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
        history.tick(clockMs, heating);
        ui::update();
        lv_timer_handler();
    }

    /// Erfundene Tage: kalte Nächte, Nachtabsenkung und eine Stunde ohne Verbindung
    void recordHistory(int steps) {
        for (int i = steps; i-- > 0;) {
            const float hour  = fmodf(41 - i / 6.0f + 24 * 8, 24);
            const float sun   = cosf((hour - 14) / 24 * 6.2832f);
            const bool  night = hour >= 22 || hour < 5.5f;
            float       values[app::History::kSeries];
            std::fill(std::begin(values), std::end(values), NAN);
            if (i < 60 || i > 66) {
                values[app::History::Outdoor]  = 2 + 4 * sun + 2 * sinf(i / 200.0f);
                values[app::History::HotWater] = 48 + 6 * cosf(i / 9.0f);
                values[app::History::Flow]     = night ? 30 : 42 - 3 * sun;
                for (int hc = 0; hc < 4; hc++) {
                    values[app::History::Target + hc] = night ? 17.0f : 21.0f - hc;
                    values[app::History::Room + hc]   = (night ? 19.4f : 20.8f) - hc + 0.3f * sinf(i / 7.0f);
                }
            }
            history.push(values);
        }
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

const char * germanText(size_t index) {
    for (const ui::Language & language : ui::kLanguages) {
        if (!strcmp(language.code, "de")) {
            return language.texts[index];
        }
    }
    return "";
}

/// "Heizkreis 2" passt zu "Heizkreis %u". Die Werte kommen in derselben Reihenfolge in den übersetzten Text.
bool fillIn(const std::string & text, const std::string & german, const std::string & other, bool translateValues, std::string & out) {
    static const std::regex placeholder("%[0-9]*[a-z]");
    static const std::regex special(R"([.+()?*\[\]^$|{}\\])");
    const std::string       pattern = std::regex_replace(std::regex_replace(german, special, "\\$&"), placeholder, "(\\S+)");
    std::smatch             values;
    if (!std::regex_match(text, values, std::regex(pattern))) {
        return false;
    }
    out = other;
    for (size_t i = 1; i < values.size(); i++) {
        std::smatch place;
        std::string value = values[i].str();
        for (size_t t = 0; translateValues && t < static_cast<size_t>(ui::Text::Count); t++) {
            if (value == germanText(t)) {
                value = ui::tr(static_cast<ui::Text>(t));
                break;
            }
        }
        if (std::regex_search(out, place, placeholder)) {
            out = place.prefix().str() + value + place.suffix().str();
        }
    }
    return true;
}

/// Mögliche Texte auf dem Display für einen deutschen Text aus einem Skript. "whole": nur, wenn der ganze Text bekannt ist.
/// Der deutsche Text selbst gehört dazu, denn die Namen und Werte der Beispielanlagen kommen auf Deutsch vom Gateway.
std::vector<std::string> translations(const std::string & text, bool whole) {
    constexpr size_t         count = static_cast<size_t>(ui::Text::Count);
    const auto               other = [](size_t i) { return ui::tr(static_cast<ui::Text>(i)); };
    std::vector<std::string> found;
    for (size_t i = 0; i < count; i++) {
        if (text == germanText(i)) {
            found.push_back(other(i));
        }
    }
    found.push_back(text);
    found.push_back(std::regex_replace(text, std::regex("([0-9]),([0-9])"), std::string("$1") + ui::tr(ui::Text::DecimalPoint) + "$2"));
    std::string filled;
    for (size_t i = 0; i < count; i++) {
        const std::string german = germanText(i);
        const size_t      value  = german.find('%');
        for (const bool translateValues : {true, false}) {
            if (value != std::string::npos && german.size() > 4 && fillIn(text, german, other(i), translateValues, filled)) {
                found.push_back(filled);
            }
        }
    }
    if (whole) {
        return found;
    }
    if (text.size() > 3) { // Teil eines Textes: dafür das längste Stück der Übersetzung ohne Platzhalter
        for (size_t i = 0; i < count; i++) {
            if (std::string(germanText(i)).find(text) == std::string::npos) {
                continue;
            }
            const std::string full = other(i);
            std::string       best;
            for (size_t from = 0; from < full.size();) {
                const size_t      to    = std::min(full.find('%', from), full.size());
                const std::string piece = full.substr(from, to - from);
                best                    = piece.size() > best.size() ? piece : best;
                from                    = to + 2;
            }
            if (best.size() > 2) {
                found.push_back(best);
            }
        }
    }
    const size_t space = text.find(' ');
    if (space != std::string::npos) { // "Komfort bis 22:00" setzt das Display aus zwei Texten zusammen
        for (const std::string & left : translations(text.substr(0, space), true)) {
            for (const std::string & right : translations(text.substr(space + 1), true)) {
                found.push_back(left + " " + right);
            }
        }
    }
    return found;
}

/// Zuerst ein Text, der genau passt. Sonst trifft "Speichern" auch einen Hinweis, der das Wort enthält.
lv_obj_t * findTranslated(const std::string & text, bool whole) {
    const std::vector<std::string> candidates = translations(text, whole);
    for (const bool exact : {true, false}) {
        for (const std::string & candidate : candidates) {
            for (lv_obj_t * root : {lv_layer_top(), lv_screen_active()}) {
                if (lv_obj_t * label = findText(root, candidate, exact)) {
                    return label;
                }
            }
        }
    }
    return nullptr;
}

/// Meldet abgeschnittene Texte, Texte außerhalb ihrer Fläche oder übereinander und Zeichen ohne Schrift.
void checkTexts(lv_obj_t * parent, const std::string & page) {
    const int32_t           count = static_cast<int32_t>(lv_obj_get_child_count(parent));
    std::vector<lv_area_t>  areas;
    std::vector<lv_obj_t *> labels;
    lv_area_t               outer;
    lv_obj_get_coords(parent, &outer);
    for (int32_t i = 0; i < count; i++) {
        lv_obj_t * child = lv_obj_get_child(parent, i);
        if (lv_obj_is_hidden(child)) {
            continue;
        }
        checkTexts(child, page);
        if (!lv_obj_check_type(child, &lv_label_class) || !*lv_label_get_text(child)) {
            continue;
        }
        const char *      text   = lv_label_get_text(child);
        const lv_font_t * font   = lv_obj_get_style_text_font(child, LV_PART_MAIN);
        const auto        report = [&](const char * what) { printf("  %s: %s: %s\n", page.c_str(), what, text); };
        lv_point_t        size;
        lv_area_t         area;
        lv_obj_get_coords(child, &area);
        const int32_t width = lv_area_get_width(&area);
        const bool    dots  = lv_label_get_long_mode(child) == LV_LABEL_LONG_MODE_DOTS;
        lv_text_get_size(&size, text, font, 0, 0, dots ? width : LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (dots && (size.y > lv_area_get_height(&area) + 1 || size.x > width)) {
            report("gekürzt");
        }
        if (area.x1 < outer.x1 || area.x2 > outer.x2 || area.y1 < outer.y1 - 1 || area.y2 > outer.y2 + 1) {
            report("ragt heraus");
        }
        for (size_t other = 0; other < areas.size(); other++) {
            const lv_area_t & o = areas[other];
            const auto        symbol = [](const char * t) { return static_cast<unsigned char>(*t) == 0xEF; };
            if (symbol(text) || symbol(lv_label_get_text(labels[other]))) {
                continue; // Symbole haben oben und unten viel leeren Rand
            }
            if (area.x1 <= o.x2 && o.x1 <= area.x2 && area.y1 + 2 <= o.y2 && o.y1 + 2 <= area.y2) {
                report((std::string("liegt über \"") + lv_label_get_text(labels[other]) + '"').c_str());
            }
        }
        areas.push_back(area);
        labels.push_back(child);
        for (const char * at = text; *at;) {
            const auto first  = static_cast<unsigned char>(*at++);
            uint32_t   letter = first < 0x80 ? first : first < 0xE0 ? first & 0x1F : first < 0xF0 ? first & 0x0F : first & 0x07;
            while ((*at & 0xC0) == 0x80) {
                letter = letter << 6 | (*at++ & 0x3F);
            }
            lv_font_glyph_dsc_t glyph;
            if (letter > ' ' && (!lv_font_get_glyph_dsc(font, &glyph, letter, 0) || glyph.is_placeholder)) {
                report("Zeichen fehlt");
                break;
            }
        }
    }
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
        lv_obj_t * label = findTranslated(text, false);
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
        checkTexts(lv_screen_active(), name);
        checkTexts(lv_layer_top(), name);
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
                if (!findTranslated(rest, false)) {
                    fail(line, "erwartet, aber nicht zu sehen: " + rest);
                }
            } else if (command == "absent") {
                if (findTranslated(rest, true)) {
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
            } else if (command == "refuse") {
                sim.plant.forcedStatus = atoi(rest.c_str());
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
            } else if (command == "history") {
                sim.recordHistory(std::stoi(rest));
            } else if (command == "turned") {
                if (sim.store.value.flipped != atoi(rest.c_str()) || flipped != (sim.store.value.flipped != 0)) {
                    fail(line, "Bild ist nicht wie erwartet gedreht");
                }
            } else if (command == "simulation") {
                if (sim.store.value.demo != atoi(rest.c_str())) {
                    fail(line, "Simulation ist nicht wie erwartet geschaltet");
                }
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
    const char * lang       = "";
    long         frames     = -1;
    for (int i = 1; i < argc; i++) {
        const bool more = i + 1 < argc;
        if (!strcmp(argv[i], "--plant") && more) {
            plant = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--lang") && more) {
            lang = argv[++i];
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
    const ui::Services services{sim.heating, sim.store, sim.network, &sim.remote, &sim.curve, &sim.sensor, [](uint8_t percent) { printf("Helligkeit %u %%\n", percent); }, hal::BOARD.role == hal::DeviceRole::System ? &sim.history : nullptr,
                                [](bool turned) { flipped = turned; }};
    snprintf(sim.store.value.language, sizeof(sim.store.value.language), "%s", lang);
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
