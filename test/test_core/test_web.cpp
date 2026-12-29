#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "app/heat_curve_job.h"
#include "web/firmware_check.h"
#include "web/web_api.h"

#include "MockEmsEspRestServer.h"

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
    core::SystemInfo info{};
    bool             known   = true;
    int              changes = 0;
    uint32_t         time    = 0;

    FakeHeating() {
        info.heatingCircuits = 0b101; // hc1 und hc3
    }
    app::Link link() override {
        return linkState;
    }
    app::HomeValues home() override {
        app::HomeValues v;
        v.room = 21.25f;
        return v;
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

    void random(uint8_t * out, size_t size) override {
        while (size--) {
            *out++ = next++;
        }
    }
    bool hash(const char * password, const char * salt, uint8_t (&out)[kHashSize]) override {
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

web::RoomReading noRoom() {
    return {};
}

/// Ein Display mit gespeicherten Geheimnissen und ein Browser, der sich das Cookie merkt
struct Fixture {
    FakeStore     store;
    FakeHeating   heating;
    FakeNetwork   network;
    FakeCurve     curve;
    FakePlatform  platform;
    web::WebApi   api{store, heating, network, curve, noRoom, platform, hal::ESP32_2432S028};
    web::Response last;
    std::string   cookie;
    std::string   origin = "http://display";

    Fixture() {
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
    for (const char * path : {"/api/status", "/api/settings", "/api/networks", "/api/unbekannt"}) {
        TEST_ASSERT_EQUAL(401, f.get(path));
    }
    for (const char * path : {"/api/settings", "/api/networks", "/api/password", "/api/restart", "/api/logout"}) {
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
        R"({"circuit":1,"sensor":7})",
        R"({"circuit":1,"sensorDataPin":21})",
        R"({"circuit":1,"temperatureOffset":5.1})",
        R"({"circuit":1,"temperatureOffset":null})",
        R"({"circuit":1,"humidityOffset":-21})",
        R"({"circuit":1,"menuLevel":3})",
        R"({"circuit":1,"brightness":0})",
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

void test_valid_settings_are_reported_once() {
    Fixture f;
    f.login();
    TEST_ASSERT_EQUAL(200, f.post("/api/settings", R"({"circuit":3,"sensor":6,"sensorDataPin":22,"temperatureOffset":-1.5,"brightness":50})"));
    TEST_ASSERT_EQUAL(3, f.store.value.circuit);
    TEST_ASSERT_EQUAL(22, f.store.value.sensorDataPin);
    TEST_ASSERT_EQUAL_FLOAT(-1.5f, f.store.value.temperatureOffset);
    TEST_ASSERT_EQUAL(50, f.store.value.brightness);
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

void feedText(web::FirmwareCheck & check, const std::string & text, size_t step) {
    for (size_t i = 0; i < text.size(); i += step) {
        const std::string part = text.substr(i, step);
        check.feed(reinterpret_cast<const uint8_t *>(part.data()), part.size());
    }
}

void test_firmware_must_match_board() {
    const std::string own = web::firmwareMarker();
    for (size_t step : {1u, 7u, 1000u}) {
        web::FirmwareCheck good(own.c_str());
        feedText(good, "\xE9..<<EMS-RCxx:<EMS" + own + "...", step);
        TEST_ASSERT_TRUE(good.accepted());

        web::FirmwareCheck foreign(own.c_str());
        feedText(foreign, "\xE9..<EMS-RCxx:ES3R50T>...", step);
        TEST_ASSERT_TRUE(foreign.looksLikeImage());
        TEST_ASSERT_FALSE(foreign.accepted());

        web::FirmwareCheck noImage(own.c_str());
        feedText(noImage, "PK" + own, step);
        TEST_ASSERT_FALSE(noImage.accepted());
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
    core::EmsEspRestClient client(server, "test-key", core::WritePolicy::Production);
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

} // namespace

void run_web_tests() {
    RUN_TEST(test_everything_needs_login);
    RUN_TEST(test_missing_code_never_opens);
    RUN_TEST(test_foreign_origin_is_refused);
    RUN_TEST(test_secrets_never_leave);
    RUN_TEST(test_login_lock);
    RUN_TEST(test_session_expires);
    RUN_TEST(test_change_password);
    RUN_TEST(test_empty_secret_keeps_and_null_deletes);
    RUN_TEST(test_new_address_needs_key_again);
    RUN_TEST(test_invalid_settings_change_nothing);
    RUN_TEST(test_valid_settings_are_reported_once);
    RUN_TEST(test_status_without_values);
    RUN_TEST(test_firmware_must_match_board);
    RUN_TEST(test_curve_job_reads_only_and_paces_itself);
}
