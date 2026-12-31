// REST-Client, Anlagenerkennung, Sensor und Fernthermostat gegen das simulierte Gateway
#include <unity.h>

#include <cstring>
#include <string>

#include "EntityCatalog.h"
#include "MockEmsEspRestServer.h"
#include "MockSensor.h"
#include "RemoteThermostatController.h"

using namespace core;

namespace {

struct MemoryStore : RemoteSessionStore {
    RemoteSession saved;
    bool          works = true;

    bool save(const RemoteSession & session) override {
        if (works) {
            saved = session;
        }
        return works;
    }
    void clear() override {
        saved = RemoteSession{};
    }
};

/// Alles für einen Fernthermostat-Test. Die Produktiv-Regel ist nur möglich, weil das Gateway simuliert ist.
struct Rig {
    MockEmsEspRestServer      gateway;
    EmsEspRestClient          client{gateway, "test-key", WritePolicy::Production};
    MockSensor                sensor;
    SensorManager             sensors{sensor};
    MemoryStore               store;
    RemoteThermostatController remote{client, sensors, store};

    explicit Rig(float temperature = 21.5f, float humidity = NAN) {
        sensor.reading = {temperature, humidity};
        sensors.update(0);
    }
    void tick(uint32_t now) {
        sensors.update(now);
        remote.tick(now);
    }
};

using State = RemoteThermostatController::State;

void assertWrites(const Rig & rig, std::initializer_list<const char *> expected) {
    TEST_ASSERT_EQUAL(expected.size(), rig.gateway.busWrites.size());
    size_t i = 0;
    for (const char * write : expected) {
        TEST_ASSERT_EQUAL_STRING(write, rig.gateway.busWrites[i++].c_str());
    }
}

std::string names(const RemoteOptions & options) {
    std::string out;
    for (uint8_t i = 0; i < options.count; i++) {
        out += (i ? "," : "") + std::string(options.profiles[i]->name);
    }
    return out;
}

// ---- REST-Client ----

void test_status_codes() {
    MockEmsEspRestServer gateway;
    char                 text[16];
    EmsEspRestClient     wrongKey(gateway, "falsch");
    TEST_ASSERT_TRUE(wrongKey.readText("/api/custom/test_ram/value", text, sizeof(text)) == ApiStatus::Unauthorized);

    EmsEspRestClient client(gateway, "test-key");
    TEST_ASSERT_TRUE(client.readText("/api/custom/test_ram/value", text, sizeof(text)) == ApiStatus::Ok);
    TEST_ASSERT_EQUAL_STRING("0", text);
    TEST_ASSERT_TRUE(client.readText("/api/thermostat/hc2/seltemp/value", text, sizeof(text)) == ApiStatus::NotFound);
    gateway.values["custom/test_ram"] = "0123456789012345"; // ein Zeichen zu lang
    TEST_ASSERT_TRUE(client.readText("/api/custom/test_ram/value", text, sizeof(text)) == ApiStatus::ParseError);
    TEST_ASSERT_EQUAL_STRING("", text);
    gateway.forcedStatus = 429;
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 1) == ApiStatus::TooManyWrites);
    gateway.forcedStatus = 307; // Weiterleitung wird nicht verfolgt
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 1) == ApiStatus::Rejected);
    gateway.offline = -1;
    TEST_ASSERT_TRUE(client.readText("/api/custom/test_ram/value", text, sizeof(text)) == ApiStatus::TransportError);
}

void test_json_filter_keeps_only_requested_fields() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    JsonDocument         filter, doc;
    filter["system"]["version"] = true;
    TEST_ASSERT_TRUE(client.readJson("/api/system/info", filter, doc) == ApiStatus::Ok);
    std::string json;
    serializeJson(doc, json);
    TEST_ASSERT_EQUAL_STRING(R"({"system":{"version":"3.10.0"}})", json.c_str());
}

// ---- Anlagenerkennung ----

void test_discovery() {
    MockEmsEspRestServer gateway;
    gateway.values["thermostat/hc3/seltemp"] = "19";
    EmsEspRestClient client(gateway, "test-key");
    SystemInfo       system;
    TEST_ASSERT_TRUE(discoverSystem(client, system) == ApiStatus::Ok);
    TEST_ASSERT_EQUAL_STRING("3.10.0", system.version);
    TEST_ASSERT_EQUAL(2, system.deviceCount);
    TEST_ASSERT_TRUE(system.hasDevice("boiler"));
    TEST_ASSERT_FALSE(system.hasDevice("solar"));
    TEST_ASSERT_EQUAL_STRING("RC310", system.master.name);
    TEST_ASSERT_EQUAL(158, system.master.productId);
    TEST_ASSERT_EQUAL_HEX8(0b101, system.heatingCircuits);
    TEST_ASSERT_FALSE(system.hasHeatingCircuit(0));
    TEST_ASSERT_TRUE(system.writable);
    TEST_ASSERT_EQUAL(0, gateway.postCount());
}

void test_discovery_fails_safe() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    SystemInfo           system;
    gateway.settings = R"("x":1)"; // Nur-Lese-Angabe fehlt
    TEST_ASSERT_TRUE(discoverSystem(client, system) == ApiStatus::Ok);
    TEST_ASSERT_FALSE(system.writable);
    gateway.devices = "{kaputt";
    TEST_ASSERT_TRUE(discoverSystem(client, system) == ApiStatus::ParseError);
    gateway.devices = "";
    TEST_ASSERT_TRUE(discoverSystem(client, system) == ApiStatus::Ok);
    TEST_ASSERT_FALSE(system.hasMasterThermostat());
}

std::string device(const char * type, const char * id) {
    return std::string(R"({"type":")") + type + R"(","name":"x","productID":1,"deviceID":")" + id + R"("},)";
}

// Verschiedene Anlagen: Geräteliste, vorhandene Heizkreise, erwarteter Hauptregler und Raumgeräte
void test_discovery_of_different_systems() {
    std::string cascade;
    for (int i = 0; i < 20; i++) {
        cascade += device("mixer", "0x20");
    }
    const struct {
        const char * what;
        std::string  devices;
        const char * circuits; // Ziffern der Heizkreise
        uint8_t      master;
        uint8_t      circuitBits;
        uint8_t      remoteBits;
    } cases[] = {
        {"nur Kessel", device("boiler", "0x08"), "", 0, 0, 0},
        {"Wärmepumpe ohne Kessel", device("heatpump", "0x38") + device("thermostat", "0x10"), "1", 0x10, 0b1, 0},
        {"acht Heizkreise", device("thermostat", "0x10"), "12345678", 0x10, 0xFF, 0},
        {"nur hc2", device("thermostat", "0x10"), "2", 0x10, 0b10, 0},
        {"alter RC20 als Regler", device("thermostat", "0x17"), "1", 0x17, 0b1, 0},
        {"einzelnes Raumgerät", device("thermostat", "0x18"), "1", 0x18, 0b1, 0b1},
        {"Raumgerät vor dem Regler gelistet", device("thermostat", "0x18") + device("thermostat", "0x10"), "12", 0x10, 0b11, 0b1},
        {"Raumgeräte beider Generationen", device("thermostat", "0x10") + device("thermostat", "0x19") + device("thermostat", "0x3A"), "123", 0x10, 0b111, 0b110},
        {"große Anlage, Regler am Ende der Liste", cascade + device("thermostat", "0x10") + device("thermostat", "0x38"), "1", 0x10, 0b1, 0b1},
    };
    for (const auto & c : cases) {
        MockEmsEspRestServer gateway;
        gateway.values.clear();
        gateway.devices = c.devices.substr(0, c.devices.size() - 1);
        for (const char * hc = c.circuits; *hc; hc++) {
            gateway.values[std::string("thermostat/hc") + *hc + "/seltemp"] = "20";
        }
        EmsEspRestClient client(gateway, "test-key");
        SystemInfo       system;
        TEST_ASSERT_TRUE_MESSAGE(discoverSystem(client, system) == ApiStatus::Ok, c.what);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c.master, system.master.deviceId, c.what);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c.circuitBits, system.heatingCircuits, c.what);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(c.remoteBits, system.physicalRemotes, c.what);
    }
}

void test_old_firmware_is_recognised() {
    Rig rig;
    rig.gateway.oldFormat = true;
    SystemInfo system;
    TEST_ASSERT_TRUE(discoverSystem(rig.client, system) == ApiStatus::UnsupportedFirmware);
    TEST_ASSERT_TRUE(rig.remote.options(1, 0).result == RemoteResult::UnsupportedFirmware);
}

// Vor 3.10 ist remotetemp nicht lesbar. Der Ablauf funktioniert, die Oberfläche erfährt aber von der Lücke.
void test_firmware_without_readable_remotetemp() {
    Rig rig;
    TEST_ASSERT_FALSE(rig.remote.options(1, 0).otherSourceUnknown);
    rig.gateway.remotetempReadable = false;
    const RemoteOptions options = rig.remote.options(1, 0);
    TEST_ASSERT_TRUE(options.result == RemoteResult::Ok);
    TEST_ASSERT_TRUE(options.otherSourceUnknown);
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC100", 0) == RemoteResult::Ok);
    rig.remote.stop(1000);
    assertWrites(rig, {"thermostat/hc1/control=RC100", "thermostat/hc1/remotetemp=21.5", "thermostat/hc1/remotetemp=-1", "thermostat/hc1/control=RC310"});
}

// ---- Alle Einstellungen ----

// Aufbau wie EMSdevice::get_value_json, Entitäten eines RC35 und eines Warmwasserkreises
const char * const kRc35Entities = R"({
 "hc1.seltemp":{"name":"seltemp","fullname":"HK1 Raumsolltemperatur","circuit":"hc1","value":20.5,"type":"number","min":0,"max":30,"uom":"°C","readable":true,"writeable":true,"visible":true},
 "hc1.currtemp":{"name":"currtemp","fullname":"HK1 Raumtemperatur","value":21,"type":"number","uom":"°C","readable":true,"writeable":false,"visible":true},
 "hc2.holidays":{"name":"holidays","fullname":"HK2 Feiertage","value":"01.01.2026-02.01.2026","type":"string","readable":true,"writeable":true,"visible":true},
 "hc2.vacreducemode":{"name":"vacreducemode","value":"reduce","type":"enum","enum":["nofrost","reduce","room","outdoor"],"readable":true,"writeable":true},
 "dhw.vacations":{"name":"vacations","type":"string","readable":true,"writeable":true},
 "hc1.remotehum":{"name":"remotehum","type":"number","min":-1,"max":101,"uom":"%","readable":false,"writeable":true}})";

struct Collected {
    std::vector<EntityInfo> all;
    size_t                  options = 0;

    static void add(const EntityInfo & entity, void * self) {
        auto * c = static_cast<Collected *>(self);
        c->options += entity.options.size();
        c->all.push_back(entity);
        c->all.back().options = JsonArrayConst(); // gilt nach dem Aufruf nicht mehr
    }
    size_t count(const char * name) const {
        size_t n = 0;
        for (const auto & entity : all) {
            n += !strcmp(entity.name, name);
        }
        return n;
    }
    const EntityInfo & get(const char * name) const {
        for (const auto & entity : all) {
            if (!strcmp(entity.name, name)) {
                return entity;
            }
        }
        TEST_FAIL_MESSAGE(name);
        return all.front();
    }
};

void test_catalog_reports_everything_the_gateway_offers() {
    Rig       rig;
    Collected found;
    rig.gateway.deviceEntities = {{"thermostat", kRc35Entities}};
    TEST_ASSERT_TRUE(readEntities(rig.client, "thermostat", Collected::add, &found) == ApiStatus::Ok);
    TEST_ASSERT_EQUAL(6, found.all.size());

    const EntityInfo & seltemp = found.all[0];
    TEST_ASSERT_EQUAL_STRING("hc1.seltemp", seltemp.name);
    TEST_ASSERT_EQUAL_STRING("HK1 Raumsolltemperatur", seltemp.label);
    TEST_ASSERT_EQUAL_STRING("20.5", seltemp.value);
    TEST_ASSERT_EQUAL_STRING("°C", seltemp.unit);
    TEST_ASSERT_TRUE(seltemp.type == EntityType::Number && seltemp.writable && seltemp.hasRange);
    TEST_ASSERT_EQUAL_FLOAT(30, seltemp.max);

    TEST_ASSERT_FALSE(found.get("hc1.currtemp").writable);
    TEST_ASSERT_FALSE(found.get("hc1.currtemp").hasRange);
    TEST_ASSERT_TRUE(found.get("hc2.holidays").type == EntityType::Text && found.get("hc2.holidays").writable);
    TEST_ASSERT_EQUAL_STRING("01.01.2026-02.01.2026", found.get("hc2.holidays").value);
    TEST_ASSERT_TRUE(found.get("hc2.vacreducemode").type == EntityType::Enum);
    TEST_ASSERT_EQUAL(4, found.options);
    TEST_ASSERT_EQUAL_STRING("", found.get("dhw.vacations").value);
    TEST_ASSERT_TRUE(found.get("dhw.vacations").writable);
    TEST_ASSERT_FALSE(found.get("hc1.remotehum").readable);
}

void test_catalog_handles_empty_and_broken_answers() {
    const struct {
        const char * json;
        ApiStatus    expected;
    } cases[] = {{"{}", ApiStatus::Ok},
                 {" { } ", ApiStatus::Ok},
                 {"", ApiStatus::ParseError},
                 {"[]", ApiStatus::ParseError},
                 {R"({"a":{"value":1})", ApiStatus::ParseError},
                 {R"({"a":{"value":1},})", ApiStatus::ParseError},
                 {R"({"a":5})", ApiStatus::ParseError},
                 {R"({"a)", ApiStatus::ParseError},
                 {R"({"a":{"value":)", ApiStatus::ParseError},
                 {R"({"ein_viel_zu_langer_name_fuer_eine_entitaet_im_gateway":{}})", ApiStatus::ParseError}};
    for (const auto & c : cases) {
        Rig       rig;
        Collected found;
        rig.gateway.entityLists["boiler/values"]   = "{}";
        rig.gateway.entityLists["boiler/entities"] = c.json;
        TEST_ASSERT_TRUE_MESSAGE(readEntities(rig.client, "boiler", Collected::add, &found) == c.expected, c.json);
    }
}

// Beispielanlage: Kessel, RC300, RC200 in HK1 und HK3, HK2 führt der RC300 selbst, drei Mischer.
// Die Texte der Auswahlwerte kommen in der Sprache des Gateways.
void buildRc300Plant(MockEmsEspRestServer & gateway, bool remoteFirst) {
    gateway.devices = device("boiler", "0x08") + device("thermostat", "0x10") + device("thermostat", "0x38") + device("thermostat", "0x3A")
                      + device("mixer", "0x20") + device("mixer", "0x21") + device("mixer", "0x22");
    gateway.devices.pop_back();
    std::string master = R"({"absent":{"fullname":"Abwesend","type":"boolean","readable":true,"writeable":true})";
    for (const char * hc : {"hc1", "hc2", "hc3"}) {
        const std::string control = strcmp(hc, "hc2") ? "RC200" : "RC310";
        const std::string prefix  = std::string(",\"") + hc;
        master += prefix + R"(.seltemp":{"value":21,"type":"number","min":5,"max":30,"uom":"°C","readable":true,"writeable":true})";
        master += prefix + R"(.mode":{"value":"Manuell","type":"enum","enum":["Manuell","auto"],"readable":true,"writeable":true})";
        master += prefix + R"(.vacationmode":{"value":false,"type":"boolean","readable":true,"writeable":false})";
        const std::string path                = std::string("thermostat/") + hc;
        gateway.values[path + "/seltemp"]    = "21";
        gateway.values[path + "/control"]    = control;
        gateway.values[path + "/remotetemp"] = strcmp(hc, "hc2") ? "20.5" : "-1";
        gateway.values[path + "/currtemp"]   = strcmp(hc, "hc2") ? "20.5" : "21.4"; // HK2 misst der RC300
    }
    const auto remote = [](const char * hc) {
        return std::pair<std::string, std::string>("thermostat", std::string("{\"") + hc + R"(.currtemp":{"value":20.5,"type":"number","readable":true,"writeable":false}})");
    };
    gateway.deviceEntities = {{"thermostat", master + "}"}, remote("hc1"), remote("hc3")};
    if (remoteFirst) { // die Reihenfolge hängt davon ab, was das Gateway zuerst erkannt hat
        std::swap(gateway.deviceEntities[0], gateway.deviceEntities[1]);
    }
    for (const char * hc : {"hc1", "hc2", "hc3"}) {
        gateway.deviceEntities.push_back({"mixer", std::string("{\"") + hc + R"(.flowtemphc":{"value":35,"type":"number","uom":"°C","readable":true,"writeable":false}})"});
    }
}

void test_plant_catalog_finds_all_devices_of_one_type() {
    for (const bool remoteFirst : {false, true}) {
        Rig rig;
        buildRc300Plant(rig.gateway, remoteFirst);
        Collected mixers;
        TEST_ASSERT_TRUE(readEntities(rig.client, "mixer", Collected::add, &mixers) == ApiStatus::Ok);
        TEST_ASSERT_EQUAL(3, mixers.all.size());
        TEST_ASSERT_EQUAL_STRING("35", mixers.get("hc3.flowtemphc").value);

        Collected thermostat;
        TEST_ASSERT_TRUE(readEntities(rig.client, "thermostat", Collected::add, &thermostat) == ApiStatus::Ok);
        for (const char * name : {"hc1.seltemp", "hc2.seltemp", "hc3.seltemp", "hc1.mode", "hc3.mode", "hc1.currtemp", "hc3.currtemp"}) {
            TEST_ASSERT_EQUAL_MESSAGE(1, thermostat.count(name), name); // vollständig und nichts doppelt
        }
        const EntityInfo & seltemp = thermostat.get("hc1.seltemp");
        TEST_ASSERT_TRUE(seltemp.writable && seltemp.hasRange);
        TEST_ASSERT_EQUAL_FLOAT(30, seltemp.max);
        TEST_ASSERT_EQUAL_STRING("Manuell", thermostat.get("hc1.mode").value);
        TEST_ASSERT_TRUE(thermostat.get("hc1.mode").type == EntityType::Enum);
        TEST_ASSERT_FALSE(thermostat.get("hc1.vacationmode").writable);
        TEST_ASSERT_EQUAL(6, thermostat.options);
        TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
    }
}

void test_plant_setting_without_value_can_be_changed() {
    Rig rig;
    buildRc300Plant(rig.gateway, false);
    Collected found;
    TEST_ASSERT_TRUE(readEntities(rig.client, "thermostat", Collected::add, &found) == ApiStatus::Ok);
    const EntityInfo & absent = found.get("absent");
    TEST_ASSERT_EQUAL_STRING("", absent.value);
    TEST_ASSERT_TRUE(absent.writable && absent.type == EntityType::Boolean);

    char path[48];
    char text[8];
    TEST_ASSERT_TRUE(entityPath("thermostat", absent.name, path, sizeof(path)));
    TEST_ASSERT_TRUE(rig.client.readText("/api/thermostat/absent/value", text, sizeof(text)) != ApiStatus::Ok);
    TEST_ASSERT_EQUAL_STRING("", text);
    rig.gateway.values["thermostat/absent"] = "";
    TEST_ASSERT_TRUE(rig.client.writeText(path, "on") == ApiStatus::Ok);
}

void test_plant_circuit_without_any_value_is_listed() {
    Rig rig;
    rig.gateway.deviceEntities = {{"boiler", R"({"dhw.onetime":{"type":"boolean","readable":true,"writeable":true}})"}};
    Collected found;
    TEST_ASSERT_TRUE(readEntities(rig.client, "boiler", Collected::add, &found) == ApiStatus::Ok);
    TEST_ASSERT_EQUAL(1, found.count("dhw.onetime"));
    TEST_ASSERT_TRUE(readCircuitEntities(rig.client, "boiler", "hc4", Collected::add, &found) == ApiStatus::Rejected);
    TEST_ASSERT_TRUE(readCircuitEntities(rig.client, "boiler", "x/../y", Collected::add, &found) == ApiStatus::BlockedBySafetyGuard);
}

void test_plant_offers_simulation_only_without_real_room_device() {
    Rig rig;
    buildRc300Plant(rig.gateway, false);
    SystemInfo system;
    TEST_ASSERT_TRUE(discoverSystem(rig.client, system) == ApiStatus::Ok);
    TEST_ASSERT_EQUAL_HEX8(0x10, system.master.deviceId);
    TEST_ASSERT_EQUAL_HEX8(0b111, system.heatingCircuits);
    TEST_ASSERT_EQUAL_HEX8(0b101, system.physicalRemotes);
    for (const uint8_t hc : {1, 3}) {
        const RemoteOptions options = rig.remote.options(hc, 0);
        TEST_ASSERT_TRUE(options.result == RemoteResult::CircuitOccupied);
        TEST_ASSERT_EQUAL(0, options.count);
        TEST_ASSERT_TRUE(rig.remote.start(hc, "RC100", 0, true) == RemoteResult::CircuitOccupied);
    }
    TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
    const RemoteOptions options = rig.remote.options(2, 0); // hier ist der RC300 selbst zugeordnet
    TEST_ASSERT_TRUE(options.result == RemoteResult::ConfirmationRequired);
    TEST_ASSERT_TRUE(options.assignment == CircuitAssignment::Master);
    TEST_ASSERT_EQUAL(2, options.count);
    TEST_ASSERT_TRUE(rig.remote.start(2, "RC100", 0) == RemoteResult::ConfirmationRequired);
    TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
    // Bedienen lässt sich der Kreis unabhängig davon
    TEST_ASSERT_TRUE(rig.client.writeNumber("/api/thermostat/hc2/seltemp", 21) == ApiStatus::Ok);
    rig.gateway.busWrites.clear();
    TEST_ASSERT_TRUE(rig.remote.start(2, "RC100", 0, true) == RemoteResult::Ok);
    rig.remote.stop(1000);
    assertWrites(rig, {"thermostat/hc2/control=RC100", "thermostat/hc2/remotetemp=21.5", "thermostat/hc2/remotetemp=-1", "thermostat/hc2/control=RC310"});
}

// Das Display simuliert ein Raumgerät in hc1 und verwaltet trotzdem alles, auch Urlaub und andere Heizkreise.
void test_remote_does_not_limit_what_can_be_changed() {
    Rig rig;
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC100", 0) == RemoteResult::Ok);
    rig.gateway.busWrites.clear();

    const struct {
        const char * name;
        const char * value;
    } changes[] = {{"hc1.holidays", "24.12.2026-06.01.2027"},
                   {"hc2.vacations", "01.07.2027-14.07.2027"},
                   {"dhw.vacations", "01.07.2027-14.07.2027"},
                   {"vacations", "01.07.2027-14.07.2027"},
                   {"hc2.holidayMode", "eco"},
                   {"hc1.switchtime1", "00 mo 05:50 on"},
                   {"ibadateformat", "mm/dd/yyyy"}};
    for (const auto & change : changes) {
        char path[64];
        TEST_ASSERT_TRUE(entityPath("thermostat", change.name, path, sizeof(path)));
        rig.gateway.values[path + 5] = "";
        TEST_ASSERT_TRUE_MESSAGE(rig.client.writeText(path, change.value) == ApiStatus::Ok, path);
        TEST_ASSERT_EQUAL_STRING(change.value, rig.gateway.values[path + 5].c_str());
    }
    TEST_ASSERT_EQUAL(7, rig.gateway.busWrites.size());
    TEST_ASSERT_TRUE(rig.remote.state() == State::Active);

    // Im Testbetrieb bleibt genau das gesperrt.
    EmsEspRestClient safe(rig.gateway, "test-key");
    TEST_ASSERT_TRUE(safe.writeText("/api/thermostat/hc1/holidays", "24.12.2026-06.01.2027") == ApiStatus::BlockedBySafetyGuard);
    TEST_ASSERT_EQUAL(7, rig.gateway.busWrites.size());
}

// Eine beendete Simulation des Gateways bleibt bis zu dessen Neustart als Gerät stehen. Sie darf den Start nur mit Zustimmung zulassen.
void test_leftover_of_a_simulated_remote() {
    const auto result = [](const char * product, const char * version, const char * remotetemp, bool confirmed) {
        Rig rig;
        buildRc300Plant(rig.gateway, false);
        const std::string from = "\"0x3A\"";
        const size_t      from_ = rig.gateway.devices.find(from);
        TEST_ASSERT_TRUE(from_ != std::string::npos);
        const size_t start = rig.gateway.devices.rfind('{', from_);
        const size_t end   = rig.gateway.devices.find('}', from_);
        rig.gateway.devices.replace(start, end - start + 1,
                                    std::string(R"({"type":"thermostat","name":"RC200","deviceID":"0x3A","productID":)") + product + R"(,"version":")" + version + "\"}");
        if (remotetemp) {
            rig.gateway.values["thermostat/hc3/remotetemp"] = remotetemp;
        } else {
            rig.gateway.values.erase("thermostat/hc3/remotetemp");
        }
        rig.sensors.update(0);
        return rig.remote.start(3, "RC100", 0, confirmed);
    };
    TEST_ASSERT_TRUE(result("157", "32.02", "-1", false) == RemoteResult::ConfirmationRequired);
    TEST_ASSERT_TRUE(result("157", "32.02", "-1", true) == RemoteResult::Ok);
    TEST_ASSERT_TRUE(result("157", "32.02", "15.5", true) == RemoteResult::CircuitOccupied);  // sendet noch
    TEST_ASSERT_TRUE(result("157", "32.02", nullptr, true) == RemoteResult::CircuitOccupied); // vor 3.10 nicht erkennbar
    TEST_ASSERT_TRUE(result("157", "32.05", "-1", true) == RemoteResult::CircuitOccupied);    // echtes Raumgerät
}

// Das kleine Display verwaltet einen Heizkreis, Warmwasser und Urlaub. Lesen darf es alles, etwa die Außentemperatur.
void test_single_circuit_display() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key", WritePolicy::Production, true);
    const char * const   others[] = {"/api/thermostat/hc1/seltemp", "/api/thermostat/hc3/mode", "/api/thermostat/hc1/holidays", "/api/thermostat/hc1/vacations",
                                     "/api/thermostat/seltemp", "/api/boiler/absent", "/api/boiler/hs2/mode", "/api/boiler/ahs1/mode", "/api/boiler/heatingtemp", "/api/custom/hausautomation"};
    for (const char * path : others) {
        gateway.values[path + 5] = "0";
    }
    gateway.values["thermostat/hc2/seltemp"]  = "20";
    gateway.values["thermostat/hc2/holidays"] = "";

    // Noch kein Heizkreis zugewiesen: gar nichts änderbar
    const char * const allowed[] = {"/api/thermostat/hc2/seltemp", "/api/thermostat/hc2/holidaymode", "/api/thermostat/dhw/mode",
                                    "/api/thermostat/dhw/vacations", "/api/boiler/dhw/seltemp", "/api/boiler/dhw1/onetime",
                                    "/api/thermostat/absent", "/api/thermostat/vacations"};
    for (const char * entity : allowed) {
        gateway.values[entity + 5] = "0";
        TEST_ASSERT_TRUE_MESSAGE(client.writeNumber(entity, 1) == ApiStatus::OutsideCircuit, entity);
    }

    client.assignCircuit(2);
    for (const char * path : others) {
        TEST_ASSERT_TRUE_MESSAGE(client.writeNumber(path, 1) == ApiStatus::OutsideCircuit, path);
    }
    TEST_ASSERT_TRUE(client.writeText("/api/system/restart", "1") == ApiStatus::BlockedBySafetyGuard);
    TEST_ASSERT_EQUAL(0, gateway.postCount());

    char path[48];
    TEST_ASSERT_TRUE(entityPath("thermostat/hc2", "holidays", path, sizeof(path)));
    TEST_ASSERT_TRUE(client.writeText(path, "24.12.2026-06.01.2027") == ApiStatus::Ok);
    for (const char * entity : allowed) {
        TEST_ASSERT_TRUE_MESSAGE(client.writeNumber(entity, 1) == ApiStatus::Ok, entity);
    }
    TEST_ASSERT_EQUAL(1 + 8, gateway.postCount());
    TEST_ASSERT_TRUE(isSystemWideHoliday("/api/thermostat/absent"));
    TEST_ASSERT_FALSE(isSystemWideHoliday("/api/thermostat/hc2/vacations"));
    char text[8];
    TEST_ASSERT_TRUE(client.readText("/api/thermostat/hc1/seltemp/value", text, sizeof(text)) == ApiStatus::Ok);
}

void test_single_circuit_display_runs_remote_only_in_its_circuit() {
    Rig              rig;
    EmsEspRestClient client(rig.gateway, "test-key", WritePolicy::Production, true);
    rig.gateway.values["thermostat/hc2/seltemp"] = "20";
    RemoteThermostatController remote(client, rig.sensors, rig.store);
    client.assignCircuit(2);
    TEST_ASSERT_TRUE(remote.start(1, "RC100", 0) == RemoteResult::CircuitNotAssigned);
    TEST_ASSERT_EQUAL(0, rig.gateway.received.size());
    client.assignCircuit(1);
    TEST_ASSERT_TRUE(remote.start(1, "RC100", 0) == RemoteResult::Ok);
}

void test_entity_path() {
    char path[32];
    TEST_ASSERT_TRUE(entityPath("boiler", "dhw.selTemp", path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("/api/boiler/dhw/seltemp", path);
    TEST_ASSERT_FALSE(entityPath("thermostat", "hc1.ein_zu_langer_name", path, sizeof(path)));
}

// ---- Sensor ----

void test_sensor_filter() {
    MockSensor    sensor;
    SensorManager sensors(sensor);
    for (const float bad : {NAN, -127.0f, 85.0f, -0.5f}) {
        sensor.reading.temperature = bad;
        sensors.update(1000);
        TEST_ASSERT_FALSE(sensors.hasTemperature(1000));
    }
    sensors.setOffsets(-0.5f, 3);
    sensor.reading = {21.0f, 99.0f};
    sensors.update(1000);
    TEST_ASSERT_EQUAL_FLOAT(20.5f, sensors.temperature());
    TEST_ASSERT_EQUAL_FLOAT(100.0f, sensors.humidity());
}

void test_sensor_value_expires() {
    MockSensor     sensor;
    SensorManager  sensors(sensor);
    const uint32_t start = UINT32_MAX - 1000; // der Millisekundenzähler läuft währenddessen über
    sensor.reading       = {21.0f, 50.0f};
    sensors.update(start);
    sensor.connected = false;
    sensors.update(start + SensorManager::kMaxAgeMs - 1);
    TEST_ASSERT_TRUE(sensors.hasTemperature(start + SensorManager::kMaxAgeMs - 1));
    sensors.update(start + SensorManager::kMaxAgeMs);
    TEST_ASSERT_FALSE(sensors.hasTemperature(start + SensorManager::kMaxAgeMs));
    TEST_ASSERT_FALSE(sensors.hasTemperature(start + 5)); // bleibt verworfen
}

// ---- Fernthermostat: Was wird angeboten? ----

void test_compatibility_matrix() {
    const struct {
        const char * options;
        const char * withHumidity;
        const char * temperatureOnly;
    } cases[] = {
        {R"(["off","RC20","RC3x"])", "RC20", "RC20"},                                                          // RC30, RC35
        {R"(["RC310","RC200","RC100","RC100H","TC100"])", "RC100H,RC100,RC200", "RC100,RC200"},                // RC300, RC310 mit Kühlung
        {R"(["off","-","RC100","RC100H","-","RC120RF","RC220","single"])", "RC100H,RC120RF,RC220,RC100", "RC100"}, // BC400
        {R"(["off","-","CR10","CR10H","-","CR20RF","RT800","single"])", "CR10H,CR20RF,RT800,CR10", "CR10"},    // UI800
        {R"(["off","FB10","FB100"])", "FB10", "FB10"},                                                         // FW120
        {R"(["aus","irgendwas"])", "", ""},                                                                    // unbekannt
    };
    for (const auto & c : cases) {
        for (const bool humidity : {true, false}) {
            Rig rig(21, humidity ? 50.0f : NAN);
            rig.gateway.controlOptions                   = c.options;
            rig.gateway.values["thermostat/hc1/control"] = "0"; // erster Eintrag, als Zahl
            const RemoteOptions options  = rig.remote.options(1, 0);
            const char *        expected = humidity ? c.withHumidity : c.temperatureOnly;
            TEST_ASSERT_EQUAL_STRING_MESSAGE(expected, names(options).c_str(), c.options);
            TEST_ASSERT_TRUE_MESSAGE(options.result == (*expected ? RemoteResult::Ok : RemoteResult::UnsupportedMaster), c.options);
            TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
        }
    }
}

void test_humidity_profile_needs_cooling() {
    for (const char * mode : {"Heizen", "0", "Kühlen", "2", ""}) {
        Rig rig(21, 50);
        rig.gateway.values["thermostat/hc1/hpmode"] = mode;
        if (!*mode) {
            rig.gateway.values.erase("thermostat/hc1/hpmode");
        }
        const bool cooling = !strcmp(mode, "Kühlen") || !strcmp(mode, "2");
        TEST_ASSERT_EQUAL_STRING_MESSAGE(cooling ? "RC100H,RC100,RC200" : "RC100,RC200", names(rig.remote.options(1, 0)).c_str(), mode);
    }
}

// Wo der Hauptregler sitzt, zeigt die Raumtemperatur: Ohne Raumgerät kann nur er sie messen.
void test_assignment_is_detected_from_values() {
    const char * const rc35  = R"(["aus","RC20","RC3x"])";
    const char * const rc310 = R"(["RC310","RC200","RC100","RC100H","TC100"])";
    const char * const bc400 = R"(["off","-","RC100","RC100H","-","RC120RF","RC220","single"])";
    const char * const fw120 = R"(["aus","FB10","FB100"])";
    using A = CircuitAssignment;
    const struct {
        const char * options;
        const char * control;
        const char * currtemp; // nullptr = kein Wert
        A            expected;
        const char * profile;
    } cases[] = {
        {rc310, "RC310", "21.4", A::Master, "RC100"},
        {rc310, "RC310", nullptr, A::Free, "RC100"}, // Regler am Kessel oder in einem anderen Kreis
        {rc310, "0", "21.4", A::Master, "RC100"},    // Gateway liefert Zahlen statt Texte
        {rc310, "RC200", "21", A::RoomDevice, "RC100"}, // eingetragen, aber nicht erreichbar
        {rc310, "RC200", nullptr, A::RoomDevice, "RC100"},
        {rc35, "RC3x", "20.1", A::Master, "RC20"},
        {rc35, "RC3x", nullptr, A::Free, "RC20"},
        {rc35, "aus", "20.1", A::Master, "RC20"},
        {rc35, "aus", nullptr, A::Free, "RC20"},
        {rc35, "aus", "0", A::Free, "RC20"},
        {rc35, "RC20", "20.1", A::RoomDevice, "RC20"},
        {rc35, "9", "20.1", A::Unknown, "RC20"},
        {bc400, "off", nullptr, A::Free, "RC100"},
        {bc400, "off", "21", A::Master, "RC100"},
        {bc400, "single", "21", A::RoomDevice, "RC100"},
        {bc400, "-", nullptr, A::Unknown, "RC100"},
        {bc400, "neu", nullptr, A::Unknown, "RC100"},
        {fw120, "aus", "19", A::Master, "FB10"},
    };
    for (const auto & c : cases) {
        Rig rig;
        rig.gateway.controlOptions                   = c.options;
        rig.gateway.values["thermostat/hc1/control"] = c.control;
        if (c.currtemp) {
            rig.gateway.values["thermostat/hc1/currtemp"] = c.currtemp;
        }
        const bool        free    = c.expected == A::Free;
        const std::string message = std::string(c.control) + "/" + (c.currtemp ? c.currtemp : "-");
        TEST_ASSERT_TRUE_MESSAGE(rig.remote.options(1, 0).assignment == c.expected, message.c_str());
        TEST_ASSERT_TRUE_MESSAGE(rig.remote.start(1, c.profile, 0) == (free ? RemoteResult::Ok : RemoteResult::ConfirmationRequired), message.c_str());
        TEST_ASSERT_EQUAL_MESSAGE(free ? 2 : 0, rig.gateway.postCount(), message.c_str());
    }
}

void test_assignment_without_control_or_values() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    SystemInfo           system;
    TEST_ASSERT_TRUE(discoverSystem(client, system) == ApiStatus::Ok);
    CircuitAssignment found;
    gateway.values.erase("thermostat/hc1/control"); // RC30 und einfache Regler
    gateway.values["thermostat/hc1/currtemp"] = "20";
    TEST_ASSERT_TRUE(readAssignment(client, system, 1, found) == ApiStatus::Ok && found == CircuitAssignment::Master);
    gateway.values.erase("thermostat/hc1/currtemp");
    TEST_ASSERT_TRUE(readAssignment(client, system, 1, found) == ApiStatus::Ok && found == CircuitAssignment::Free);
    gateway.values.erase("thermostat/hc1/seltemp"); // Gateway hat noch nichts empfangen
    TEST_ASSERT_TRUE(readAssignment(client, system, 1, found) == ApiStatus::Ok && found == CircuitAssignment::Unknown);
    gateway.offline = -1;
    TEST_ASSERT_TRUE(readAssignment(client, system, 1, found) == ApiStatus::TransportError && found == CircuitAssignment::Unknown);
}

template <typename Setup>
void assertRefused(RemoteResult expected, Setup setup, uint8_t hc = 1) {
    Rig rig;
    setup(rig);
    TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(rig.remote.start(hc, "RC200", 0)));
    TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
}

void test_start_is_refused_without_any_write() {
    const std::string remoteAt = R"(,{"type":"thermostat","name":"RC200","productID":157,"deviceID":)";

    assertRefused(RemoteResult::NoSensor, [](Rig & r) { r.sensor.connected = false; r.sensors.update(SensorManager::kMaxAgeMs); });
    assertRefused(RemoteResult::NoMasterThermostat, [](Rig & r) { r.gateway.devices = ""; });
    assertRefused(RemoteResult::GatewayReadOnly, [](Rig & r) { r.gateway.settings = R"("readonlyMode":true)"; });
    assertRefused(RemoteResult::CircuitMissing, [](Rig &) {}, 2);
    assertRefused(RemoteResult::CircuitMissing, [](Rig &) {}, 0);
    assertRefused(RemoteResult::CircuitNotSupported, [](Rig & r) { r.gateway.values["thermostat/hc5/seltemp"] = "20"; }, 5);
    assertRefused(RemoteResult::CircuitOccupied, [&](Rig & r) { r.gateway.devices += remoteAt + R"("0x18"})"; });
    assertRefused(RemoteResult::CircuitOccupied, [&](Rig & r) { r.gateway.devices += remoteAt + R"("0x38"})"; });
    assertRefused(RemoteResult::CircuitOccupied, [](Rig & r) { r.gateway.values["thermostat/hc1/remotetemp"] = "20.5"; });
    assertRefused(RemoteResult::GatewayError, [](Rig & r) { r.gateway.offline = -1; });
    assertRefused(RemoteResult::GatewayError, [](Rig & r) { r.store.works = false; });
    assertRefused(RemoteResult::UnsupportedMaster, [](Rig & r) { r.gateway.values.erase("thermostat/hc1/control"); });
}

void test_only_rc200_restricts_the_master() {
    Rig                 rig(21, 50);
    const RemoteOptions options = rig.remote.options(1, 0);
    TEST_ASSERT_EQUAL(3, options.count);
    for (uint8_t i = 0; i < options.count; i++) {
        TEST_ASSERT_EQUAL(!strcmp(options.profiles[i]->name, "RC200"), options.profiles[i]->restrictsMaster);
    }
}

void test_remote_in_other_circuit_does_not_block() {
    Rig rig;
    rig.gateway.devices += R"(,{"type":"thermostat","name":"RC200","productID":157,"deviceID":"0x39"})";
    TEST_ASSERT_TRUE(rig.remote.options(1, 0).result == RemoteResult::Ok);
}

void test_humidity_profile_needs_humidity_sensor() {
    Rig rig;
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC100H", 0) == RemoteResult::ProfileNotAvailable);
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC20", 0) == RemoteResult::ProfileNotAvailable);
    TEST_ASSERT_EQUAL(0, rig.gateway.postCount());
}

// ---- Fernthermostat: Ablauf ----

void test_full_cycle_with_humidity() {
    Rig rig(21.5f, 48.4f);
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC100H", 0) == RemoteResult::Ok);
    TEST_ASSERT_EQUAL_STRING("RC310", rig.store.saved.previousControl);
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC100H", 0) == RemoteResult::AlreadyRunning);

    const auto run = [&](uint32_t from, uint32_t to) {
        for (uint32_t now = from; now <= to; now += 1000) {
            rig.tick(now);
        }
    };
    run(1000, 59000); // Temperatur noch nicht fällig, Feuchte erst, wenn der Regler das Raumgerät behält
    TEST_ASSERT_EQUAL(2, rig.gateway.busWrites.size());
    run(60000, 99000);
    TEST_ASSERT_EQUAL(4, rig.gateway.busWrites.size());
    rig.sensor.reading = {22.0f, NAN}; // Feuchteteil fällt aus, der alte Wert gilt vorerst weiter
    run(100000, 125000);
    rig.remote.stop(126000);

    assertWrites(rig,
                 {"thermostat/hc1/control=RC100H",
                  "thermostat/hc1/remotetemp=21.5",
                  "thermostat/hc1/remotetemp=21.5",
                  "thermostat/hc1/remotehum=48",
                  "thermostat/hc1/remotetemp=22",
                  "thermostat/hc1/remotehum=48",
                  "thermostat/hc1/remotehum=-1",
                  "thermostat/hc1/remotetemp=-1",
                  "thermostat/hc1/control=RC310"});
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_EQUAL(0, rig.store.saved.hc);
    rig.tick(200000);
    TEST_ASSERT_EQUAL(9, rig.gateway.busWrites.size());
}

// EMS-ESP behält die Feuchte sonst, und das simulierte Raumgerät bestätigt am Bus keine Abfrage mehr.
void test_humidity_is_withdrawn_before_foreign_control_is_left() {
    Rig rig(21.5f, 48.0f);
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC100H", 0) == RemoteResult::Ok);
    for (uint32_t now = 1000; now <= 125000; now += 1000) {
        rig.tick(now);
    }
    rig.gateway.busWrites.clear();
    rig.gateway.values["thermostat/hc1/control"] = "RC200";
    rig.remote.stop(126000);
    assertWrites(rig, {"thermostat/hc1/control=RC100H", "thermostat/hc1/remotehum=-1", "thermostat/hc1/remotetemp=-1", "thermostat/hc1/control=RC200"});
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
}

void test_no_humidity_is_sent_to_temperature_only_profile() {
    Rig rig(21.5f, 48.0f);
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::Ok);
    assertWrites(rig, {"thermostat/hc1/control=RC200", "thermostat/hc1/remotetemp=21.5"});
}

void test_fahrenheit_gateway() {
    Rig rig(20);
    rig.gateway.settings                             = R"("readonlyMode":false,"fahrenheit":true)";
    rig.gateway.values["thermostat/hc1/remotetemp"] = "30.2"; // -1 °C, also aus
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::Ok);
    TEST_ASSERT_EQUAL_STRING("68", rig.gateway.values["thermostat/hc1/remotetemp"].c_str());
}

// Steht "control" nicht mehr auf dem eigenen Raumgerät, benutzt der Regler die Temperatur nicht. Dann nicht so tun, als liefe alles.
void test_foreign_control_ends_the_session() {
    Rig rig;
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::Ok);
    std::string & control = rig.gateway.values["thermostat/hc1/control"];
    uint32_t      now     = 0;
    const auto    run     = [&](uint32_t seconds) {
        for (const uint32_t end = now + seconds * 1000; now < end;) {
            now += 1000;
            rig.tick(now);
        }
    };
    run(120);
    control = "RC310"; // der Regler hat es vergessen: einmal neu setzen
    run(80);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Active);
    TEST_ASSERT_EQUAL_STRING("RC200", control.c_str());

    control = "2"; // RC100, Gateway auf Zahlen eingestellt. Gleich noch einmal verstellt, also gewollt
    run(80);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_TRUE(rig.remote.ended() == RemoteResult::Replaced);
    TEST_ASSERT_EQUAL_STRING("2", control.c_str()); // die fremde Einstellung bleibt
    TEST_ASSERT_EQUAL_STRING("-1", rig.gateway.values["thermostat/hc1/remotetemp"].c_str());
    TEST_ASSERT_EQUAL(0, rig.store.saved.hc);

    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", now) == RemoteResult::ConfirmationRequired);
    TEST_ASSERT_TRUE(rig.remote.ended() == RemoteResult::Ok);
}

// Manche RC3xx behalten RC100 und RC100H nicht. Das Gateway nimmt den Befehl trotzdem an.
void test_refused_profile_is_reported() {
    Rig           rig(21.5f, 48.0f);
    std::string & control = rig.gateway.values["thermostat/hc1/control"];
    control               = "RC200";
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC100H", 0, true) == RemoteResult::Ok);
    control = "RC310";
    rig.tick(10000);
    rig.tick(20000);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_TRUE(rig.remote.ended() == RemoteResult::NotAccepted);
    TEST_ASSERT_EQUAL_STRING("RC200", control.c_str()); // wie vor dem Start
    const RemoteOptions options = rig.remote.options(1, 30000);
    TEST_ASSERT_EQUAL_STRING("RC100,RC200", names(options).c_str()); // abgelehnt, also nicht mehr angeboten
}

void test_sensor_loss_stops_cleanly() {
    Rig rig;
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::Ok);
    rig.sensor.connected = false;
    for (uint32_t now = 1000; now <= 300000; now += 1000) {
        rig.tick(now);
    }
    // Der alte Wert wird nicht noch einmal gesendet
    assertWrites(rig,
                 {"thermostat/hc1/control=RC200",
                  "thermostat/hc1/remotetemp=21.5",
                  "thermostat/hc1/remotetemp=-1",
                  "thermostat/hc1/control=RC310"});
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_EQUAL_STRING("-1", rig.gateway.values["thermostat/hc1/remotetemp"].c_str());
    TEST_ASSERT_EQUAL_STRING("RC310", rig.gateway.values["thermostat/hc1/control"].c_str());
}

void test_failed_start_is_rolled_back() {
    Rig rig;
    rig.gateway.rejectPost = "/api/thermostat/hc1/remotetemp"; // erster Messwert scheitert
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::GatewayError);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Stopping);
    rig.gateway.rejectPost.clear();
    rig.tick(10000);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_EQUAL_STRING("RC310", rig.gateway.values["thermostat/hc1/control"].c_str());
}

void test_lost_answer_is_rolled_back() {
    Rig rig;
    rig.gateway.loseAnswer = true; // "control" wird gesetzt, das Display erfährt es aber nicht
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::GatewayError);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_EQUAL_STRING("RC310", rig.gateway.values["thermostat/hc1/control"].c_str());
}

void test_rejected_control_leaves_nothing_behind() {
    Rig rig;
    rig.gateway.forcedStatus = 401; // API-Key darf nur lesen
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::GatewayError);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_EQUAL(0, rig.store.saved.hc);
    TEST_ASSERT_EQUAL(1, rig.gateway.postCount());
}

void test_stop_is_retried_until_it_works() {
    Rig rig;
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::Ok);
    rig.gateway.offline = -1;
    rig.remote.stop(1000);
    rig.tick(20000);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Stopping);
    TEST_ASSERT_EQUAL(1, rig.store.saved.hc); // Ausgangswert bleibt gesichert
    rig.gateway.offline = 0;
    rig.tick(30000);
    TEST_ASSERT_TRUE(rig.remote.state() == State::Off);
    TEST_ASSERT_EQUAL_STRING("RC310", rig.gateway.values["thermostat/hc1/control"].c_str());
}

void test_sending_resumes_after_network_outage() {
    Rig rig;
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::Ok);
    rig.tick(10000);
    rig.gateway.offline = 2; // Prüfen und Senden scheitern
    rig.sensor.reading.temperature = 23;
    rig.tick(60000);
    TEST_ASSERT_EQUAL_STRING("21.5", rig.gateway.values["thermostat/hc1/remotetemp"].c_str());
    rig.tick(70000);
    TEST_ASSERT_EQUAL_STRING("23", rig.gateway.values["thermostat/hc1/remotetemp"].c_str());
}

void test_resume_after_reboot() {
    Rig rig;
    TEST_ASSERT_TRUE(rig.remote.start(1, "RC200", 0) == RemoteResult::Ok);
    RemoteThermostatController rebooted(rig.client, rig.sensors, rig.store);
    rebooted.resume(rig.store.saved, 0);
    TEST_ASSERT_TRUE(rebooted.state() == State::Active);
    rebooted.stop(5000);
    TEST_ASSERT_EQUAL_STRING("RC310", rig.gateway.values["thermostat/hc1/control"].c_str());

    rebooted.resume(RemoteSession{}, 6000); // keine Sitzung gespeichert
    TEST_ASSERT_TRUE(rebooted.state() == State::Off);
}

// Im Testbetrieb kommt auch das Fernthermostat nicht am Schreibschutz vorbei.
void test_remote_is_blocked_in_safe_mode() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key"); // Regel aus dem Build-Flag
    MockSensor           sensor;
    SensorManager        sensors(sensor);
    MemoryStore          store;
    sensor.reading.temperature = 21;
    sensors.update(0);
    RemoteThermostatController remote(client, sensors, store);
    TEST_ASSERT_TRUE(remote.start(1, "RC200", 0) == RemoteResult::BlockedBySafetyGuard);

    RemoteSession session;
    session.hc = 1;
    strcpy(session.previousControl, "RC310");
    remote.resume(session, 0);
    remote.tick(30000);
    remote.stop(70000);
    TEST_ASSERT_EQUAL(0, gateway.postCount());
    TEST_ASSERT_EQUAL(0, gateway.busWrites.size());
}

} // namespace

void run_core_logic_tests() {
    RUN_TEST(test_status_codes);
    RUN_TEST(test_json_filter_keeps_only_requested_fields);
    RUN_TEST(test_discovery);
    RUN_TEST(test_discovery_fails_safe);
    RUN_TEST(test_discovery_of_different_systems);
    RUN_TEST(test_old_firmware_is_recognised);
    RUN_TEST(test_firmware_without_readable_remotetemp);
    RUN_TEST(test_catalog_reports_everything_the_gateway_offers);
    RUN_TEST(test_catalog_handles_empty_and_broken_answers);
    RUN_TEST(test_plant_catalog_finds_all_devices_of_one_type);
    RUN_TEST(test_plant_setting_without_value_can_be_changed);
    RUN_TEST(test_plant_circuit_without_any_value_is_listed);
    RUN_TEST(test_plant_offers_simulation_only_without_real_room_device);
    RUN_TEST(test_remote_does_not_limit_what_can_be_changed);
    RUN_TEST(test_leftover_of_a_simulated_remote);
    RUN_TEST(test_single_circuit_display);
    RUN_TEST(test_single_circuit_display_runs_remote_only_in_its_circuit);
    RUN_TEST(test_entity_path);
    RUN_TEST(test_sensor_filter);
    RUN_TEST(test_sensor_value_expires);
    RUN_TEST(test_compatibility_matrix);
    RUN_TEST(test_humidity_profile_needs_cooling);
    RUN_TEST(test_assignment_is_detected_from_values);
    RUN_TEST(test_assignment_without_control_or_values);
    RUN_TEST(test_start_is_refused_without_any_write);
    RUN_TEST(test_only_rc200_restricts_the_master);
    RUN_TEST(test_remote_in_other_circuit_does_not_block);
    RUN_TEST(test_humidity_profile_needs_humidity_sensor);
    RUN_TEST(test_full_cycle_with_humidity);
    RUN_TEST(test_humidity_is_withdrawn_before_foreign_control_is_left);
    RUN_TEST(test_no_humidity_is_sent_to_temperature_only_profile);
    RUN_TEST(test_fahrenheit_gateway);
    RUN_TEST(test_foreign_control_ends_the_session);
    RUN_TEST(test_refused_profile_is_reported);
    RUN_TEST(test_sensor_loss_stops_cleanly);
    RUN_TEST(test_failed_start_is_rolled_back);
    RUN_TEST(test_lost_answer_is_rolled_back);
    RUN_TEST(test_rejected_control_leaves_nothing_behind);
    RUN_TEST(test_stop_is_retried_until_it_works);
    RUN_TEST(test_sending_resumes_after_network_outage);
    RUN_TEST(test_resume_after_reboot);
    RUN_TEST(test_remote_is_blocked_in_safe_mode);
}
