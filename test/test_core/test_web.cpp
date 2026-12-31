#include <unity.h>

#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "app/heat_curve_job.h"
#include "app/demo_gateway.h"
#include "app/firmware_receiver.h"
#include "app/updater.h"
#include "ui/logic/view_rules.h"
#include "web/program_api.h"
#include "web/web_api.h"

#include "MockEmsEspRestServer.h"
#include "MockRelease.h"

namespace {

struct FakeStore : app::SettingsStore {
    app::Settings value;
    bool          works = true;

    app::Settings load() override {
        return value;
    }
    bool save(const app::Settings & next) override {
        if (works) {
            value = next;
        }
        return works;
    }
};

struct FakeHeating : app::HeatingService {
    app::Link        linkState = app::Link::Online;
    app::PlantValues values{};
    core::SystemInfo info{};
    bool             known   = true;
    int              changes = 0;
    uint32_t         time    = 0;
    app::ProgramJob  job;

    FakeHeating() {
        info.heatingCircuits = 0b101; // hc1 und hc3
    }
    app::ProgramService * programs() override {
        return &job;
    }
    app::Link link() override {
        return linkState;
    }
    app::HomeValues home() override {
        app::HomeValues v;
        v.room = 21.25f;
        return v;
    }
    app::HomeValues circuit(uint8_t hc) override {
        app::HomeValues v;
        v.room = 20.0f + hc;
        return v;
    }
    app::PlantValues plant() override {
        return values;
    }
    bool system(core::SystemInfo & out) override {
        out = info;
        return known;
    }
    void openList(app::List) override {
    }
    app::ListState listState() override {
        return app::ListState::Empty;
    }
    uint32_t listRevision() override {
        return 0;
    }
    size_t listSize() override {
        return 0;
    }
    bool item(size_t, app::Item &) override {
        return false;
    }
    bool option(size_t, uint8_t, char *, size_t) override {
        return false;
    }
    bool write(const char *, const char *, const char *) override {
        return false;
    }
    bool write(const char *, const char *, float) override {
        return false;
    }
    app::WriteState writeState() override {
        return app::WriteState::Idle;
    }
    core::ApiStatus writeResult() override {
        return core::ApiStatus::Ok;
    }
    uint32_t localTime() override {
        return time;
    }
    core::CircuitAssignment assignment(uint8_t) override {
        return core::CircuitAssignment::Unknown;
    }
    void settingsChanged() override {
        changes++;
    }
};

struct FakeNetwork : app::NetworkService {
    app::NetworkState state() override {
        return {};
    }
    bool startScan() override {
        return true;
    }
    bool scanning() override {
        return false;
    }
    size_t networks(app::FoundNetwork * out, size_t) override {
        strcpy(out[0].ssid, "Netz\"<b>");
        out[0].rssi    = -50;
        out[0].secured = true;
        return 1;
    }
};

struct FakeCurve : app::CurveService {
    core::CurveAdvice advice() override {
        return {};
    }
};

struct FakePlatform : web::Platform {
    uint32_t time     = 1000;
    uint8_t  next     = 0;
    int      restarts = 0;
    std::function<void()> onHash; ///< passiert, während gerechnet wird

    void random(uint8_t * out, size_t size) override {
        while (size--) {
            *out++ = next++;
        }
    }
    bool hash(const char * password, const char * salt, uint8_t (&out)[kHashSize]) override {
        if (onHash) {
            onHash();
        }
        for (size_t i = 0; i < kHashSize; i++) {
            out[i] = static_cast<uint8_t>(std::hash<std::string>{}(std::to_string(i) + salt + password));
        }
        return true;
    }
    uint32_t now() override {
        return time;
    }
    uint32_t freeHeap() override {
        return 1;
    }
    void restart() override {
        restarts++;
    }
};

const std::string kReleases = "https://github.com/a/b/releases/";

/// Arbeitet Aufträge erst ab, wenn der Test work() aufruft
struct FakeUpdater : app::Updater {
    using app::Updater::Updater;
    bool launches = true;
    bool tight    = false; ///< zu wenig Speicher im normalen Betrieb
    int  pending  = 0;

    bool launch() override {
        if (tight) {
            if (mayRestart()) {
                postpone();
            }
            return mayRestart();
        }
        pending += launches;
        return launches;
    }
    bool work() {
        pending--;
        return run();
    }
};

struct FakeRemote : app::RemoteService {
    using State  = core::RemoteThermostatController::State;
    State now    = State::Off;
    bool  isBusy = false;
    app::SensorUse used = app::SensorUse::Display;

    app::SensorUse use() override {
        return used;
    }
    core::RemoteResult lost() override {
        return core::RemoteResult::Ok;
    }
    void acknowledge() override {
    }
    void requestOptions() override {
    }
    bool options(core::RemoteOptions &) override {
        return false;
    }
    bool start(const char *, bool) override {
        return false;
    }
    void stop() override {
    }
    State state() override {
        return now;
    }
    void profile(char * out, size_t size) override {
        snprintf(out, size, "%s", now == State::Off ? "" : "RC100H");
    }
    core::RemoteResult result() override {
        return core::RemoteResult::Ok;
    }
    bool busy() override {
        return isBusy;
    }
};
FakeRemote * currentRemote = nullptr;

web::RoomReading noRoom() {
    web::RoomReading room;
    web::addSensorUse(room, currentRemote);
    return room;
}

/// Ein Display mit gespeicherten Geheimnissen und ein Browser, der sich das Cookie merkt
struct Fixture {
    explicit Fixture(const hal::BoardCapabilities & board) : api{store, heating, network, curve, updater, noRoom, platform, board} {
        fill();
    }
    Fixture() : Fixture(hal::ESP32_2432S028) {
    }

    FakeStore     store;
    FakeHeating   heating;
    FakeNetwork   network;
    FakeCurve     curve;
    FakePlatform  platform;
    MockDownloader     downloader;
    MockFirmwareTarget target;
    FakeUpdater        updater{downloader, target, "a/b"};
    web::WebApi   api;
    web::Response last;
    std::string   cookie;
    std::string   origin = "http://display";

    void fill() {
        strcpy(store.value.setupCode, "CODE2345");
        strcpy(store.value.wifiSsid, "Netz");
        strcpy(store.value.wifiPassword, "GEHEIM-wlan");
        strcpy(store.value.gatewayHost, "gateway");
        strcpy(store.value.gatewayKey, "GEHEIM-key");
        strcpy(store.value.pin, "9731");
    }
    int send(bool post, const char * path, const char * body = "") {
        last = web::Response();
        api.handle({post, path, "display", origin.c_str(), cookie.c_str(), body}, last);
        if (!last.cookie.empty()) {
            cookie = last.cookie.substr(0, last.cookie.find(';'));
        }
        return last.status;
    }
    int get(const char * path) {
        return send(false, path);
    }
    int post(const char * path, const char * body = "{}") {
        return send(true, path, body);
    }
    void login() {
        TEST_ASSERT_EQUAL(200, post("/api/login", R"({"password":"CODE2345"})"));
    }
    void assertError(const char * code) {
        TEST_ASSERT_EQUAL_STRING((std::string("{\"error\":\"") + code + "\"}").c_str(), last.body.c_str());
    }
};

void test_everything_needs_login() {
    Fixture f;
    for (const char * path : {"/api/status", "/api/settings", "/api/networks", "/api/update", "/api/unbekannt"}) {
        TEST_ASSERT_EQUAL(401, f.get(path));
    }
    for (const char * path : {"/api/settings", "/api/networks", "/api/password", "/api/restart", "/api/logout", "/api/update/check", "/api/update/install"}) {
        TEST_ASSERT_EQUAL(401, f.post(path));
    }
    TEST_ASSERT_EQUAL(0, f.platform.restarts);
    TEST_ASSERT_EQUAL(200, f.get("/api/session"));
    TEST_ASSERT_EQUAL_STRING(R"({"loggedIn":false,"ownPassword":false})", f.last.body.c_str());

    f.login();
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.cookie.find("HttpOnly; SameSite=Strict"));
    TEST_ASSERT_EQUAL(200, f.get("/api/status"));
    TEST_ASSERT_EQUAL(404, f.get("/api/unbekannt"));
    TEST_ASSERT_EQUAL(200, f.post("/api/restart"));
    TEST_ASSERT_EQUAL(1, f.platform.restarts);
    TEST_ASSERT_EQUAL(200, f.post("/api/logout"));
    TEST_ASSERT_EQUAL(401, f.get("/api/status"));
}

void test_missing_code_never_opens() {
    Fixture f;
    f.store.value.setupCode[0] = '\0';
    TEST_ASSERT_EQUAL(401, f.post("/api/login", R"({"password":""})"));
    TEST_ASSERT_EQUAL(401, f.post("/api/login"));
}

void test_foreign_origin_is_refused() {
    Fixture f;
    f.login();
    for (const char * origin : {"", "null", "http://evil", "http://display.evil", "https://display", "http://"}) {
        f.origin = origin;
        TEST_ASSERT_EQUAL(403, f.post("/api/settings", R"({"circuit":1})"));
        TEST_ASSERT_EQUAL(403, f.api.authorizeUpload({true, "/api/firmware", "display", origin, f.cookie.c_str(), ""}));
    }
    TEST_ASSERT_EQUAL(0, f.store.value.circuit);
    TEST_ASSERT_EQUAL(200, f.api.authorizeUpload({true, "/api/firmware", "display", "http://display", f.cookie.c_str(), ""}));
    TEST_ASSERT_EQUAL(401, f.api.authorizeUpload({true, "/api/firmware", "display", "http://display", "", ""}));
}

void test_secrets_never_leave() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(200, f.post("/api/password", R"({"current":"CODE2345","password":"GEHEIM-web"})"));
    for (const char * path : {"/api/session", "/api/status", "/api/settings", "/api/networks"}) {
        TEST_ASSERT_EQUAL(200, f.get(path));
        for (const char * secret : {"GEHEIM", "CODE2345", "9731", static_cast<const char *>(f.store.value.webPassword)}) {
            TEST_ASSERT_EQUAL(std::string::npos, f.last.body.find(secret));
        }
    }
    f.get("/api/settings");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("wifiPasswordSet":true)"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("gatewayKeySet":true)"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("wifiSsid":"Netz")"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("gatewayHost":"gateway")"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("timezone":"CET-1CEST,M3.5.0,M10.5.0/3")"));
    TEST_ASSERT_NULL(strstr(f.store.value.webPassword, "GEHEIM"));
}

void test_login_lock() {
    Fixture f;
    for (int i = 0; i < web::WebApi::kLoginAttempts; i++) {
        TEST_ASSERT_EQUAL(401, f.post("/api/login", R"({"password":"falsch"})"));
    }
    TEST_ASSERT_EQUAL(429, f.post("/api/login", R"({"password":"CODE2345"})"));
    f.platform.time += web::WebApi::kLoginLockMs;
    f.login();
}

void test_session_expires() {
    Fixture f;
    f.login();
    f.platform.time += web::WebApi::kSessionMs - 1;
    TEST_ASSERT_EQUAL(200, f.get("/api/status"));
    f.platform.time += web::WebApi::kSessionMs;
    TEST_ASSERT_EQUAL(401, f.get("/api/status"));
}

void test_stay_signed_in() {
    const char * login = R"({"password":"CODE2345","stay":true})";
    Fixture      f;
    TEST_ASSERT_EQUAL(200, f.post("/api/login", login));
    TEST_ASSERT_TRUE(f.last.cookie.find("Max-Age=31536000") != std::string::npos);
    const std::string first = f.cookie;

    Fixture restarted; // neues Display-Programm, gleicher Speicher
    restarted.store.value = f.store.value;
    restarted.cookie      = first;
    TEST_ASSERT_EQUAL(200, restarted.get("/api/status"));
    restarted.platform.time += web::WebApi::kSessionMs;
    TEST_ASSERT_EQUAL(200, restarted.get("/api/status"));
    TEST_ASSERT_EQUAL(200, restarted.post("/api/logout"));
    restarted.cookie = first;
    TEST_ASSERT_EQUAL(401, restarted.get("/api/status"));
    TEST_ASSERT_EQUAL_STRING("", restarted.store.value.webLogins);

    // Nur die drei neuesten bleiben, auch über einen Neustart
    std::string cookies[4] = {first};
    for (int i = 1; i < 4; i++) {
        TEST_ASSERT_EQUAL(200, f.post("/api/login", login));
        cookies[i] = f.cookie;
    }
    Fixture again;
    again.store.value = f.store.value;
    for (int i = 0; i < 4; i++) {
        again.cookie = cookies[i];
        TEST_ASSERT_EQUAL(i == 0 ? 401 : 200, again.get("/api/status"));
    }

    // Neues Passwort: Nur der eigene Browser bleibt angemeldet
    TEST_ASSERT_EQUAL(200, again.post("/api/password", R"({"current":"CODE2345","password":"neues-passwort"})"));
    TEST_ASSERT_EQUAL(200, again.get("/api/status"));
    again.cookie = cookies[2];
    TEST_ASSERT_EQUAL(401, again.get("/api/status"));

    // Webzugang am Display zurückgesetzt
    memset(again.store.value.webPassword, 0, sizeof(again.store.value.webPassword));
    memset(again.store.value.webLogins, 0, sizeof(again.store.value.webLogins));
    again.cookie = cookies[3];
    TEST_ASSERT_EQUAL(401, again.get("/api/status"));
}

void test_reset_on_display_wins_over_password_change() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(200, f.post("/api/password", R"({"current":"CODE2345","password":"neues-passwort"})"));
    f.platform.onHash = [&] { memset(f.store.value.webPassword, 0, sizeof(f.store.value.webPassword)); };
    TEST_ASSERT_EQUAL(401, f.post("/api/password", R"({"current":"neues-passwort","password":"noch-ein-passwort"})"));
    TEST_ASSERT_EQUAL_STRING("", f.store.value.webPassword);
}

void test_change_password() {
    Fixture f;
    f.login();
    const std::string other = f.cookie;
    f.cookie.clear();
    f.login();

    TEST_ASSERT_EQUAL(400, f.post("/api/password", R"({"current":"CODE2345","password":"kurz"})"));
    TEST_ASSERT_EQUAL(400, f.post("/api/password", R"({"current":"falsch","password":"neues-passwort"})"));
    f.assertError("password");
    TEST_ASSERT_EQUAL(200, f.post("/api/password", R"({"current":"CODE2345","password":"neues-passwort"})"));
    TEST_ASSERT_EQUAL(96, strlen(f.store.value.webPassword));
    TEST_ASSERT_EQUAL(200, f.get("/api/status"));

    f.cookie = other; // alle anderen sind abgemeldet
    TEST_ASSERT_EQUAL(401, f.get("/api/status"));
    TEST_ASSERT_EQUAL(401, f.post("/api/login", R"({"password":"CODE2345"})"));
    TEST_ASSERT_EQUAL(200, f.post("/api/login", R"({"password":"neues-passwort"})"));

    f.store.value.webPassword[0] = '\0'; // am Display zurückgesetzt
    f.login();
    strcpy(f.store.value.webPassword, "abc"); // beschädigt
    TEST_ASSERT_EQUAL(401, f.post("/api/login", R"({"password":"CODE2345"})"));
}

void test_empty_secret_keeps_and_null_deletes() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"wifiSsid":"Netz","wifiPassword":"","gatewayHost":"gateway","gatewayKey":"","pin":""})"));
    TEST_ASSERT_EQUAL_STRING("GEHEIM-wlan", f.store.value.wifiPassword);
    TEST_ASSERT_EQUAL_STRING("GEHEIM-key", f.store.value.gatewayKey);
    TEST_ASSERT_EQUAL_STRING("9731", f.store.value.pin);

    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"pin":null,"wifiPassword":null})"));
    TEST_ASSERT_EQUAL_STRING("", f.store.value.pin);
    TEST_ASSERT_EQUAL_STRING("", f.store.value.wifiPassword);
    TEST_ASSERT_EQUAL_STRING("GEHEIM-key", f.store.value.gatewayKey);
}

void test_new_address_needs_key_again() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(400, f.post("/api/settings", R"({"gatewayHost":"fremd"})"));
    f.assertError("gatewayKeyNeeded");
    TEST_ASSERT_EQUAL(400, f.post("/api/settings", R"({"gatewayHost":"fremd","gatewayKey":null})"));
    TEST_ASSERT_EQUAL_STRING("gateway", f.store.value.gatewayHost);
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"gatewayHost":"neu.local","gatewayKey":"emsesp_neu"})"));
    TEST_ASSERT_EQUAL_STRING("neu.local", f.store.value.gatewayHost);
    TEST_ASSERT_EQUAL_STRING("emsesp_neu", f.store.value.gatewayKey);

    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"wifiSsid":"Anderes"})"));
    TEST_ASSERT_EQUAL_STRING("", f.store.value.wifiPassword); // gehörte zum alten Netz
}

void test_time_server_can_be_set_and_cleared() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"timeServer":"fritz.box"})"));
    TEST_ASSERT_EQUAL_STRING("fritz.box", f.store.value.timeServer);
    f.get("/api/settings");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("timeServer":"fritz.box")"));
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"brightness":50})"));
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"menuLevel":3})")); // Minimal lässt sich nur hier zurückstellen
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"menuLevel":0})"));
    TEST_ASSERT_EQUAL(0, f.store.value.menuLevel);
    TEST_ASSERT_EQUAL_STRING("fritz.box", f.store.value.timeServer);
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"timeServer":""})"));
    TEST_ASSERT_EQUAL_STRING("", f.store.value.timeServer);
}

void test_invalid_settings_change_nothing() {
    Fixture f;
    f.login();
    const std::string longKey = R"({"circuit":1,"gatewayKey":")" + std::string(193, 'x') + "\"}";
    const std::vector<std::string> bodies = {
        R"({"circuit":2})", // gibt es an dieser Anlage nicht
        R"({"circuit":9})",
        R"({"circuit":"1"})",
        R"({"circuit":1,"wifiSsid":"123456789012345678901234567890123"})",
        R"({"circuit":1,"wifiSsid":5})",
        R"({"circuit":1,"wifiPassword":"kurz"})",
        R"({"circuit":1,"gatewayHost":"http://x","gatewayKey":"k"})",
        R"({"circuit":1,"gatewayHost":"a b","gatewayKey":"k"})",
        R"({"circuit":1,"gatewayKey":"a\r\nX: y"})",
        longKey,
        R"({"circuit":1,"timezone":""})",
        R"({"circuit":1,"timeServer":"http://zeit"})",
        R"({"circuit":1,"timeServer":null})",
        R"({"circuit":1,"sensor":7})",
        R"({"circuit":1,"sensorDataPin":21})",
        R"({"circuit":1,"temperatureOffset":5.1})",
        R"({"circuit":1,"temperatureOffset":null})",
        R"({"circuit":1,"humidityOffset":-21})",
        R"({"circuit":1,"menuLevel":4})",
        R"({"circuit":1,"brightness":0})",
        R"({"circuit":1,"standbyBrightness":101})",
        R"({"circuit":1,"pin":"12a4"})",
        R"({"circuit":1,"pin":"12345"})",
        R"({"circuit":1)",
    };
    for (const std::string & body : bodies) {
        TEST_ASSERT_EQUAL_MESSAGE(400, f.post("/api/settings", body.c_str()), body.c_str());
    }
    TEST_ASSERT_EQUAL(0, f.store.value.circuit);
    TEST_ASSERT_EQUAL_STRING("GEHEIM-key", f.store.value.gatewayKey);
    TEST_ASSERT_FALSE(f.api.update());
    TEST_ASSERT_EQUAL(0, f.heating.changes);
}

void test_view_and_names_on_large_display() {
    Fixture f(hal::ESP32_8048S050C);
    strcpy(f.heating.info.devices[0].type, "boiler");
    strcpy(f.heating.info.devices[1].type, "solar");
    f.heating.info.deviceCount = 2;
    f.login();
    TEST_ASSERT_EQUAL(200, f.get("/api/status"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("parts":24)")); // Wärmeerzeuger und Solar
    TEST_ASSERT_EQUAL(200, f.get("/api/settings"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("wholePlant":true,"viewChosen":false,"hiddenCircuits":0,"hiddenParts":0,"circuitNames":["","","","","","","",""])"));

    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"circuitNames":["Küche","","Bad","","","","","1234567890123456"]})"));
    TEST_ASSERT_EQUAL_STRING("Küche", f.store.value.circuitNames[0]);
    TEST_ASSERT_EQUAL_STRING("1234567890123456", f.store.value.circuitNames[7]);
    TEST_ASSERT_EQUAL(0, f.store.value.viewChosen); // Namen allein ersetzen die Auswahl nicht
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"hiddenCircuits":4,"hiddenParts":16})"));
    TEST_ASSERT_EQUAL(4, f.store.value.hiddenCircuits);
    TEST_ASSERT_EQUAL(16, f.store.value.hiddenParts);
    TEST_ASSERT_EQUAL(1, f.store.value.viewChosen);
    TEST_ASSERT_EQUAL_STRING("Bad", f.store.value.circuitNames[2]);

    for (const char * body : {R"({"hiddenCircuits":256})", R"({"hiddenParts":64})", R"({"hiddenParts":null})", R"({"circuitNames":["nur einer"]})",
                              R"({"circuitNames":null})", R"({"circuitNames":["","","","","","","",5]})", R"({"circuitNames":["12345678901234567","","","","","","",""]})",
                              R"({"circuitNames":["a\nb","","","","","","",""]})", R"({"circuitNames":["\ud83d\udd25","","","","","","",""]})"}) {
        TEST_ASSERT_EQUAL_MESSAGE(400, f.post("/api/settings", body), body);
    }
    TEST_ASSERT_EQUAL_STRING("Küche", f.store.value.circuitNames[0]);

    // Kyrillisch nur, wenn die Firmware die Schrift dafür enthält
#if LOCALE_CYRILLIC
    constexpr int cyrillic = 200;
#else
    constexpr int cyrillic = 400;
#endif
    TEST_ASSERT_EQUAL(cyrillic, f.post("/api/settings", R"({"circuitNames":["Кухня","","","","","","",""]})"));
}

void test_overview_shows_the_whole_plant_on_large_displays_only() {
    Fixture f(hal::ESP32_8048S050C);
    strcpy(f.heating.info.devices[0].type, "boiler");
    strcpy(f.heating.info.devices[1].type, "solar");
    f.heating.info.deviceCount    = 2;
    f.heating.values.hasHotWater  = true;
    f.heating.values.pressure     = 1.5f;
    f.heating.values.solarToday   = 3200;
    f.login();
    const auto has = [&f](const char * text) { return f.last.body.find(text) != std::string::npos; };

    f.get("/api/status"); // auch ohne gewählten Raum des Displays
    TEST_ASSERT_TRUE_MESSAGE(has(R"("circuits":[{"id":1,"room":21,"mode":"","vacation":false},{"id":3,"room":23,)"), f.last.body.c_str());
    TEST_ASSERT_TRUE(has(R"("hotWater":{"heating":false})"));
    TEST_ASSERT_TRUE(has(R"("generator":{"pressure":1.5,"heating":false})"));
    TEST_ASSERT_TRUE(has(R"("solar":{"today":3200})"));

    f.store.value.hiddenCircuits = 1;
    f.store.value.hiddenParts    = ui::PartSolar | ui::PartHotWater;
    f.get("/api/status");
    TEST_ASSERT_TRUE(has(R"("circuits":[{"id":3,)"));
    TEST_ASSERT_TRUE(has(R"("generator":)"));
    TEST_ASSERT_FALSE(has(R"("solar":)"));
    TEST_ASSERT_FALSE(has(R"("hotWater":)"));

    f.heating.linkState = app::Link::GatewayUnreachable;
    f.get("/api/status");
    TEST_ASSERT_FALSE(has("overview"));

    Fixture small;
    small.login();
    small.get("/api/status");
    TEST_ASSERT_EQUAL(std::string::npos, small.last.body.find("overview"));
}

void test_status_tells_whether_the_sensor_controls_the_heating() {
    Fixture    f;
    FakeRemote remote;
    f.login();
    const auto expect = [&f](const char * text) {
        TEST_ASSERT_EQUAL(200, f.get("/api/status"));
        TEST_ASSERT_NOT_EQUAL_MESSAGE(std::string::npos, f.last.body.find(text), f.last.body.c_str());
    };
    currentRemote = nullptr; // Build oder Betriebsart ohne Fernthermostat
    expect(R"("use":"display","profile":"")");
    currentRemote = &remote;
    expect(R"("use":"display","profile":"")");
    remote.used = app::SensorUse::Busy;
    expect(R"("use":"busy","profile":"")");
    remote.used = app::SensorUse::Checking;
    remote.now  = FakeRemote::State::Active;
    expect(R"("use":"checking","profile":"RC100H")");
    remote.used = app::SensorUse::Heating;
    expect(R"("use":"heating","profile":"RC100H")");
    remote.used = app::SensorUse::Failed;
    expect(R"("use":"failed")");
    currentRemote = nullptr;
}

void test_small_display_has_no_view() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(200, f.get("/api/settings"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("wholePlant":false)"));
    TEST_ASSERT_EQUAL(std::string::npos, f.last.body.find("circuitNames"));
    TEST_ASSERT_EQUAL(400, f.post("/api/settings", R"({"hiddenParts":1})"));
    TEST_ASSERT_EQUAL(400, f.post("/api/settings", R"({"circuitNames":["","","","","","","",""]})"));
}

void test_valid_settings_are_reported_once() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"circuit":3,"sensor":6,"sensorDataPin":22,"temperatureOffset":-1.5,"brightness":50,"standbyBrightness":10})"));
    TEST_ASSERT_EQUAL(3, f.store.value.circuit);
    TEST_ASSERT_EQUAL(22, f.store.value.sensorDataPin);
    TEST_ASSERT_EQUAL_FLOAT(-1.5f, f.store.value.temperatureOffset);
    TEST_ASSERT_EQUAL(50, f.store.value.brightness);
    TEST_ASSERT_EQUAL(10, f.store.value.standbyBrightness);
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"flipped":true,"simulation":true})"));
    TEST_ASSERT_EQUAL(1, f.store.value.flipped);
    TEST_ASSERT_EQUAL(1, f.store.value.demo);
    TEST_ASSERT_EQUAL(400, f.post("/api/settings", R"({"flipped":2})"));
    TEST_ASSERT_TRUE(f.api.update());
    TEST_ASSERT_FALSE(f.api.update());
    TEST_ASSERT_EQUAL(1, f.heating.changes);

    f.store.works = false;
    TEST_ASSERT_EQUAL(500, f.post("/api/settings", R"({"circuit":1})"));
    TEST_ASSERT_FALSE(f.api.update());
}

void test_status_without_values() {
    Fixture f;
    f.login();
    f.store.value.circuit = 1;
    f.get("/api/status");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("room":21.25)"));
    TEST_ASSERT_EQUAL(std::string::npos, f.last.body.find("outdoor")); // NAN erscheint nicht
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("circuits":[1,3])"));
    f.heating.known     = false;
    f.heating.linkState = app::Link::WifiFailed;
    f.get("/api/status");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("link":"wifiFailed")"));
    TEST_ASSERT_EQUAL(std::string::npos, f.last.body.find("\"home\""));
}

void feedText(app::FirmwareCheck & check, const std::string & text, size_t step) {
    for (size_t i = 0; i < text.size(); i += step) {
        const std::string part = text.substr(i, step);
        check.feed(reinterpret_cast<const uint8_t *>(part.data()), part.size());
    }
}

void test_firmware_must_match_board() {
    const std::string own = app::firmwareMarker();
    for (size_t step : {1u, 7u, 1000u}) {
        app::FirmwareCheck good(own.c_str());
        feedText(good, "\xE9..<<EMS-RCxx:<EMS" + own + "...", step);
        TEST_ASSERT_TRUE(good.accepted());

        app::FirmwareCheck foreign(own.c_str());
        feedText(foreign, "\xE9..<EMS-RCxx:ES3R50T>...", step);
        TEST_ASSERT_TRUE(foreign.looksLikeImage());
        TEST_ASSERT_FALSE(foreign.accepted());

        app::FirmwareCheck noImage(own.c_str());
        feedText(noImage, "PK" + own, step);
        TEST_ASSERT_FALSE(noImage.accepted());
    }
}

// --- Firmware annehmen ---

std::string image(size_t size = 5000) {
    std::string data = "\xE9" + std::string(size, 'x') + app::firmwareMarker() + "ende";
    return data;
}

app::FirmwareError receive(MockFirmwareTarget & target, const std::string & data, const std::string & md5, size_t announced) {
    app::FirmwareReceiver receiver(target, app::firmwareMarker());
    app::FirmwareError    error = receiver.begin(announced, md5.c_str());
    for (size_t i = 0; i < data.size() && error == app::FirmwareError::None; i += 999) {
        const std::string part = data.substr(i, 999);
        error                  = receiver.write(reinterpret_cast<const uint8_t *>(part.data()), part.size());
    }
    return error == app::FirmwareError::None ? receiver.finish() : error;
}

void expectReceive(app::FirmwareError expected, const std::string & data, const std::string & md5, size_t announced) {
    MockFirmwareTarget target;
    TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(receive(target, data, md5, announced)));
    TEST_ASSERT_EQUAL(expected == app::FirmwareError::None, target.active);
    TEST_ASSERT_EQUAL(target.begins, target.aborts + target.active); // nichts bleibt offen
}

void test_receiver_accepts_only_complete_and_correct_firmware() {
    using Error           = app::FirmwareError;
    const std::string bin = image();
    const std::string md5 = md5Text(bin);
    TEST_ASSERT_EQUAL_STRING("900150983cd24fb0d6963f7d28e17f72", md5Text("abc").c_str()); // Beispiel aus RFC 1321

    std::string upper = md5;
    for (char & c : upper) {
        c = static_cast<char>(toupper(c));
    }
    expectReceive(Error::None, bin, md5, bin.size());
    expectReceive(Error::None, bin, upper, bin.size());
    expectReceive(Error::None, bin, "", bin.size()); // eigene Firmware ohne MD5
    expectReceive(Error::Md5, bin, md5Text("anders"), bin.size());
    expectReceive(Error::Md5, bin, "123", bin.size());
    expectReceive(Error::Md5, bin, md5 + "0", bin.size());
    expectReceive(Error::Size, bin, md5, bin.size() + 1); // abgebrochen
    expectReceive(Error::Size, bin, md5, bin.size() - 1);
    expectReceive(Error::Size, "", md5, 0);
    expectReceive(Error::Size, bin, md5, 2000 * 1000);
    expectReceive(Error::File, "PK" + bin, "", bin.size() + 2);
    const std::string foreign = "\xE9<EMS-RCxx:ES3R50T>";
    expectReceive(Error::Board, foreign, md5Text(foreign), foreign.size());

    MockFirmwareTarget broken;
    broken.imageOk = false; // Prüfsumme im Abbild falsch
    TEST_ASSERT_EQUAL(static_cast<int>(Error::File), static_cast<int>(receive(broken, bin, md5, bin.size())));
    TEST_ASSERT_FALSE(broken.active);
    MockFirmwareTarget full;
    full.failAfter = 2000;
    TEST_ASSERT_EQUAL(static_cast<int>(Error::Write), static_cast<int>(receive(full, bin, md5, bin.size())));
    TEST_ASSERT_EQUAL(1, full.aborts);
}

// --- Update von GitHub ---

void test_only_github_addresses() {
    for (const char * url : {"https://github.com/a/b", "https://release-assets.githubusercontent.com/x?sig=1", "https://objects.githubusercontent.com/"}) {
        TEST_ASSERT_TRUE_MESSAGE(app::isUpdateUrl(url), url);
    }
    for (const char * url : {"http://github.com/a", "https://github.com.evil.de/", "https://evilgithub.com/", "https://github.com@evil.de/", "https://evil.de/github.com",
                             "https://evil.de#.githubusercontent.com", "https://githubusercontent.com.evil/", "https://github.com:8443/", "https://evil.de\\.githubusercontent.com/", "/a", ""}) {
        TEST_ASSERT_FALSE_MESSAGE(app::isUpdateUrl(url), url);
    }
}

void test_update_by_click() {
    Fixture f;
    f.downloader.addRelease(kReleases, "v0.2.0", "0.2.0", app::firmwareBoard(), image());
    f.login();
    TEST_ASSERT_EQUAL(409, f.post("/api/update/install", R"({"channel":"stable"})")); // noch nicht nachgesehen
    TEST_ASSERT_EQUAL(200, f.post("/api/update/check"));
    TEST_ASSERT_EQUAL(409, f.post("/api/update/check")); // läuft schon
    TEST_ASSERT_FALSE(f.updater.reserve());
    f.get("/api/update");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("phase":"checking")"));
    TEST_ASSERT_FALSE(f.updater.work());

    f.get("/api/update");
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("error":"")")); // fehlende Vorabversion ist kein Fehler
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("stable":{"version":"0.2.0","date":"2026-12-29"})"));
    TEST_ASSERT_EQUAL(std::string::npos, f.last.body.find(R"("dev":)"));

    TEST_ASSERT_EQUAL(409, f.post("/api/update/install", R"({"channel":"dev"})"));
    TEST_ASSERT_EQUAL(400, f.post("/api/update/install", R"({"channel":"x"})"));
    TEST_ASSERT_EQUAL(200, f.post("/api/update/install", R"({"channel":"stable"})"));
    TEST_ASSERT_TRUE(f.updater.work());
    TEST_ASSERT_TRUE(f.target.active);
    TEST_ASSERT_TRUE(f.target.written == image());
    TEST_ASSERT_EQUAL(100, f.updater.state().percent);
    TEST_ASSERT_FALSE(f.updater.reserve()); // bis zum Neustart nichts Neues
    TEST_ASSERT_EQUAL(0, f.downloader.openCount);
    for (const std::string & url : f.downloader.opened) {
        TEST_ASSERT_TRUE(app::isUpdateUrl(url.c_str()));
    }
}

void test_update_with_little_memory_restarts_first() {
    Fixture f;
    f.login();
    f.updater.tight = true;
    // Das Öffnen der Seite sieht von selbst nach. Dabei darf das Display nicht neu starten.
    TEST_ASSERT_EQUAL(200, f.post("/api/update/check", R"({"automatic":true})"));
    TEST_ASSERT_TRUE(f.updater.state().phase == app::UpdatePhase::Idle);
    TEST_ASSERT_TRUE(f.updater.state().error == app::UpdateError::Memory);

    TEST_ASSERT_EQUAL(200, f.post("/api/update/check"));
    TEST_ASSERT_EQUAL(200, f.get("/api/update"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, f.last.body.find(R"("phase":"preparing")"));
    TEST_ASSERT_EQUAL(409, f.post("/api/update/check")); // bis zum Neustart nichts Weiteres

    app::UpdateState before = f.updater.state();
    strcpy(before.releases[0].version, "0.2.0");
    before.checked = true;
    Fixture after; // nach dem Neustart
    TEST_ASSERT_FALSE(after.updater.repeat(app::UpdateJob::Stable)); // ohne den alten Stand ist die Version unbekannt
    TEST_ASSERT_FALSE(after.updater.repeat(app::UpdateJob::None));
    after.updater.restore(before);
    TEST_ASSERT_TRUE(after.updater.state().phase == app::UpdatePhase::Idle);
    TEST_ASSERT_TRUE(after.updater.repeat(app::UpdateJob::Stable));
    TEST_ASSERT_TRUE(after.updater.state().phase == app::UpdatePhase::Downloading);
    TEST_ASSERT_EQUAL(1, after.updater.pending);
}

void test_dev_channel_uses_fixed_tag() {
    Fixture f;
    f.downloader.addRelease(kReleases, "dev", "0.3.0-dev.2", app::firmwareBoard(), image());
    f.updater.requestCheck();
    f.updater.work();
    TEST_ASSERT_TRUE(f.updater.requestInstall(app::Channel::Dev));
    TEST_ASSERT_TRUE(f.updater.work());
    TEST_ASSERT_EQUAL_STRING((kReleases + "download/dev/EMS-RCxx-0.3.0-dev.2-" + app::firmwareBoard() + ".bin").c_str(), f.downloader.opened.back().c_str());
}

void test_failed_update_keeps_old_firmware() {
    const auto attempt = [](void (*damage)(Fixture &), app::UpdateError error, app::FirmwareError firmware) {
        Fixture f;
        f.downloader.addRelease(kReleases, "v0.2.0", "0.2.0", app::firmwareBoard(), image());
        f.updater.requestCheck();
        f.updater.work();
        damage(f);
        f.updater.requestInstall(app::Channel::Stable);
        if (f.updater.pending) {
            TEST_ASSERT_FALSE(f.updater.work());
        }
        const app::UpdateState state = f.updater.state();
        TEST_ASSERT_EQUAL(static_cast<int>(error), static_cast<int>(state.error));
        TEST_ASSERT_EQUAL(static_cast<int>(firmware), static_cast<int>(state.firmware));
        TEST_ASSERT_FALSE(f.target.active);
        TEST_ASSERT_EQUAL(f.target.begins, f.target.aborts);
        TEST_ASSERT_EQUAL(0, f.downloader.openCount);
        TEST_ASSERT_TRUE(f.updater.reserve()); // neuer Versuch möglich
    };
    static const std::string bin = kReleases + "download/v0.2.0/EMS-RCxx-0.2.0-" + app::firmwareBoard() + ".bin";
    using app::FirmwareError;
    using app::UpdateError;
    attempt([](Fixture & f) { f.downloader.offline = true; }, UpdateError::Offline, FirmwareError::None);
    attempt([](Fixture & f) { f.downloader.cutAfter = 3000; }, UpdateError::Offline, FirmwareError::None);
    attempt([](Fixture & f) { f.downloader.files.erase(bin); }, UpdateError::NoRelease, FirmwareError::None);
    attempt([](Fixture & f) { f.downloader.files[bin][100] = 'y'; }, UpdateError::Firmware, FirmwareError::Md5);
    attempt([](Fixture & f) { f.downloader.files[bin] += "mehr"; }, UpdateError::Firmware, FirmwareError::Size);
    attempt([](Fixture & f) { f.updater.launches = false; }, UpdateError::Memory, FirmwareError::None);
}

void test_unusable_release_is_not_offered() {
    const std::string board = app::firmwareBoard();
    const std::string md5(32, 'a');
    const auto        entry = [&](const std::string & file, const std::string & size, const std::string & sum) {
        return R"({"version":"0.2.0","date":"2026-12-29","files":{")" + board + R"(":{"file":")" + file + R"(","size":)" + size + R"(,"md5":")" + sum + "\"}}}";
    };
    for (const std::string & text : {std::string("<html>"), std::string("{}"), std::string(R"({"version":"0.2.0","date":"2026-12-29","files":{"ANDERES":{}}})"),
                                     entry("../x.bin", "5", md5), entry("x.bin", "0", md5), entry("x.bin", "-1", md5), entry("x.bin", "5", "abc"), entry(std::string(80, 'x'), "5", md5)}) {
        Fixture f;
        f.downloader.files[kReleases + "latest/download/firmware.json"] = text;
        f.updater.requestCheck();
        f.updater.work();
        TEST_ASSERT_EQUAL_STRING_MESSAGE("", f.updater.state().releases[0].version, text.c_str());
        TEST_ASSERT_EQUAL(static_cast<int>(app::UpdateError::NoRelease), static_cast<int>(f.updater.state().error));
    }
}

// --- Heizkurven-Job ---

struct FakeCurveStore : app::CurveStore {
    int                           loads = 0;
    int                           saves = 0;
    uint8_t                       last  = 0;
    bool load(uint8_t hc, core::HeatCurveLearner::State &) override {
        loads++;
        last = hc;
        return false;
    }
    void save(uint8_t hc, const core::HeatCurveLearner::State &) override {
        saves++;
        last = hc;
    }
};

float noSensor() {
    return NAN;
}

void test_curve_job_reads_only_and_paces_itself() {
    MockEmsEspRestServer server;
    server.deviceEntities.push_back(
        {"thermostat", R"({"hc1.designtemp":{"name":"hc1.designtemp","type":"number","value":55,"min":30,"max":90,"readable":true,"writeable":true}})"});
    core::EmsEspRestClient client(server, "test-key");
    FakeStore              settings;
    FakeHeating            heating;
    FakeCurveStore         store;
    app::HeatCurveJob      job(heating, settings, store, noSensor);

    job.run(client, 0); // kein Heizkreis gewählt
    TEST_ASSERT_EQUAL(0, server.received.size());

    settings.value.circuit = 1;
    job.run(client, 1000);
    const size_t first = server.received.size();
    TEST_ASSERT_GREATER_THAN(0, first);
    TEST_ASSERT_EQUAL(1, store.loads);

    job.run(client, 2000);
    TEST_ASSERT_EQUAL(first, server.received.size());
    job.run(client, 1000 + core::HeatCurveLearner::kIntervalSec * 1000);
    TEST_ASSERT_GREATER_THAN(first, server.received.size());
    TEST_ASSERT_EQUAL(1, store.loads);

    settings.value.circuit = 3; // neuer Kreis, neuer Lernstand, und zwar sofort
    job.run(client, 2000 + core::HeatCurveLearner::kIntervalSec * 1000);
    TEST_ASSERT_EQUAL(2, store.loads);
    TEST_ASSERT_EQUAL(3, store.last);
    TEST_ASSERT_EQUAL(0, server.postCount());
}

void test_versions_are_compared() {
    TEST_ASSERT_TRUE(app::isNewer("0.2.0", "0.1.9"));
    TEST_ASSERT_TRUE(app::isNewer("0.10.0", "0.9.0"));
    TEST_ASSERT_TRUE(app::isNewer("1.0", "0.9.9"));
    TEST_ASSERT_TRUE(app::isNewer("0.2.0-dev.2", "0.2.0")); // baut auf 0.2.0 auf
    TEST_ASSERT_TRUE(app::isNewer("0.2.0-dev.10", "0.2.0-dev.9"));
    TEST_ASSERT_TRUE(app::isNewer("0.2.0-dev.1", "0.1.0"));
    TEST_ASSERT_FALSE(app::isNewer("0.2.0", "0.2.0-dev.7"));
    TEST_ASSERT_TRUE(app::isNewer("0.3.0", "0.2.0-dev.7"));
    TEST_ASSERT_FALSE(app::isNewer("0.2.0", "0.2.0"));
    TEST_ASSERT_FALSE(app::isNewer("", "0.1.0"));
}

void test_newer_release_is_found_in_the_right_channel() {
    app::UpdateState state;
    app::Channel     channel = app::Channel::Stable;
    TEST_ASSERT_FALSE(app::findNewer(state, "0.2.0", channel));
    app::Release & stable = state.releases[0];
    app::Release & dev    = state.releases[1];
    strcpy(dev.version, "0.2.0-dev.5");
    TEST_ASSERT_FALSE(app::findNewer(state, "0.2.0", channel)); // Stabil bleibt bei stabilen Versionen
    TEST_ASSERT_TRUE(app::findNewer(state, "0.2.0-dev.4", channel));
    TEST_ASSERT_EQUAL(app::Channel::Dev, channel);
    strcpy(stable.version, "0.2.0");
    TEST_ASSERT_FALSE(app::findNewer(state, "0.2.0-dev.5", channel));
    strcpy(stable.version, "0.3.0");
    TEST_ASSERT_TRUE(app::findNewer(state, "0.2.0-dev.4", channel));
    TEST_ASSERT_EQUAL(app::Channel::Stable, channel);
    TEST_ASSERT_TRUE(app::findNewer(state, "0.2.0", channel));
    TEST_ASSERT_EQUAL(app::Channel::Stable, channel);
    TEST_ASSERT_FALSE(app::findNewer(state, "0.3.0", channel));
}

uint32_t programTime = 0;

void test_programs_are_shown_and_changed() {
    Fixture                f;
    app::DemoGateway       gateway(f.store, true, [] { return programTime; });
    core::EmsEspRestClient client(gateway, "");
    JsonDocument           json;
    const auto             run = [&] {
        for (int i = 0; i < 20; i++, programTime += 1000) {
            bool saved = false;
            f.heating.job.step(client, programTime, saved);
        }
    };
    const auto read = [&] {
        TEST_ASSERT_EQUAL(200, f.get("/api/programs"));
        TEST_ASSERT_FALSE(deserializeJson(json, f.last.body));
    };
    const auto expectError = [&](int status, const char * code, const std::string & body, const char * path = "/api/programs/save") {
        TEST_ASSERT_EQUAL_MESSAGE(status, f.post(path, body.c_str()), body.c_str());
        TEST_ASSERT_TRUE_MESSAGE(f.last.body.find(code) != std::string::npos, f.last.body.c_str());
    };
    TEST_ASSERT_EQUAL(401, f.get("/api/programs"));
    TEST_ASSERT_EQUAL(401, f.post("/api/programs/open", R"({"id":0})"));
    f.login();
    read();
    run();
    read();
    TEST_ASSERT_EQUAL(5, json["programs"].size()); // drei Heizkreise, Warmwasser, Zirkulation
    TEST_ASSERT_EQUAL(17, json["programs"][4].as<int>());
    TEST_ASSERT_TRUE(json["program"].isNull());
    f.store.value.hiddenCircuits = 0b010;
    f.store.value.hiddenParts    = ui::PartCirculation;
    read();
    TEST_ASSERT_EQUAL(3, json["programs"].size());

    expectError(400, "unknown", R"({"id":1})", "/api/programs/open"); // kein zweites Programm
    expectError(400, "unknown", R"({"id":99})", "/api/programs/open");
    expectError(409, "programChanged", R"({"id":0,"revision":0,"days":1,"day":{"rest":"eco","periods":[]}})");
    TEST_ASSERT_EQUAL(200, f.post("/api/programs/open", R"({"id":0})"));
    read();
    TEST_ASSERT_EQUAL_STRING("loading", json["load"]);
    run();
    read();
    TEST_ASSERT_EQUAL_STRING("ready", json["load"]);
    JsonObject program = json["program"];
    TEST_ASSERT_TRUE(program["editable"].as<bool>());
    TEST_ASSERT_EQUAL(3, program["perDay"].as<int>());
    TEST_ASSERT_EQUAL_STRING("off", program["levels"][0]);
    TEST_ASSERT_EQUAL(330, program["days"][0]["periods"][0][0].as<int>());
    TEST_ASSERT_EQUAL_STRING("comfort", program["days"][0]["periods"][0][2]);

    const std::string start = "{\"id\":0,\"revision\":" + std::to_string(json["revision"].as<int>()) + ",\"days\":3,\"day\":";
    expectError(400, "unknown", start + "{}}");
    expectError(400, "unknown", start + R"({"rest":"warm","periods":[]}})");
    expectError(400, "unknown", start + R"({"rest":"eco","periods":[[480,360,"comfort"]]}})");
    expectError(400, "unknown", start + R"({"rest":"eco","periods":[[360,99999,"comfort"]]}})");
    expectError(400, "programTooMany", start + R"({"rest":"eco","periods":[[60,120,"comfort"],[180,240,"comfort"],[300,360,"comfort"],[420,480,"comfort"]]}})");
    expectError(409, "programChanged", R"({"id":16,"revision":1,"days":1,"day":{"rest":"eco","periods":[]}})");
    TEST_ASSERT_EQUAL(200, f.post("/api/programs/save", (start + R"({"rest":"off","periods":[[360,1320,"comfort"]]}})").c_str()));
    read();
    TEST_ASSERT_EQUAL_STRING("running", json["save"]);
    expectError(409, "programBusy", R"({"id":16})", "/api/programs/open");
    run();
    read();
    TEST_ASSERT_EQUAL_STRING("done", json["save"]);
    TEST_ASSERT_EQUAL_STRING("off", json["program"]["days"][1]["rest"]);
    TEST_ASSERT_EQUAL(360, json["program"]["days"][1]["periods"][0][0].as<int>());
    TEST_ASSERT_EQUAL(330, json["program"]["days"][2]["periods"][0][0].as<int>());
    expectError(409, "programChanged", start + R"({"rest":"eco","periods":[]}})"); // veralteter Stand
}

} // namespace

void run_web_tests() {
    RUN_TEST(test_programs_are_shown_and_changed);
    RUN_TEST(test_versions_are_compared);
    RUN_TEST(test_newer_release_is_found_in_the_right_channel);
    RUN_TEST(test_everything_needs_login);
    RUN_TEST(test_missing_code_never_opens);
    RUN_TEST(test_foreign_origin_is_refused);
    RUN_TEST(test_secrets_never_leave);
    RUN_TEST(test_login_lock);
    RUN_TEST(test_session_expires);
    RUN_TEST(test_stay_signed_in);
    RUN_TEST(test_reset_on_display_wins_over_password_change);
    RUN_TEST(test_change_password);
    RUN_TEST(test_empty_secret_keeps_and_null_deletes);
    RUN_TEST(test_new_address_needs_key_again);
    RUN_TEST(test_time_server_can_be_set_and_cleared);
    RUN_TEST(test_invalid_settings_change_nothing);
    RUN_TEST(test_valid_settings_are_reported_once);
    RUN_TEST(test_view_and_names_on_large_display);
    RUN_TEST(test_overview_shows_the_whole_plant_on_large_displays_only);
    RUN_TEST(test_status_tells_whether_the_sensor_controls_the_heating);
    RUN_TEST(test_small_display_has_no_view);
    RUN_TEST(test_status_without_values);
    RUN_TEST(test_firmware_must_match_board);
    RUN_TEST(test_receiver_accepts_only_complete_and_correct_firmware);
    RUN_TEST(test_only_github_addresses);
    RUN_TEST(test_update_by_click);
    RUN_TEST(test_update_with_little_memory_restarts_first);
    RUN_TEST(test_dev_channel_uses_fixed_tag);
    RUN_TEST(test_failed_update_keeps_old_firmware);
    RUN_TEST(test_unusable_release_is_not_offered);
    RUN_TEST(test_curve_job_reads_only_and_paces_itself);
}
