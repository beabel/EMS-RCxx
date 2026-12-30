// WLAN-Ablauf und Gateway-Abfrage gegen simuliertes Funkmodul und Gateway
#include <unity.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "MockEmsEspRestServer.h"
#include "app/heating_service_impl.h"
#include "app/time_server.h"

using namespace app;
using core::ApiStatus;

namespace {

struct MockRadio : WifiRadio {
    bool        up       = false;
    bool        apOpen   = false;
    bool        inUse    = false;
    bool        busy     = false;
    int         attempts = 0;
    int         scans    = 0;
    int         level    = -50;
    int         best     = kNoSignal;
    std::string ssid;

    bool connected() override {
        return up;
    }
    void connect(const char * name, const char *) override {
        attempts++;
        ssid = name;
    }
    void disconnect() override {
        up = false;
    }
    void openAccessPoint() override {
        apOpen = true;
    }
    void closeAccessPoint() override {
        apOpen = false;
    }
    bool accessPointInUse() override {
        return inUse;
    }
    bool scan() override {
        scans++;
        return true;
    }
    bool radioScanning() override {
        return busy;
    }
    int signal() override {
        return level;
    }
    int strongest() override {
        return best;
    }
};

void runWifi(WifiFlow & flow, uint32_t from, uint32_t to, bool mayRoam = false) {
    for (uint32_t t = from; t <= to; t += 500) {
        flow.tick(t, mayRoam);
    }
}

void test_wifi_without_credentials_opens_access_point() {
    MockRadio radio;
    WifiFlow  flow(radio);
    flow.configure("", "", true, 0);
    runWifi(flow, 0, 600000);
    TEST_ASSERT_TRUE(radio.apOpen);
    TEST_ASSERT_TRUE(flow.phase() == WifiPhase::NotConfigured);
    TEST_ASSERT_EQUAL(0, radio.attempts);
    flow.requestScan(); // die Suche muss auch vor der Einrichtung gehen
    flow.tick(600500);
    TEST_ASSERT_EQUAL(1, radio.scans);
}

void test_wifi_setup_keeps_access_point_until_page_showed_address() {
    MockRadio radio;
    WifiFlow  flow(radio);
    flow.configure("", "", true, 0);
    flow.configure("Heim", "geheim123", false, 1000);
    TEST_ASSERT_EQUAL_STRING("Heim", radio.ssid.c_str());
    radio.up = true;
    runWifi(flow, 1500, 1500 + WifiFlow::kCloseAfterMs - 500);
    TEST_ASSERT_TRUE(flow.phase() == WifiPhase::Connected);
    TEST_ASSERT_TRUE(radio.apOpen);
    runWifi(flow, 1500 + WifiFlow::kCloseAfterMs, 1500 + WifiFlow::kCloseAfterMs);
    TEST_ASSERT_FALSE(radio.apOpen);
}

void test_wifi_typo_does_not_lock_out() {
    MockRadio radio;
    WifiFlow  flow(radio);
    flow.configure("Heim", "falsch", false, 0);
    runWifi(flow, 0, 30 * 60000);
    TEST_ASSERT_TRUE(flow.phase() == WifiPhase::Failed);
    TEST_ASSERT_TRUE(radio.apOpen);
    TEST_ASSERT_GREATER_THAN(10, radio.attempts);
    TEST_ASSERT_LESS_THAN(40, radio.attempts);
}

void test_wifi_loss_reconnects_and_opens_access_point_late() {
    MockRadio radio;
    WifiFlow  flow(radio);
    flow.configure("Heim", "geheim123", true, 0);
    radio.up = true;
    runWifi(flow, 0, 10000);
    TEST_ASSERT_FALSE(radio.apOpen);

    radio.up = false;
    runWifi(flow, 10500, 10500 + WifiFlow::kOpenAfterMs - 500);
    TEST_ASSERT_GREATER_THAN(3, radio.attempts);
    TEST_ASSERT_FALSE(radio.apOpen);
    runWifi(flow, 10500 + WifiFlow::kOpenAfterMs, 10500 + WifiFlow::kOpenAfterMs);
    TEST_ASSERT_TRUE(radio.apOpen);

    radio.up = true;
    runWifi(flow, 400000, 400000 + WifiFlow::kCloseAfterMs);
    TEST_ASSERT_TRUE(flow.phase() == WifiPhase::Connected);
    TEST_ASSERT_FALSE(radio.apOpen);
}

void test_wifi_scan_waits_for_running_attempt() {
    MockRadio radio;
    WifiFlow  flow(radio);
    flow.configure("Heim", "geheim123", false, 0);
    flow.requestScan();
    flow.tick(1000);
    TEST_ASSERT_EQUAL(0, radio.scans);
    runWifi(flow, 1500, WifiFlow::kAttemptMs + 500);
    TEST_ASSERT_EQUAL(1, radio.scans);
    radio.busy             = true;
    const int attempts     = radio.attempts;
    runWifi(flow, 21000, 60000);
    TEST_ASSERT_EQUAL(attempts, radio.attempts); // und umgekehrt
}

/// Verbunden mit schwachem Empfang
struct WeakWifi {
    MockRadio radio;
    WifiFlow  flow{radio};

    WeakWifi() {
        flow.configure("Heim", "geheim123", true, 0);
        radio.up    = true;
        radio.level = -80;
        radio.best  = -60;
        flow.tick(0, true);
    }
};

constexpr uint32_t kRoamAt = WifiFlow::kWeakMs; // Beginn der ersten Suche

void test_wifi_roams_to_much_stronger_sender() {
    WeakWifi w;
    runWifi(w.flow, 500, kRoamAt - 500, true);
    TEST_ASSERT_EQUAL(0, w.radio.scans);
    w.flow.tick(kRoamAt, true);
    TEST_ASSERT_EQUAL(1, w.radio.scans);
    w.radio.busy = true;
    runWifi(w.flow, kRoamAt + 500, kRoamAt + 3000, true);
    TEST_ASSERT_EQUAL(1, w.radio.attempts); // erst das Ergebnis abwarten
    w.radio.busy = false;
    w.flow.tick(kRoamAt + 3500, true);
    TEST_ASSERT_EQUAL(2, w.radio.attempts);
    TEST_ASSERT_TRUE(w.flow.switching());
    TEST_ASSERT_TRUE(w.flow.phase() == WifiPhase::Connected);

    w.radio.up = true;
    w.flow.tick(kRoamAt + 6000, true);
    TEST_ASSERT_FALSE(w.flow.switching());
    TEST_ASSERT_TRUE(w.flow.phase() == WifiPhase::Connected);
    // Ist der Empfang auch dort schwach, springt er nicht gleich zurück.
    runWifi(w.flow, kRoamAt + 6500, kRoamAt + WifiFlow::kRoamPauseMs - 500, true);
    TEST_ASSERT_EQUAL(2, w.radio.attempts);
    TEST_ASSERT_EQUAL(1, w.radio.scans);
}

void test_wifi_stays_without_clear_advantage() {
    for (const int best : {-71, static_cast<int>(WifiRadio::kNoSignal)}) {
        WeakWifi w;
        w.radio.best = best;
        runWifi(w.flow, 500, 60 * 60000, true);
        TEST_ASSERT_EQUAL(1, w.radio.attempts);
        TEST_ASSERT_LESS_OR_EQUAL(4, w.radio.scans);
        TEST_ASSERT_GREATER_THAN(1, w.radio.scans);
    }
    WeakWifi dips; // kurze Einbrüche zählen nicht
    for (uint32_t t = 500; t < 60 * 60000; t += 500) {
        dips.radio.level = t % 120000 < 60000 ? -80 : -60;
        dips.flow.tick(t, true);
    }
    TEST_ASSERT_EQUAL(0, dips.radio.scans);
}

void test_wifi_does_not_roam_while_busy_or_in_setup() {
    WeakWifi busy;
    runWifi(busy.flow, 500, 60 * 60000, false);
    TEST_ASSERT_EQUAL(0, busy.radio.scans);

    WeakWifi late; // während der Suche kommt ein langer Auftrag: das Ergebnis ist danach veraltet
    runWifi(late.flow, 500, kRoamAt, true);
    TEST_ASSERT_EQUAL(1, late.radio.scans);
    runWifi(late.flow, kRoamAt + 500, kRoamAt + 60000, false);
    runWifi(late.flow, kRoamAt + 60500, kRoamAt + 120000, true);
    TEST_ASSERT_EQUAL(1, late.radio.attempts);

    MockRadio radio;
    WifiFlow  flow(radio);
    flow.configure("Heim", "geheim123", false, 0);
    radio.up    = true;
    radio.level = -80;
    runWifi(flow, 500, WifiFlow::kCloseAfterMs - 500, true);
    TEST_ASSERT_TRUE(radio.apOpen);
    TEST_ASSERT_EQUAL(0, radio.scans);
}

void test_wifi_failed_switch_becomes_normal_reconnect() {
    WeakWifi w;
    runWifi(w.flow, 500, kRoamAt + 500, true);
    TEST_ASSERT_TRUE(w.flow.switching());
    runWifi(w.flow, kRoamAt + 1000, kRoamAt + 500 + WifiFlow::kSwitchMs, true);
    TEST_ASSERT_FALSE(w.flow.switching());
    TEST_ASSERT_TRUE(w.flow.phase() == WifiPhase::Connecting);
    runWifi(w.flow, kRoamAt + 11000, kRoamAt + 60000, true);
    TEST_ASSERT_GREATER_THAN(2, w.radio.attempts);
    w.radio.up = true;
    runWifi(w.flow, kRoamAt + 60500, kRoamAt + 61000, true);
    TEST_ASSERT_TRUE(w.flow.phase() == WifiPhase::Connected);
}

// --- Gateway ---

struct MemorySettings : SettingsStore {
    Settings value;
    Settings load() override {
        return value;
    }
    bool save(const Settings & next) override {
        value = next;
        return true;
    }
};

std::string entity(const char * name, const char * rest) {
    return std::string("\"") + name + "\":{\"fullname\":\"" + name + "\",\"readable\":true," + rest + "}";
}

/// RC310 mit zwei Heizkreisen, Kessel und Warmwasser
struct Plant {
    MockEmsEspRestServer gateway;
    MemorySettings       store;
    HeatingServiceImpl   service;
    uint32_t             now = 0;

    explicit Plant(core::WritePolicy policy = core::WritePolicy::Production, bool single = false, uint8_t circuit = 1)
        : service(gateway, store, policy, single) {
        snprintf(store.value.gatewayHost, sizeof(store.value.gatewayHost), "ems-esp.local");
        snprintf(store.value.gatewayKey, sizeof(store.value.gatewayKey), "test-key");
        store.value.circuit = circuit;

        std::string thermostat = "{" + entity("absent", R"("type":"boolean","writeable":true)") + "," + entity("errorcode", R"x("type":"string","value":"A11(3073)","writeable":false)x");
        for (const std::string hc : {"hc1", "hc2"}) {
            thermostat += "," + entity((hc + ".seltemp").c_str(), R"("type":"number","value":21.5,"min":5,"max":30,"uom":"°C","writeable":true)");
            thermostat += "," + entity((hc + ".currtemp").c_str(), R"("type":"number","value":20.3,"uom":"°C","writeable":false)");
            thermostat += "," + entity((hc + ".mode").c_str(), R"("type":"enum","enum":["Manuell","auto"],"value":"auto","writeable":true)");
            thermostat += "," + entity((hc + ".vacationmode").c_str(), R"("type":"boolean","value":false,"writeable":false)");
        }
        gateway.deviceEntities = {
            {"thermostat", thermostat + "}"},
            {"boiler", "{" + entity("heatingactive", R"("type":"boolean","value":"an","writeable":false)") + ","
                           + entity("outdoortemp", R"("type":"number","value":7.2,"writeable":false)") + ","
                           + entity("dhw.curtemp", R"("type":"number","value":53.5,"writeable":false)") + ","
                           + entity("dhw.onetime", R"("type":"boolean","value":false,"writeable":true)") + "}"}};
        gateway.values.erase("thermostat/hc1/seltemp"); // sonst verdeckt der einzelne Wert Grenzen und Schreibrecht
        gateway.values["thermostat/hc2/control"]    = "RC310";
    }
    void run(uint32_t ms, WifiPhase wifi = WifiPhase::Connected) {
        for (const uint32_t end = now + ms; now < end; now += 100) {
            service.tick(now, wifi);
        }
    }
    int find(const char * device, const char * name) {
        Item item;
        for (size_t i = 0; service.item(i, item); i++) {
            if (!strcmp(item.device, device) && !strcmp(item.name, name)) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

void test_gateway_home_values() {
    Plant plant;
    TEST_ASSERT_TRUE(plant.service.link() == Link::NotConfigured);
    plant.run(1000, WifiPhase::Connecting);
    TEST_ASSERT_TRUE(plant.service.link() == Link::WifiConnecting);
    TEST_ASSERT_EQUAL(0, plant.gateway.received.size());
    plant.run(3000);
    TEST_ASSERT_TRUE(plant.service.link() == Link::Online);

    const HomeValues home = plant.service.home();
    TEST_ASSERT_EQUAL_FLOAT(20.3f, home.room);
    TEST_ASSERT_EQUAL_FLOAT(21.5f, home.roomTarget);
    TEST_ASSERT_EQUAL_FLOAT(5, home.roomTargetMin);
    TEST_ASSERT_EQUAL_FLOAT(30, home.roomTargetMax);
    TEST_ASSERT_TRUE(home.roomTargetWritable);
    TEST_ASSERT_EQUAL_FLOAT(7.2f, home.outdoor);
    TEST_ASSERT_EQUAL_FLOAT(53.5f, home.hotWater);
    TEST_ASSERT_TRUE(std::isnan(home.humidity));
    TEST_ASSERT_EQUAL_STRING("auto", home.mode);
    TEST_ASSERT_EQUAL_STRING("A11(3073)", home.fault);
    TEST_ASSERT_TRUE(home.heating);

    core::SystemInfo system;
    TEST_ASSERT_TRUE(plant.service.system(system));
    TEST_ASSERT_TRUE(system.hasHeatingCircuit(2));
    plant.gateway.received.clear();
    plant.run(60000);
    TEST_ASSERT_LESS_THAN(20, plant.gateway.received.size());
    TEST_ASSERT_EQUAL(0, plant.gateway.postCount());
}

void test_gateway_without_boiler_or_thermostat() {
    for (const bool thermostat : {true, false}) {
        Plant plant;
        plant.gateway.deviceEntities.erase(plant.gateway.deviceEntities.begin() + (thermostat ? 1 : 0));
        plant.gateway.devices = thermostat ? R"({"type":"thermostat","name":"RC35","deviceID":"0x10","productID":86})"
                                           : R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123})";
        plant.service.openList(List::Info);
        plant.run(20000);
        TEST_ASSERT_TRUE(plant.service.link() == Link::Online);
        TEST_ASSERT_EQUAL(thermostat, !std::isnan(plant.service.home().roomTarget));
        TEST_ASSERT_EQUAL(thermostat, std::isnan(plant.service.home().outdoor));
        TEST_ASSERT_TRUE(plant.service.listState() == ListState::Ready);
    }
}

void test_gateway_errors_and_recovery() {
    Plant plant;
    plant.gateway.apiKey = "anderer";
    plant.run(1000);
    TEST_ASSERT_TRUE(plant.service.link() == Link::Unauthorized);

    // neuer Schlüssel gilt sofort, eingefügte Zeilenumbrüche stören nicht
    snprintf(plant.store.value.gatewayKey, sizeof(plant.store.value.gatewayKey), " anderer\r\n");
    plant.service.settingsChanged();
    plant.run(1000);
    TEST_ASSERT_TRUE(plant.service.link() == Link::Online);

    plant.gateway.offline = 1; // ein einzelner Aussetzer
    plant.run(30000);
    TEST_ASSERT_TRUE(plant.service.link() == Link::Online);

    plant.gateway.offline = -1;
    plant.run(30000);
    TEST_ASSERT_TRUE(plant.service.link() == Link::GatewayUnreachable);
    TEST_ASSERT_TRUE(std::isnan(plant.service.home().room)); // kein alter Wert als aktueller

    plant.gateway.offline = 0;
    plant.run(HeatingServiceImpl::kMaxRetryMs + 1000);
    TEST_ASSERT_TRUE(plant.service.link() == Link::Online);
    TEST_ASSERT_EQUAL_FLOAT(20.3f, plant.service.home().room);

    plant.gateway.oldFormat = true;
    plant.run(HeatingServiceImpl::kDiscoverMs + 1000);
    TEST_ASSERT_TRUE(plant.service.link() == Link::UnsupportedFirmware);
}

void test_gateway_host_never_carries_a_path() {
    struct {
        const char * entered;
        const char * used;
    } const cases[] = {{"http://192.168.1.5/", "192.168.1.5"},     {"192.168.1.5:8080", "192.168.1.5:8080"}, {" ems-esp.local ", "ems-esp.local"},
                       {"1.2.3.4/api/system/restart?x=", ""},       {"user@1.2.3.4", ""},                     {"1.2.3.4#", ""},
                       {"https://1.2.3.4", ""},                     {"", ""}};
    for (const auto & c : cases) {
        Plant plant;
        snprintf(plant.store.value.gatewayHost, sizeof(plant.store.value.gatewayHost), "%s", c.entered);
        plant.run(500);
        TEST_ASSERT_EQUAL_STRING(c.used, plant.service.gatewayHost());
        TEST_ASSERT_TRUE(plant.service.link() == (c.used[0] ? Link::Online : Link::NotConfigured));
    }
}

void test_list_circuit_hot_water_and_holiday() {
    Plant plant(core::WritePolicy::Production, true, 2);
    plant.service.openList(List::Circuit);
    TEST_ASSERT_TRUE(plant.service.listState() == ListState::Loading);
    plant.run(5000);
    TEST_ASSERT_TRUE(plant.service.listState() == ListState::Ready);
    TEST_ASSERT_EQUAL(4, plant.service.listSize());
    const int mode = plant.find("thermostat", "hc2.mode");
    TEST_ASSERT_GREATER_OR_EQUAL(0, mode);
    Item item;
    plant.service.item(static_cast<size_t>(mode), item);
    TEST_ASSERT_TRUE(item.writable && item.type == core::EntityType::Enum);
    TEST_ASSERT_EQUAL_STRING("auto", item.value);
    TEST_ASSERT_EQUAL(2, item.optionCount);
    char text[16];
    TEST_ASSERT_TRUE(plant.service.option(static_cast<size_t>(mode), 0, text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("Manuell", text);
    TEST_ASSERT_FALSE(plant.service.option(static_cast<size_t>(mode), 2, text, sizeof(text)));
    char small[4];
    TEST_ASSERT_FALSE(plant.service.option(static_cast<size_t>(mode), 0, small, sizeof(small)));

    const uint32_t revision = plant.service.listRevision();
    plant.run(HeatingServiceImpl::kListMs * 2);
    TEST_ASSERT_EQUAL(revision, plant.service.listRevision()); // unverändert: Oberfläche muss nichts neu zeichnen

    plant.service.openList(List::Holiday);
    TEST_ASSERT_EQUAL(0, plant.service.listSize());
    plant.run(5000);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("thermostat", "absent"));
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("thermostat", "hc2.vacationmode"));
    TEST_ASSERT_EQUAL(2, plant.service.listSize()); // nicht hc1

    plant.service.openList(List::HotWater);
    plant.run(5000);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("boiler", "dhw.onetime"));

    plant.service.openList(List::Info);
    plant.run(5000);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("boiler", "dhw.curtemp"));
    TEST_ASSERT_EQUAL(-1, plant.find("boiler", "dhw.onetime"));

    plant.service.openList(List::None);
    TEST_ASSERT_TRUE(plant.service.listState() == ListState::Empty);
    TEST_ASSERT_EQUAL(0, plant.service.listSize());
}

void test_write_reaches_gateway_once_and_is_read_back() {
    Plant plant;
    plant.gateway.values["thermostat/hc1/mode"] = "auto";
    plant.run(3000);
    TEST_ASSERT_TRUE(plant.service.write("thermostat", "hc1.mode", "Manuell"));
    TEST_ASSERT_FALSE(plant.service.write("thermostat", "hc1.mode", "auto")); // einer nach dem anderen
    TEST_ASSERT_TRUE(plant.service.writeState() == WriteState::Pending);
    plant.gateway.received.clear();
    plant.run(HeatingServiceImpl::kAfterWriteMs + 500);
    TEST_ASSERT_TRUE(plant.service.writeState() == WriteState::Done);
    TEST_ASSERT_EQUAL(1, plant.gateway.busWrites.size());
    TEST_ASSERT_EQUAL_STRING("thermostat/hc1/mode=Manuell", plant.gateway.busWrites[0].c_str());
    TEST_ASSERT_GREATER_THAN(1, plant.gateway.received.size());
}

void test_week_program_is_read_when_available() {
    Plant       plant;
    WeekProgram program;
    plant.run(20000);
    TEST_ASSERT_FALSE(plant.service.program(Program::Circuit, program)); // ältere Firmware oder anderer Regler
    TEST_ASSERT_TRUE(plant.service.link() == Link::Online);

    Plant       second(core::WritePolicy::TestEntitiesOnly);
    std::string days;
    for (const char * day : {"mo", "tu", "we", "th", "fr", "sa", "su"}) {
        days += std::string(days.empty() ? "" : ",") + "{\"day\":\"" + day + R"(","points":[{"no":0,"time":"05:30","minutes":330,"mode":"comfort"}],"empty":false})";
    }
    const std::string answer = R"({"hc":1,"rc300":true,"absolute":false,"complete":true,"days":[)" + days + "]}";
    second.gateway.entityLists["thermostat/hc1/switchprogram"] = answer;
    second.gateway.entityLists["thermostat/dhw/switchprogram"] = answer;
    second.run(20000);
    TEST_ASSERT_TRUE(second.service.program(Program::Circuit, program));
    TEST_ASSERT_EQUAL(330, program.days[6][0].minutes);
    TEST_ASSERT_FALSE(second.service.program(Program::HotWater, program));
    second.service.openList(List::HotWater);
    second.run(5000);
    TEST_ASSERT_TRUE(second.service.program(Program::HotWater, program));
    TEST_ASSERT_FALSE(second.service.program(Program::Circulation, program));
    TEST_ASSERT_EQUAL(0, second.gateway.postCount());
}

void test_changed_target_is_temporary_only_where_the_controller_can() {
    const auto run = [](const char * mode, const char * temporary, const char * product) {
        Plant         plant;
        std::string & all = plant.gateway.deviceEntities[0].second;
        all.pop_back();
        all += "," + entity("hc1.tempautotemp", (std::string(R"("type":"number","writeable":true,"value":)") + temporary).c_str()) + "}";
        const std::string old = R"("hc1.mode":{"fullname":"hc1.mode","readable":true,"type":"enum","enum":["Manuell","auto"],"value":"auto")";
        const size_t      at  = all.find(old);
        TEST_ASSERT_TRUE(at != std::string::npos);
        all.replace(at + old.size() - 6, 6, std::string("\"") + mode + "\"");
        plant.gateway.devices.replace(plant.gateway.devices.find("158"), 3, product);
        plant.run(5000);
        const HomeValues home = plant.service.home();
        return (home.untilNextPoint ? 1 : 0) + (home.overridden ? 2 : 0);
    };
    TEST_ASSERT_EQUAL(1, run("auto", "-1", "158"));
    TEST_ASSERT_EQUAL(3, run("auto", "22.5", "158"));
    TEST_ASSERT_EQUAL(1, run("auto", "0", "86")); // RC35
    TEST_ASSERT_EQUAL(0, run("Manuell", "-1", "158"));
    TEST_ASSERT_EQUAL(0, run("auto", "0", "67")); // RC30: ändert die Tagestemperatur
}

void test_boiler_heating_for_another_circuit() {
    const auto state = [](const char * flow, bool boiler = true) {
        Plant plant;
        if (flow) {
            std::string & all = plant.gateway.deviceEntities[0].second;
            all.pop_back();
            all += "," + entity("hc1.targetflowtemp", (std::string(R"("type":"number","writeable":false,"value":)") + flow).c_str()) + "}";
        }
        if (!boiler) {
            std::string & all = plant.gateway.deviceEntities[1].second;
            all.replace(all.find("\"an\""), 4, "\"aus\"");
        }
        plant.run(5000);
        TEST_ASSERT_EQUAL(boiler, plant.service.home().heating);
        return plant.service.home().circuitHeat;
    };
    TEST_ASSERT_TRUE(state("41") == CircuitHeat::Heating);
    TEST_ASSERT_TRUE(state("0") == CircuitHeat::Idle);
    TEST_ASSERT_TRUE(state("5") == CircuitHeat::Idle);
    TEST_ASSERT_TRUE(state("41", false) == CircuitHeat::Waiting);
    TEST_ASSERT_TRUE(state(nullptr) == CircuitHeat::Unknown);
}

void test_controller_reports_zero_while_temporary_target_is_set() {
    const auto target = [](const char * selected, const char * temporary) {
        Plant         plant;
        std::string & all = plant.gateway.deviceEntities[0].second;
        const size_t  at  = all.find("21.5"); // hc1.seltemp
        TEST_ASSERT_TRUE(at != std::string::npos);
        all.replace(at, 4, selected);
        all.pop_back();
        all += "," + entity("hc1.tempautotemp", (std::string(R"("type":"number","writeable":true,"value":)") + temporary).c_str()) + "}";
        plant.run(5000);
        return plant.service.home().roomTarget;
    };
    TEST_ASSERT_EQUAL_FLOAT(5.5f, target("0", "5.5")); // so am RC300 gesehen
    TEST_ASSERT_EQUAL_FLOAT(0, target("0", "-1"));     // aus
    TEST_ASSERT_EQUAL_FLOAT(16, target("16", "16"));
    TEST_ASSERT_EQUAL_FLOAT(15, target("15", "16")); // der Regler hat noch nicht übernommen oder rechnet anders
}

void test_temporary_target_can_be_ended_only_where_the_effect_is_known() {
    const auto end = [](const char * temporary, const char * min) {
        Plant         plant;
        std::string & all = plant.gateway.deviceEntities[0].second;
        all.pop_back();
        all += "," + entity("hc1.tempautotemp", (std::string(R"("type":"number","writeable":true,"max":30,"min":)") + min + R"(,"value":)" + temporary).c_str()) + "}";
        plant.run(8000);
        return plant.service.home().endTemporary;
    };
    TEST_ASSERT_EQUAL_FLOAT(-1, end("16.5", "-1")); // RC300
    TEST_ASSERT_TRUE(std::isnan(end("-1", "-1")));  // nichts aufzuheben
    TEST_ASSERT_TRUE(std::isnan(end("16.5", "0"))); // RC35
}

/// Zwei Heizkreise mit verschiedenen Werten und Solar, wie sie ein Display für die ganze Anlage sieht
void makeWholePlant(Plant & plant) {
    std::string &     all  = plant.gateway.deviceEntities[0].second;
    const std::string from = R"("hc2.seltemp":{"fullname":"hc2.seltemp","readable":true,"type":"number","value":21.5)";
    const size_t      at   = all.find(from);
    TEST_ASSERT_TRUE(at != std::string::npos);
    all.replace(at + from.size() - 4, 4, "18.5");
    plant.gateway.devices += R"(,{"type":"solar","name":"SM100","deviceID":"0x30","productID":163,"brand":"","version":"01.01","entities":3})";
    plant.gateway.deviceEntities.push_back({"solar", "{" + entity("collectortemp", R"("type":"number","value":61.5,"writeable":false)") + ","
                                                         + entity("solarpump", R"("type":"boolean","value":true,"writeable":false)") + ","
                                                         + entity("energytoday", R"("type":"number","value":1500,"writeable":false)") + "}"});
}

void test_large_display_reads_every_circuit_and_solar() {
    Plant plant;
    makeWholePlant(plant);
    plant.run(30000);
    TEST_ASSERT_EQUAL_FLOAT(21.5f, plant.service.circuit(1).roomTarget);
    TEST_ASSERT_EQUAL_FLOAT(18.5f, plant.service.circuit(2).roomTarget);
    TEST_ASSERT_TRUE(plant.service.circuit(2).roomTargetWritable);
    TEST_ASSERT_EQUAL_FLOAT(7.2f, plant.service.circuit(2).outdoor); // gilt für alle
    TEST_ASSERT_TRUE(std::isnan(plant.service.circuit(3).roomTarget)); // gibt es nicht
    TEST_ASSERT_TRUE(std::isnan(plant.service.circuit(0).roomTarget) || plant.service.circuit(0).roomTarget == 21.5f);
    TEST_ASSERT_TRUE(std::isnan(plant.service.circuit(200).roomTarget) || plant.service.circuit(200).roomTarget == 21.5f);
    const PlantValues values = plant.service.plant();
    TEST_ASSERT_TRUE(values.hasHotWater);
    TEST_ASSERT_TRUE(values.solarPump);
    TEST_ASSERT_EQUAL_FLOAT(61.5f, values.collector);
    TEST_ASSERT_EQUAL_FLOAT(1500.0f, values.solarToday);
}

void test_small_display_reads_only_its_circuit() {
    Plant plant(core::WritePolicy::Production, true, 2);
    makeWholePlant(plant);
    plant.run(30000);
    TEST_ASSERT_EQUAL_FLOAT(18.5f, plant.service.home().roomTarget);
    TEST_ASSERT_TRUE(std::isnan(plant.service.plant().collector));
    for (const auto & request : plant.gateway.received) {
        TEST_ASSERT_TRUE_MESSAGE(request.path.find("solar") == std::string::npos, request.path.c_str());
        // Wer in welchem Heizkreis misst, prüft die Erkennung überall. Das Zeitprogramm nur im eigenen.
        TEST_ASSERT_TRUE_MESSAGE(request.path.find("hc1/switchprogram") == std::string::npos, request.path.c_str());
    }
}

void test_large_display_week_program_per_circuit() {
    Plant      plant;
    const auto week = [](const char * hc, const char * minutes) {
        std::string days;
        for (const char * day : {"mo", "tu", "we", "th", "fr", "sa", "su"}) {
            days += std::string(days.empty() ? "" : ",") + "{\"day\":\"" + day + R"(","points":[{"no":0,"time":"05:30","minutes":)" + minutes
                    + R"(,"mode":"comfort"}],"empty":false})";
        }
        return std::string(R"({"hc":)") + hc + R"(,"rc300":true,"absolute":false,"complete":true,"days":[)" + days + "]}";
    };
    plant.gateway.entityLists["thermostat/hc1/switchprogram"] = week("1", "330");
    plant.gateway.entityLists["thermostat/hc2/switchprogram"] = week("2", "420");
    plant.run(60000);
    WeekProgram program;
    TEST_ASSERT_TRUE(plant.service.circuitProgram(1, program));
    TEST_ASSERT_EQUAL(330, program.days[0][0].minutes);
    TEST_ASSERT_TRUE(plant.service.circuitProgram(2, program));
    TEST_ASSERT_EQUAL(420, program.days[0][0].minutes);
    TEST_ASSERT_FALSE(plant.service.circuitProgram(3, program));
}

void test_large_display_lists() {
    Plant plant;
    makeWholePlant(plant);
    plant.run(3000);
    plant.service.openList(List::Circuit);
    plant.run(5000);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("thermostat", "hc1.mode"));
    TEST_ASSERT_EQUAL(-1, plant.find("thermostat", "hc2.mode"));
    plant.service.viewCircuit(2); // anderer Kreis, gleiche Liste: darf nicht die alte zeigen
    plant.service.openList(List::Circuit);
    TEST_ASSERT_EQUAL(-1, plant.find("thermostat", "hc1.mode"));
    plant.run(5000);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("thermostat", "hc2.mode"));
    TEST_ASSERT_EQUAL(-1, plant.find("thermostat", "hc1.mode"));

    plant.service.openList(List::Generator);
    plant.run(5000);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("boiler", "heatingactive"));
    TEST_ASSERT_EQUAL(-1, plant.find("boiler", "dhw.curtemp"));
    TEST_ASSERT_EQUAL(-1, plant.find("solar", "collectortemp"));

    plant.service.openList(List::Solar);
    plant.run(5000);
    TEST_ASSERT_EQUAL(3, plant.service.listSize());

    plant.service.openList(List::System);
    plant.run(5000);
    TEST_ASSERT_TRUE(plant.service.listState() == ListState::Ready);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("thermostat", "errorcode"));
    TEST_ASSERT_EQUAL(-1, plant.find("thermostat", "absent")); // steht unter Urlaub
    TEST_ASSERT_EQUAL(-1, plant.find("thermostat", "hc1.mode"));
}

void test_refreshing_a_list_spares_the_gateway() {
    Plant       plant;
    std::string second = "{";
    for (int i = 0; i < 40; i++) { // "entities" liefert nur das erste Gerät je Typ, dieses hier fehlt dort
        const std::string name = "raum" + std::to_string(i);
        second += (i ? "," : "") + entity(name.c_str(), R"("type":"number","value":20.5,"uom":"°C","writeable":false)");
    }
    plant.gateway.deviceEntities.push_back({"thermostat", second + "}"});
    plant.run(3000);
    plant.service.openList(List::Info);
    plant.run(20000);
    TEST_ASSERT_GREATER_OR_EQUAL(0, plant.find("thermostat", "raum39"));
    const size_t   size     = plant.service.listSize();
    const uint32_t revision = plant.service.listRevision();

    plant.gateway.received.clear();
    plant.run(60000);
    TEST_ASSERT_LESS_THAN(40, plant.gateway.received.size());
    TEST_ASSERT_EQUAL(size, plant.service.listSize());
    TEST_ASSERT_EQUAL(revision, plant.service.listRevision());

    std::string &     text = plant.gateway.deviceEntities.back().second;
    const std::string old  = "\"value\":20.5";
    text.replace(text.rfind(old), old.size(), "\"value\":18.75");
    plant.run(HeatingServiceImpl::kListMs + 5000);
    Item item;
    TEST_ASSERT_TRUE(plant.service.item(static_cast<size_t>(plant.find("thermostat", "raum39")), item));
    TEST_ASSERT_EQUAL_STRING("18.75", item.value);
    TEST_ASSERT_EQUAL_STRING("°C", item.unit);
    TEST_ASSERT_EQUAL(size, plant.service.listSize());
}

void test_huge_or_nested_answer_is_an_error() {
    for (const std::string & answer : {R"({"system":{"version":")" + std::string(300000, 'x') + "\"}}", std::string(5000, '['), "{" + std::string(300000, ' ') + "}"}) {
        Plant plant;
        plant.gateway.rawInfo = answer;
        plant.run(3000);
        TEST_ASSERT_TRUE(plant.service.link() == Link::GatewayUnreachable);
        plant.gateway.rawInfo.clear();
        plant.run(HeatingServiceImpl::kMaxRetryMs + 1000);
        TEST_ASSERT_TRUE(plant.service.link() == Link::Online);
    }
}

void test_clock_only_from_synchronized_gateway() {
    for (const bool synchronized : {true, false}) {
        Plant plant;
        plant.gateway.ntp = std::string("\"NTPStatus\":\"") + (synchronized ? "connected" : "disconnected") + "\",\"timestamp\":1800000000";
        plant.run(3000);
        TEST_ASSERT_TRUE(plant.service.link() == Link::Online);
        TEST_ASSERT_EQUAL_UINT32(synchronized ? 1800000000U : 0U, plant.service.gatewayClock());
    }
}

void test_time_server_of_the_gateway() {
    Plant plant;
    plant.run(3000);
    TEST_ASSERT_EQUAL_STRING("", plant.service.gatewayTimeServer()); // Abschnitt "ntp" fehlt

    plant.gateway.ntp = R"("enabled":true,"server":"fritz.box")";
    plant.run(HeatingServiceImpl::kDiscoverMs + 1000);
    TEST_ASSERT_EQUAL_STRING("fritz.box", plant.service.gatewayTimeServer());

    plant.gateway.offline = -1; // ohne Verbindung bleibt er bekannt
    plant.run(HeatingServiceImpl::kDiscoverMs + 1000);
    TEST_ASSERT_EQUAL_STRING("fritz.box", plant.service.gatewayTimeServer());
    plant.gateway.offline = 0;

    plant.gateway.ntp = R"("enabled":false,"server":"fritz.box")";
    plant.run(HeatingServiceImpl::kDiscoverMs + 1000);
    TEST_ASSERT_EQUAL_STRING("", plant.service.gatewayTimeServer());
}

void test_choice_of_time_servers() {
    const auto check = [](const char * own, const char * gateway, const char * first, const char * second) {
        const app::TimeServers servers = app::chooseTimeServers(own, gateway);
        TEST_ASSERT_EQUAL_STRING(first, servers.first);
        TEST_ASSERT_EQUAL_STRING(second, servers.second);
    };
    check("", "", "pool.ntp.org", "");
    check("", "pool.ntp.org", "pool.ntp.org", "");
    check("", "time.google.com", "time.google.com", "pool.ntp.org");
    check("", "http://x/", "pool.ntp.org", ""); // unbrauchbarer Eintrag im Gateway
    check("192.0.2.1", "time.google.com", "192.0.2.1", ""); // der eigene gilt allein

    TEST_ASSERT_FALSE(app::validTimeServer(""));
    TEST_ASSERT_FALSE(app::validTimeServer("a b"));
    TEST_ASSERT_FALSE(app::validTimeServer("host:123"));
    TEST_ASSERT_TRUE(app::validTimeServer(std::string(63, 'a').c_str()));
    TEST_ASSERT_FALSE(app::validTimeServer(std::string(64, 'a').c_str()));
}

void test_write_is_blocked_in_safe_mode() {
    Plant plant(core::WritePolicy::TestEntitiesOnly);
    plant.run(3000);
    plant.gateway.received.clear();
    TEST_ASSERT_TRUE(plant.service.write("thermostat", "hc1.seltemp", 22.0f));
    plant.run(500);
    TEST_ASSERT_TRUE(plant.service.writeState() == WriteState::Failed);
    TEST_ASSERT_TRUE(plant.service.writeResult() == ApiStatus::BlockedBySafetyGuard);
    TEST_ASSERT_EQUAL(0, plant.gateway.postCount());
    TEST_ASSERT_TRUE(plant.service.link() == Link::Online);

    TEST_ASSERT_TRUE(plant.service.write("custom", "test_ram", 5.0f));
    plant.run(500);
    TEST_ASSERT_TRUE(plant.service.writeState() == WriteState::Done);
    TEST_ASSERT_EQUAL(0, plant.gateway.busWrites.size());
}

void test_write_is_never_caught_up_later() {
    Plant plant;
    plant.gateway.values["thermostat/hc1/mode"] = "auto";
    TEST_ASSERT_TRUE(plant.service.write("thermostat", "hc1.mode", "Manuell")); // noch nicht verbunden
    TEST_ASSERT_TRUE(plant.service.writeState() == WriteState::Failed);
    plant.run(3000);
    TEST_ASSERT_TRUE(plant.service.write("thermostat", "hc1.mode", "Manuell"));
    plant.run(500, WifiPhase::Connecting); // WLAN fällt vor dem Senden aus
    TEST_ASSERT_TRUE(plant.service.writeState() == WriteState::Failed);
    TEST_ASSERT_TRUE(plant.service.writeResult() == ApiStatus::TransportError);
    plant.run(20000);
    TEST_ASSERT_EQUAL(0, plant.gateway.postCount());
}

struct CountingJob : GatewayJob {
    int  runs     = 0;
    int  releases = 0;
    bool finished = true;
    void run(core::EmsEspRestClient &, uint32_t) override {
        runs++;
    }
    bool release(core::EmsEspRestClient &, uint32_t) override {
        releases++;
        return finished;
    }
};

void test_circuit_change_waits_for_jobs() {
    Plant       plant(core::WritePolicy::Production, true, 1);
    CountingJob job;
    TEST_ASSERT_TRUE(plant.service.addJob(job));
    plant.gateway.values["thermostat/hc1/mode"] = "auto";
    plant.gateway.values["thermostat/hc2/mode"] = "auto";
    plant.run(10000);
    TEST_ASSERT_INT_WITHIN(2, 10, job.runs);
    TEST_ASSERT_EQUAL(0, job.releases);

    job.finished              = false;
    plant.store.value.circuit = 2;
    plant.service.settingsChanged();
    plant.run(200);
    const int runs = job.runs;
    plant.run(120000);
    TEST_ASSERT_INT_WITHIN(5, 120, job.releases);
    TEST_ASSERT_EQUAL(runs, job.runs);
    TEST_ASSERT_TRUE(plant.service.write("thermostat", "hc2.mode", "Manuell"));
    plant.run(500);
    TEST_ASSERT_TRUE(plant.service.writeResult() == ApiStatus::OutsideCircuit);

    job.finished = true;
    plant.run(3000);
    TEST_ASSERT_GREATER_THAN(runs, job.runs);
    TEST_ASSERT_TRUE(plant.service.write("thermostat", "hc2.mode", "Manuell"));
    plant.run(500);
    TEST_ASSERT_TRUE(plant.service.writeState() == WriteState::Done);
    TEST_ASSERT_TRUE(plant.service.write("thermostat", "hc1.mode", "Manuell"));
    plant.run(500);
    TEST_ASSERT_TRUE(plant.service.writeResult() == ApiStatus::OutsideCircuit);
}

void test_gateway_change_does_not_wait_forever() {
    Plant       plant;
    CountingJob job;
    job.finished = false;
    plant.service.addJob(job);
    plant.run(2000);
    snprintf(plant.store.value.gatewayHost, sizeof(plant.store.value.gatewayHost), "10.0.0.9");
    plant.service.settingsChanged();
    plant.run(HeatingServiceImpl::kReleaseMs - 2000);
    TEST_ASSERT_EQUAL_STRING("ems-esp.local", plant.service.gatewayHost());
    plant.run(4000);
    TEST_ASSERT_EQUAL_STRING("10.0.0.9", plant.service.gatewayHost());
    TEST_ASSERT_TRUE(plant.service.link() == Link::Online);
}

void test_small_display_does_not_guess_the_circuit() {
    Plant several(core::WritePolicy::Production, true, 0);
    several.gateway.values["thermostat/hc1/mode"] = "auto";
    several.run(3000);
    TEST_ASSERT_TRUE(std::isnan(several.service.home().roomTarget));
    several.service.write("thermostat", "hc1.mode", "Manuell");
    several.run(500);
    TEST_ASSERT_TRUE(several.service.writeResult() == ApiStatus::OutsideCircuit);

    Plant one(core::WritePolicy::Production, true, 0);
    one.gateway.deviceEntities = {{"thermostat", "{" + entity("hc3.seltemp", R"("type":"number","value":19,"writeable":true)") + "}"}};
    one.run(3000);
    TEST_ASSERT_EQUAL_FLOAT(19, one.service.home().roomTarget);
}

void test_local_time_follows_timezone() {
    Plant              plant;
    const char *       before = getenv("TZ");
    const std::string  saved  = before ? before : "";
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    const time_t   utc = time(nullptr);
    struct tm      local;
    localtime_r(&utc, &local);
    const uint32_t got = plant.service.localTime();
    if (utc >= 1767225600) {
        TEST_ASSERT_UINT32_WITHIN(2, static_cast<uint32_t>(utc + local.tm_gmtoff), got);
    } else {
        TEST_ASSERT_EQUAL(0, got);
    }
    before ? setenv("TZ", saved.c_str(), 1) : unsetenv("TZ");
    tzset();
}

} // namespace

void run_connection_tests() {
    RUN_TEST(test_wifi_without_credentials_opens_access_point);
    RUN_TEST(test_wifi_setup_keeps_access_point_until_page_showed_address);
    RUN_TEST(test_wifi_typo_does_not_lock_out);
    RUN_TEST(test_wifi_loss_reconnects_and_opens_access_point_late);
    RUN_TEST(test_wifi_scan_waits_for_running_attempt);
    RUN_TEST(test_wifi_roams_to_much_stronger_sender);
    RUN_TEST(test_wifi_stays_without_clear_advantage);
    RUN_TEST(test_wifi_does_not_roam_while_busy_or_in_setup);
    RUN_TEST(test_wifi_failed_switch_becomes_normal_reconnect);
    RUN_TEST(test_gateway_home_values);
    RUN_TEST(test_gateway_without_boiler_or_thermostat);
    RUN_TEST(test_gateway_errors_and_recovery);
    RUN_TEST(test_gateway_host_never_carries_a_path);
    RUN_TEST(test_list_circuit_hot_water_and_holiday);
    RUN_TEST(test_large_display_reads_every_circuit_and_solar);
    RUN_TEST(test_small_display_reads_only_its_circuit);
    RUN_TEST(test_large_display_week_program_per_circuit);
    RUN_TEST(test_large_display_lists);
    RUN_TEST(test_refreshing_a_list_spares_the_gateway);
    RUN_TEST(test_huge_or_nested_answer_is_an_error);
    RUN_TEST(test_clock_only_from_synchronized_gateway);
    RUN_TEST(test_time_server_of_the_gateway);
    RUN_TEST(test_choice_of_time_servers);
    RUN_TEST(test_write_reaches_gateway_once_and_is_read_back);
    RUN_TEST(test_week_program_is_read_when_available);
    RUN_TEST(test_changed_target_is_temporary_only_where_the_controller_can);
    RUN_TEST(test_temporary_target_can_be_ended_only_where_the_effect_is_known);
    RUN_TEST(test_boiler_heating_for_another_circuit);
    RUN_TEST(test_controller_reports_zero_while_temporary_target_is_set);
    RUN_TEST(test_write_is_blocked_in_safe_mode);
    RUN_TEST(test_write_is_never_caught_up_later);
    RUN_TEST(test_circuit_change_waits_for_jobs);
    RUN_TEST(test_gateway_change_does_not_wait_forever);
    RUN_TEST(test_small_display_does_not_guess_the_circuit);
    RUN_TEST(test_local_time_follows_timezone);
}
