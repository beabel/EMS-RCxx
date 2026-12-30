/**
 * Weboberfläche am PC: die echten Endpunkte aus src/web/ mit einer ausgedachten Anlage, ohne Display und Gateway.
 * Start: .pio/build/simulator_web/program [Port] [--neu]
 * Mit --neu beginnt die Einrichtung von vorn. Der Einrichtungscode ist "TESTCODE".
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <thread>

#include "MockRelease.h"
#include "app/demo_gateway.h"
#include "app/firmware_receiver.h"
#include "app/program_service.h"
#include "version.h"
#include "web/web_api.h"
#include "web_page.h"

namespace {

uint32_t millis() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now() - start).count());
}

class Store : public app::SettingsStore {
  public:
    app::Settings value;

    app::Settings load() override {
        return value;
    }
    bool save(const app::Settings & next) override {
        value = next;
        return true;
    }
};
Store store;

uint32_t changedAt = 0; // letzte Änderung, danach dauert das Verbinden einen Moment

/// Ausgedachte Anlage: Das WLAN "Falsch" und das Gateway "falsch" scheitern, alles andere gelingt.
class Heating : public app::HeatingService {
  public:
    /// Jede Anfrage bringt den Auftrag im Hintergrund einen Schritt weiter.
    app::ProgramService * programs() override {
        bool saved = false;
        client_.assignCircuit(store.value.circuit);
        job_.step(client_, millis(), saved);
        return &job_;
    }
    app::Link link() override {
        const app::Settings & s = store.value;
        if (!s.wifiSsid[0]) {
            return app::Link::NotConfigured;
        }
        if (changedAt && millis() - changedAt < 1500) {
            return app::Link::WifiConnecting;
        }
        if (strcmp(s.wifiSsid, "Falsch") == 0) {
            return app::Link::WifiFailed;
        }
        if (!s.gatewayHost[0]) {
            return app::Link::NotConfigured;
        }
        if (strcmp(s.gatewayHost, "falsch") == 0) {
            return app::Link::GatewayUnreachable;
        }
        return s.gatewayKey[0] ? app::Link::Online : app::Link::Unauthorized;
    }
    app::HomeValues home() override {
        app::HomeValues v;
        v.room = 21.3f, v.roomTarget = 21.5f, v.outdoor = 4.8f, v.hotWater = 55.1f, v.heating = true, v.circuitHeat = app::CircuitHeat::Heating;
        strcpy(v.mode, "auto");
        return v;
    }
    app::PlantValues plant() override {
        app::PlantValues p;
        p.hasHotWater = link() == app::Link::Online;
        p.hotWaterTarget = 55, p.flow = 38.4f, p.pressure = 1.6f, p.collector = 24.5f, p.solarToday = 3200;
        return p;
    }
    app::HomeValues circuit(uint8_t hc) override {
        app::HomeValues v = home();
        if (hc != 1) {
            v.room = 18.0f + hc, v.roomTarget = 18.5f + hc, v.humidity = 40.0f + hc;
            strcpy(v.mode, hc == 2 ? "eco" : "auto");
            v.vacation = hc == 3;
        }
        if (hc == 3) { // ohne Raumgerät, hier zählt der Sensor des Displays
            v.room = v.humidity = NAN;
        }
        return v;
    }
    bool system(core::SystemInfo & out) override {
        if (link() != app::Link::Online) {
            return false;
        }
        out = core::SystemInfo{};
        strcpy(out.version, "3.10.0");
        out.writable        = true;
        out.heatingCircuits = hal::BOARD.role == hal::DeviceRole::System ? 0b111 : 0b11;
        add(out, "boiler", "GB172", 0x08);
        add(out, "thermostat", "RC310", 0x10);
        add(out, "mixer", "MM100", 0x20);
        if (hal::BOARD.role == hal::DeviceRole::System) {
            add(out, "solar", "SM100", 0x30);
        }
        out.master = out.devices[1];
        return true;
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
        return 1798570000;
    }
    core::CircuitAssignment assignment(uint8_t) override {
        return core::CircuitAssignment::Unknown;
    }
    void settingsChanged() override {
        changedAt = millis() | 1;
    }

  private:
    static void add(core::SystemInfo & out, const char * type, const char * name, uint8_t id) {
        core::DeviceInfo & device = out.devices[out.deviceCount++];
        strcpy(device.type, type);
        strcpy(device.name, name);
        device.deviceId = id;
    }

    app::DemoGateway       gateway_{store, hal::BOARD.role == hal::DeviceRole::System, millis};
    core::EmsEspRestClient client_{gateway_, "", core::WritePolicy::Production, hal::BOARD.role != hal::DeviceRole::System};
    app::ProgramJob        job_;
};
Heating heating;

class Network : public app::NetworkService {
  public:
    app::NetworkState state() override {
        app::NetworkState s;
        s.connected   = store.value.wifiSsid[0] && strcmp(store.value.wifiSsid, "Falsch") != 0 && !(changedAt && millis() - changedAt < 1000);
        s.accessPoint = setupMode;
        strcpy(s.apSsid, "EMS-RCxx");
        strcpy(s.ip, s.connected ? "192.0.2.17" : "192.168.4.1");
        s.rssi = -61;
        strcpy(s.timeServer, store.value.timeServer[0] ? store.value.timeServer : "192.0.2.1");
        s.timeAnswered = strcmp(s.timeServer, "falsch") != 0;
        return s;
    }
    bool startScan() override {
        scanAt_ = millis() | 1;
        return true;
    }
    bool scanning() override {
        return scanAt_ && millis() - scanAt_ < 1200;
    }
    size_t networks(app::FoundNetwork * out, size_t max) override {
        static const app::FoundNetwork kFound[] = {{"Heimnetz", -48, true}, {"Falsch", -63, true}, {"Gäste", -71, false}, {"<b>Nachbar</b>", -84, true}};
        const size_t count = !scanAt_ || scanning() ? 0 : std::min(max, std::size(kFound));
        std::copy_n(kFound, count, out);
        return count;
    }

    bool setupMode = false;

  private:
    uint32_t scanAt_ = 0;
};
Network network;

class Curve : public app::CurveService {
  public:
    core::CurveAdvice advice() override {
        core::CurveAdvice a;
        a.status   = core::CurveAdvice::Status::Suggest;
        a.value    = core::CurveAdvice::Value::Design;
        a.current  = 55;
        a.proposed = 52;
        a.nights   = 7;
        return a;
    }
};
Curve curve;

web::RoomReading room() {
    web::RoomReading r;
    if (store.value.sensor != app::SensorType::None) {
        r.temperature = 21.4f + store.value.temperatureOffset, r.humidity = 46 + store.value.humidityOffset, r.health = "ok", r.model = "DHT22";
        r.use = "heating", strcpy(r.profile, "RC100H");
    }
    return r;
}

class PcPlatform : public web::Platform {
  public:
    void random(uint8_t * out, size_t size) override {
        std::random_device source;
        while (size--) {
            *out++ = static_cast<uint8_t>(source());
        }
    }
    /// Nur eine einfache Streuung für den Simulator, das Display nimmt PBKDF2.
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
        return 123456;
    }
    void restart() override {
        puts("Neustart angefordert");
    }
};
PcPlatform platform;

/// Nachgestellte Releases: stabil 0.2.0, Vorabversion 0.2.0-dev.9. Installiert wird nichts, nur geprüft.
class SlowDownloader : public MockDownloader {
  public:
    int open(const char * url) override {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        return MockDownloader::open(url);
    }
};
class SlowTarget : public MockFirmwareTarget {
  public:
    bool write(const uint8_t * data, size_t size) override {
        std::this_thread::sleep_for(std::chrono::microseconds(1500));
        return MockFirmwareTarget::write(data, size);
    }
};
class PcUpdater : public app::Updater {
  public:
    using app::Updater::Updater;

  protected:
    bool launch() override {
        std::thread([this] {
            if (run()) {
                puts("Neue Firmware geprüft, Neustart");
                release();
            }
        }).detach();
        return true;
    }
};
SlowDownloader downloader;
SlowTarget     target;
PcUpdater      updater(downloader, target, UPDATE_REPOSITORY);

web::WebApi api(store, heating, network, curve, updater, room, platform, hal::BOARD);

std::string header(const std::string & head, const char * name) {
    const std::string key = std::string("\r\n") + name + ": ";
    const char *      hit = strcasestr(head.c_str(), key.c_str());
    if (!hit) {
        return "";
    }
    hit += key.size();
    return std::string(hit, strcspn(hit, "\r"));
}

void serve(int client) {
    std::string in;
    char        buffer[4096];
    size_t      end;
    while ((end = in.find("\r\n\r\n")) == std::string::npos) {
        const ssize_t n = read(client, buffer, sizeof(buffer));
        if (n <= 0) {
            return;
        }
        in.append(buffer, n);
    }
    const std::string head   = in.substr(0, end);
    std::string       body   = in.substr(end + 4);
    const size_t      length = strtoul(header(head, "Content-Length").c_str(), nullptr, 10);
    while (body.size() < length) {
        const ssize_t n = read(client, buffer, sizeof(buffer));
        if (n <= 0) {
            return;
        }
        body.append(buffer, n);
    }

    const bool        post   = head.rfind("POST ", 0) == 0;
    const size_t      start  = head.find(' ') + 1;
    const std::string path   = head.substr(start, head.find(' ', start) - start);
    const std::string host   = header(head, "Host");
    const std::string origin = header(head, "Origin");
    const std::string cookie = header(head, "Cookie");

    std::string out;
    if (path.rfind("/api/", 0) == 0) {
        web::Response response;
        if (path == "/api/firmware") {
            response.status = api.authorizeUpload({post, path.c_str(), host.c_str(), origin.c_str(), cookie.c_str(), ""});
            response.body   = response.status == 200 ? "{}" : R"({"error":"login"})";
            if (response.status == 200) {
                app::FirmwareReceiver receiver(target, app::firmwareMarker());
                app::FirmwareError    error = receiver.begin(body.size(), header(head, "X-MD5").c_str());
                if (error == app::FirmwareError::None) {
                    error = receiver.write(reinterpret_cast<const uint8_t *>(body.data()), body.size());
                }
                if (error == app::FirmwareError::None) {
                    error = receiver.finish();
                }
                if (error != app::FirmwareError::None) {
                    response.status = 400;
                    response.body   = std::string(R"({"error":")") + web::firmwareErrorName(error) + "\"}";
                }
            }
        } else if (body.size() > web::WebApi::kMaxBody) {
            response.status = 413;
            response.body   = R"({"error":"tooLarge"})";
        } else {
            api.handle({post, path.c_str(), host.c_str(), origin.c_str(), cookie.c_str(), body.c_str()}, response);
        }
        api.update();
        out = "HTTP/1.1 " + std::to_string(response.status) + " -\r\nContent-Type: application/json\r\n";
        if (!response.cookie.empty()) {
            out += "Set-Cookie: " + response.cookie + "\r\n";
        }
        out += "Content-Length: " + std::to_string(response.body.size()) + "\r\nConnection: close\r\n\r\n" + response.body;
    } else {
        out = std::string("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Encoding: gzip\r\nContent-Security-Policy: ") + web::kPagePolicy
              + "\r\nContent-Length: " + std::to_string(sizeof(web::kPage)) + "\r\nConnection: close\r\n\r\n";
        out.append(reinterpret_cast<const char *>(web::kPage), sizeof(web::kPage));
    }
    for (size_t sent = 0; sent < out.size();) {
        const ssize_t n = write(client, out.data() + sent, out.size() - sent);
        if (n <= 0) {
            return;
        }
        sent += n;
    }
}

} // namespace

int main(int argc, char ** argv) {
    int port = 8080;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--neu") == 0) {
            network.setupMode = true;
        } else {
            port = atoi(argv[i]);
        }
    }
    const std::string base  = std::string("https://github.com/") + UPDATE_REPOSITORY + "/releases/";
    const std::string image = '\xE9' + std::string(900 * 1000, 'x') + app::firmwareMarker();
    downloader.addRelease(base, "v0.2.0", "0.2.0", app::firmwareBoard(), image);
    if (!network.setupMode) { // mit --neu fehlt die Vorabversion
        downloader.addRelease(base, "dev", "0.2.0-dev.9", app::firmwareBoard(), image);
    }
    strcpy(store.value.setupCode, "TESTCODE");
    if (!network.setupMode) {
        strcpy(store.value.wifiSsid, "Heimnetz");
        strcpy(store.value.wifiPassword, "nur-ein-beispiel");
        strcpy(store.value.gatewayHost, "ems-esp.local");
        strcpy(store.value.gatewayKey, "beispiel");
        store.value.circuit = 1;
    }

    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    const int yes      = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    sockaddr_in address{};
    address.sin_family      = AF_INET;
    address.sin_port        = htons(static_cast<uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) || listen(listener, 8)) {
        perror("Port belegt");
        return 1;
    }
    printf("Weboberfläche: http://localhost:%d  (Einrichtungscode TESTCODE)\n", port);
    fflush(stdout);
    while (true) {
        const int client = accept(listener, nullptr, nullptr);
        if (client >= 0) {
            serve(client);
            close(client);
        }
    }
}
