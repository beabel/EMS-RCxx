// Belegt, dass keine Systembefehle, Pfadtricks oder fremden Adressen das Gerät verlassen.
#include <unity.h>

#include <cstring>
#include <string>

#include "EmsEspRestClient.h"
#include "MockEmsEspRestServer.h"

using namespace core;

namespace {

// Alles hier muss beim Schreiben scheitern, ohne dass eine Anfrage hinausgeht.
const char * const kForbiddenWrites[] = {
    // Systembefehle und gespeicherte Aktionen
    "/api/system/restart",
    "/api/system/format",
    "/api/system/send",
    "/api/commands/x",
    "/api/profiles/x",
    "/api/scheduler/x",
    "/api/analogsensor/x",
    "/rest/customEntities",
    "/rest/writeDeviceValue",
    // keine Heizungs-Entität
    "/api/custom/lampe",
    "/api/custom",
    "/api/thermostat/hc1",
    "/api/thermostat/hc9/seltemp",
    "/api/thermostat/values",
    // Tricks mit dem Pfad
    "/api/thermostat/../system/restart",
    "/api/thermostat/hc1/seltemp/value",
    "/api/thermostat/hc1/seltemp/",
    "/api/thermostat//seltemp",
    "/api/thermostat/hc1/seltemp?device=thermostat&cmd=seltemp",
    "/api/thermostat/hc1/seltemp#x",
    "/api/thermostat/hc1/seltemp%2f..",
    "/api/thermostat/hc1/seltemp ",
    "/api/thermostat/hc1/seltemp\r\nX: y",
    "/api/thermostat/hc1/selt\xC3\xA4mp",
    "/api/thermostat/hc1/SELTEMP",
    "/API/thermostat/hc1/seltemp",
    "http://192.0.2.1/api/thermostat/hc1/seltemp",
    "//192.0.2.1/api/thermostat/hc1/seltemp",
    "api/thermostat/hc1/seltemp",
    "/api?device=thermostat&cmd=seltemp&data=30",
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
    "/api/custom/lampe",
    "/api/custom/lampe/value",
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
    "/api/boiler/heatingactive/value",
};

const char * text(const char * s) {
    return s ? s : "(nullptr)";
}

void test_forbidden_writes_never_leave_the_device() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    for (const char * path : kForbiddenWrites) {
        TEST_ASSERT_TRUE_MESSAGE(client.writeNumber(path, 30) == ApiStatus::Blocked, text(path));
        TEST_ASSERT_TRUE_MESSAGE(client.writeText(path, "on") == ApiStatus::Blocked, text(path));
        TEST_ASSERT_EQUAL_MESSAGE(0, gateway.received.size(), text(path));
    }
    TEST_ASSERT_EQUAL(0, gateway.busWrites.size());
    TEST_ASSERT_EQUAL(0, gateway.commands.size());
}

void test_overlong_path_is_blocked() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    const std::string    path = "/api/thermostat/hc1/" + std::string(200, 'x');
    TEST_ASSERT_TRUE(client.writeNumber(path.c_str(), 1) == ApiStatus::Blocked);
    TEST_ASSERT_EQUAL(0, gateway.received.size());
}

void test_forbidden_reads_never_leave_the_device() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    char                 buffer[32];
    for (const char * path : kForbiddenReads) {
        TEST_ASSERT_TRUE_MESSAGE(client.readText(path, buffer, sizeof(buffer)) == ApiStatus::Blocked, text(path));
        TEST_ASSERT_EQUAL_MESSAGE(0, gateway.received.size(), text(path));
    }
}

void test_allowed_reads() {
    for (const char * path : kAllowedReads) {
        TEST_ASSERT_TRUE_MESSAGE(isRequestAllowed(HttpMethod::Get, path), path);
    }
}

// Gegenprobe: Ungeprüft verändern dieselben Anfragen das simulierte Gateway wirklich.
void test_mock_would_execute_dangerous_requests() {
    MockEmsEspRestServer gateway;
    gateway.open({HttpMethod::Post, "/api/thermostat/hc1/seltemp", "test-key", "{\"value\":30}"});
    gateway.open({HttpMethod::Get, "/api?device=thermostat&cmd=hc1/seltemp&data=31", "test-key", nullptr});
    gateway.open({HttpMethod::Get, "/api/system/restart", "test-key", nullptr});
    TEST_ASSERT_EQUAL(2, gateway.busWrites.size());
    TEST_ASSERT_EQUAL_STRING("31", gateway.values["thermostat/hc1/seltemp"].c_str());
    TEST_ASSERT_EQUAL(1, gateway.commands.size());
}

void test_values_cannot_break_out_of_the_json() {
    MockEmsEspRestServer gateway;
    EmsEspRestClient     client(gateway, "test-key");
    const std::string    tooLong(100, 'x');
    for (const char * value : {"1\",\"hc\":\"1", "a\\", "a\nb", "thermostat/hc1/seltemp", "boiler/dhw/seltemp", "", tooLong.c_str(), static_cast<const char *>(nullptr)}) {
        TEST_ASSERT_TRUE_MESSAGE(client.writeText("/api/thermostat/hc1/seltemp", value) == ApiStatus::InvalidArgument, text(value));
    }
    TEST_ASSERT_TRUE(client.writeNumber("/api/thermostat/hc1/seltemp", NAN) == ApiStatus::InvalidArgument);
    TEST_ASSERT_TRUE(client.writeNumber("/api/thermostat/hc1/seltemp", INFINITY) == ApiStatus::InvalidArgument);
    TEST_ASSERT_EQUAL(0, gateway.received.size());
}

void test_heating_entities_are_writable() {
    for (const char * path : {"/api/thermostat/hc1/seltemp", "/api/thermostat/hc4/control", "/api/thermostat/dhw/mode", "/api/boiler/dhw/onetime",
                              "/api/boiler/heatingtemp", "/api/mixer/hc1/flowsettemp"}) {
        TEST_ASSERT_TRUE_MESSAGE(isRequestAllowed(HttpMethod::Post, path), path);
    }
}

} // namespace

void run_safety_guard_tests() {
    RUN_TEST(test_forbidden_writes_never_leave_the_device);
    RUN_TEST(test_overlong_path_is_blocked);
    RUN_TEST(test_forbidden_reads_never_leave_the_device);
    RUN_TEST(test_allowed_reads);
    RUN_TEST(test_mock_would_execute_dangerous_requests);
    RUN_TEST(test_values_cannot_break_out_of_the_json);
    RUN_TEST(test_heating_entities_are_writable);
}
