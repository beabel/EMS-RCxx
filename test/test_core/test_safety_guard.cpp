// Belegt, dass im Testbetrieb kein Schreibzugriff außer auf harmlose test_*-Entitäten das Gerät verlässt.
#include <unity.h>

#include <cstring>
#include <string>
#include <type_traits>

#include "EmsEspRestClient.h"
#include "MockEmsEspRestServer.h"

using namespace core;

static_assert(TEST_SAFE_MODE == 1, "Die Tests müssen mit eingeschaltetem Schreibschutz gebaut werden");

// Ein echter Transport darf die Regel nicht überstimmen können. Das prüft schon der Compiler.
static_assert(!std::is_constructible<EmsEspRestClient, HttpTransport &, const char *, WritePolicy>::value, "Schreibschutz umgehbar");
static_assert(std::is_constructible<EmsEspRestClient, HttpTransport &, const char *>::value, "");

namespace {

// Alles hier muss beim Schreiben scheitern, ohne dass eine Anfrage hinausgeht.
const char * const kForbiddenWrites[] = {
    // echte Heizungs-Entitäten
    "/api/boiler/heatingtemp",
    "/api/boiler/dhw/seltemp",
    "/api/boiler/dhw/onetime",
    "/api/boiler/wwseltemp",
    "/api/heatpump/silentmode",
    "/api/thermostat/seltemp",
    "/api/thermostat/hc1/seltemp",
    "/api/thermostat/hc2/mode",
    "/api/thermostat/hc3/remotetemp",
    "/api/thermostat/hc4/control",
    "/api/thermostat/dhw/mode",
    "/api/mixer/hc1/flowsettemp",
    // Systembefehle und gespeicherte Aktionen
    "/api/system/restart",
    "/api/system/format",
    "/api/system/send",
    "/api/commands/test_x",
    "/api/profiles/test_x",
    "/api/scheduler/test_x",
    "/api/analogsensor/test_x",
    "/rest/customEntities",
    "/rest/writeDeviceValue",
    // test_ an der falschen Stelle
    "/api/thermostat/test_seltemp",
    "/api/thermostat/hc1/test_seltemp",
    "/api/test_custom/seltemp",
    "/api/custom/seltemp",
    "/api/custom/mytest_x",
    "/api/custom/test",
    "/api/custom/test_",
    "/api/custom/testx",
    "/api/custom/hc1/test_x",
    // Tricks mit dem Pfad
    "/api/custom/test_ram/../../thermostat/hc1/seltemp",
    "/api/custom/test_ram/value",
    "/api/custom/test_ram/",
    "/api/custom//test_ram",
    "/api/custom/test_ram?device=thermostat&cmd=seltemp",
    "/api/custom/test_ram#x",
    "/api/custom/test_ram%2f..",
    "/api/custom/test_ram ",
    "/api/custom/test_ram\r\nX: y",
    "/api/custom/test_r\xC3\xA4m",
    "/api/custom/TEST_RAM",
    "/API/custom/test_ram",
    "http://192.0.2.1/api/custom/test_ram",
    "//192.0.2.1/api/custom/test_ram",
    "api/custom/test_ram",
    "/api?device=thermostat&cmd=seltemp&data=30",
    "/api/custom",
    "/api/",
    "/api",
    "/",
    "",
    nullptr,
};

// GET, die beim Gateway etwas auslösen oder auslösen könnten
const char * const kForbiddenReads[] = {
    "/api/system/restart",
    "/api/system/format",
    "/api/system/fetch",
    "/api/commands/heizung_aus",
    "/api/profiles/urlaub",
    "/api/thermostat/hc1/seltemp", // ohne Attribut: könnte einen Befehl gleichen Namens aufrufen
    "/api/boiler/reset",
    "/api/custom/test_ram",
    "/api?device=thermostat&cmd=hc1/seltemp&data=30",
    "/api/thermostat/hc1/seltemp/value?data=30",
    "/api/thermostat/hc1/value",
    "/api/thermostat/hc1/switchtime",
    "/api/thermostat/hc1/switchprogram/1",
    "/api/thermostat/switchprogram",
    "/api/boiler/hc1/switchprogram",
    "/api/thermostat/hc1/circswitchprogram",
    "/api/thermostat/hc9/switchprogram",
    "/api/thermostat/hc9/values",
    "/api/boiler/dhw11/values",
    "/api/boiler/hs0/values",
    "/api/boiler/hs17/values",
    "/api/boiler/ahs2/values",
    "/api/boiler/src1x/values",
    "/api/commands/heizung_aus/type",
    "/api/system/restart/type",
    "/rest/settings",
    nullptr,
};

const char * const kAllowedReads[] = {
    "/api/system/info",
    "/api/thermostat/values",
    "/api/thermostat/hc1/values",
    "/api/thermostat/hc2/switchprogram",
    "/api/thermostat/dhw/switchprogram",
    "/api/thermostat/dhw/circswitchprogram",
    "/api/boiler/entities",
    "/api/boiler/dhw/seltemp/value",
    "/api/boiler/dhw10/entities",
    "/api/boiler/ahs1/values",
    "/api/boiler/hs16/entities",
    "/api/controller/src2/values",
    "/api/thermostat/hc1/seltemp/writeable",
    "/api/thermostat/hc1/control/enum",
    "/api/custom/test_ram/storage",
    "/api/custom/test_ram/value",
};

const char * text(const char * s) {
    return s ? s : "(nullptr)";
}

void test_forbidden_writes_never_leave_the_device() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    for (const char * path : kForbiddenWrites) {
        TEST_ASSERT_TRUE_MESSAGE(client.writeNumber(path, 30) == ApiStatus::BlockedBySafetyGuard, text(path));
        TEST_ASSERT_TRUE_MESSAGE(client.writeText(path, "on") == ApiStatus::BlockedBySafetyGuard, text(path));
        TEST_ASSERT_EQUAL_MESSAGE(0, gateway.received.size(), text(path));
    }
    TEST_ASSERT_EQUAL(0, gateway.busWrites.size());
    TEST_ASSERT_EQUAL(0, gateway.commands.size());
}

void test_overlong_path_is_blocked() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    const std::string    path = "/api/custom/test_" + std::string(200, 'x');
    TEST_ASSERT_TRUE(client.writeNumber(path.c_str(), 1) == ApiStatus::BlockedBySafetyGuard);
    TEST_ASSERT_EQUAL(0, gateway.received.size());
}

void test_forbidden_reads_never_leave_the_device() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    char                 buffer[32];
    for (const char * path : kForbiddenReads) {
        TEST_ASSERT_TRUE_MESSAGE(client.readText(path, buffer, sizeof(buffer)) == ApiStatus::BlockedBySafetyGuard, text(path));
        TEST_ASSERT_EQUAL_MESSAGE(0, gateway.received.size(), text(path));
    }
}

void test_allowed_reads() {
    for (const char * path : kAllowedReads) {
        TEST_ASSERT_TRUE_MESSAGE(isRequestAllowed(WritePolicy::TestEntitiesOnly, HttpMethod::Get, path), path);
    }
}

// Gegenprobe: Ohne Schreibschutz verändern dieselben Anfragen das simulierte Gateway wirklich.
void test_mock_would_execute_dangerous_requests() {
    MockEmsEspRestServer gateway;
    gateway.open({HttpMethod::Post, "/api/thermostat/hc1/seltemp", "test-key", "{\"value\":30}"});
    gateway.open({HttpMethod::Get, "/api?device=thermostat&cmd=hc1/seltemp&data=31", "test-key", nullptr});
    gateway.open({HttpMethod::Post, "/api/custom/test_bus", "test-key", "{\"value\":1}"});
    gateway.open({HttpMethod::Get, "/api/system/restart", "test-key", nullptr});
    TEST_ASSERT_EQUAL(3, gateway.busWrites.size());
    TEST_ASSERT_EQUAL_STRING("31", gateway.values["thermostat/hc1/seltemp"].c_str());
    TEST_ASSERT_EQUAL(1, gateway.commands.size());
}

void test_test_entities_are_writable() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 21.5f) == ApiStatus::Ok);
    TEST_ASSERT_TRUE(client.writeText("/api/custom/test_nvs", "abc") == ApiStatus::Ok);
    TEST_ASSERT_EQUAL_STRING("21.5", gateway.values["custom/test_ram"].c_str());
    TEST_ASSERT_EQUAL_STRING("abc", gateway.values["custom/test_nvs"].c_str());
    TEST_ASSERT_EQUAL(0, gateway.busWrites.size());
}

void test_test_entity_on_heating_bus_is_blocked() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_bus", 1) == ApiStatus::BlockedBySafetyGuard);
    TEST_ASSERT_EQUAL(0, gateway.postCount());
    TEST_ASSERT_EQUAL(0, gateway.busWrites.size());

    // Wird eine Entität später auf den Bus umgestellt, fällt das beim nächsten Schreiben auf.
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 1) == ApiStatus::Ok);
    gateway.storage["test_ram"] = "ems";
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 2) == ApiStatus::BlockedBySafetyGuard);
    TEST_ASSERT_EQUAL(1, gateway.postCount());
}

void test_unknown_storage_is_not_written() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_fehlt", 1) == ApiStatus::NotFound);
    gateway.storage["test_ram"] = "RAM?";
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 1) == ApiStatus::BlockedBySafetyGuard);
    gateway.storage["test_ram"] = "etwas sehr langes";
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 1) == ApiStatus::BlockedBySafetyGuard);
    gateway.offline = 1;
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", 1) == ApiStatus::TransportError);
    TEST_ASSERT_EQUAL(0, gateway.postCount());
}

void test_values_cannot_break_out_of_the_json() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    const std::string    tooLong(100, 'x');
    for (const char * value : {"1\",\"hc\":\"1", "a\\", "a\nb", "thermostat/hc1/seltemp", "custom/test_nvs", "", tooLong.c_str(), static_cast<const char *>(nullptr)}) {
        TEST_ASSERT_TRUE_MESSAGE(client.writeText("/api/custom/test_ram", value) == ApiStatus::InvalidArgument, text(value));
    }
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", NAN) == ApiStatus::InvalidArgument);
    TEST_ASSERT_TRUE(client.writeNumber("/api/custom/test_ram", INFINITY) == ApiStatus::InvalidArgument);
    TEST_ASSERT_EQUAL(0, gateway.received.size());
}

// Auch im Produktivbetrieb bleiben Systembefehle und Pfadtricks gesperrt.
void test_production_policy_still_blocks_system_commands() {
    const auto post = [](const char * path) { return isRequestAllowed(WritePolicy::Production, HttpMethod::Post, path); };
    TEST_ASSERT_TRUE(post("/api/thermostat/hc1/seltemp"));
    TEST_ASSERT_TRUE(post("/api/boiler/dhw/onetime"));
    TEST_ASSERT_FALSE(post("/api/system/restart"));
    TEST_ASSERT_FALSE(post("/api/commands/x"));
    TEST_ASSERT_FALSE(post("/api/thermostat/hc1"));
    TEST_ASSERT_FALSE(post("/api/thermostat/hc1/seltemp?x=1"));
    TEST_ASSERT_FALSE(isRequestAllowed(WritePolicy::Production, HttpMethod::Get, "/api/system/restart"));
}

// Stufe für erste Schreibversuche: nur die Solltemperatur, auf dem 2,8"-Display nur im eigenen Heizkreis.
void test_room_target_policy_allows_nothing_else() {
    for (const char * path : kForbiddenWrites) {
        const bool target = path && !strcmp(path, "/api/thermostat/hc1/seltemp");
        TEST_ASSERT_EQUAL_MESSAGE(target, isRequestAllowed(WritePolicy::RoomTargetOnly, HttpMethod::Post, path), path ? path : "nullptr");
    }
    for (const char * path : {"/api/custom/test_ram", "/api/thermostat/dhw/seltemp", "/api/thermostat/hc9/seltemp", "/api/boiler/hc1/seltemp",
                              "/api/thermostat/tempautotemp", "/api/thermostat/hc1/manualtemp", "/api/thermostat/absent"}) {
        TEST_ASSERT_FALSE_MESSAGE(isRequestAllowed(WritePolicy::RoomTargetOnly, HttpMethod::Post, path), path);
    }
    TEST_ASSERT_FALSE(isRequestAllowed(WritePolicy::RoomTargetOnly, HttpMethod::Get, "/api/system/restart"));

    TEST_ASSERT_TRUE(isRequestAllowed(WritePolicy::RoomTargetOnly, HttpMethod::Post, "/api/thermostat/hc1/tempautotemp")); // -1 hebt auf
    const auto remote = [](const char * path) { return isRequestAllowed(WritePolicy::RoomTargetAndRemote, HttpMethod::Post, path); };
    for (const char * path : {"/api/thermostat/hc3/seltemp", "/api/thermostat/hc3/control", "/api/thermostat/hc3/remotetemp", "/api/thermostat/hc3/remotehum"}) {
        TEST_ASSERT_TRUE_MESSAGE(remote(path), path);
    }
    for (const char * path : {"/api/thermostat/hc3/mode", "/api/thermostat/control", "/api/mixer/hc3/control", "/api/thermostat/dhw/control", "/api/system/restart"}) {
        TEST_ASSERT_FALSE_MESSAGE(remote(path), path);
    }

    MockEmsEspRestServer gateway;
    gateway.values["thermostat/hc1/seltemp"] = "20";
    gateway.values["thermostat/hc2/seltemp"] = "20";
    EmsEspRestClient client(gateway, "test-key", WritePolicy::RoomTargetOnly, true);
    TEST_ASSERT_TRUE(client.writeNumber("/api/thermostat/hc2/seltemp", 21) == ApiStatus::OutsideCircuit);
    client.assignCircuit(2);
    TEST_ASSERT_TRUE(client.writeNumber("/api/thermostat/hc1/seltemp", 21) == ApiStatus::OutsideCircuit);
    TEST_ASSERT_TRUE(client.writeText("/api/thermostat/hc2/mode", "auto") == ApiStatus::BlockedBySafetyGuard);
    TEST_ASSERT_EQUAL(0, gateway.postCount());
    TEST_ASSERT_TRUE(client.writeNumber("/api/thermostat/hc2/seltemp", 21) == ApiStatus::Ok);
    TEST_ASSERT_EQUAL(1, gateway.postCount());
}

} // namespace

void run_safety_guard_tests() {
    RUN_TEST(test_forbidden_writes_never_leave_the_device);
    RUN_TEST(test_overlong_path_is_blocked);
    RUN_TEST(test_forbidden_reads_never_leave_the_device);
    RUN_TEST(test_allowed_reads);
    RUN_TEST(test_mock_would_execute_dangerous_requests);
    RUN_TEST(test_test_entities_are_writable);
    RUN_TEST(test_test_entity_on_heating_bus_is_blocked);
    RUN_TEST(test_unknown_storage_is_not_written);
    RUN_TEST(test_values_cannot_break_out_of_the_json);
    RUN_TEST(test_room_target_policy_allows_nothing_else);
    RUN_TEST(test_production_policy_still_blocks_system_commands);
}
