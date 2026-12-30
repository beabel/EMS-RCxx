// Erfundene Anlage im Display und die Trennung ihrer Einstellungen von den echten
#include <unity.h>

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "app/demo_gateway.h"
#include "app/demo_store.h"
#include "app/heating_service_impl.h"

using namespace app;

namespace {

struct RamStore : SettingsStore {
    Settings value;

    Settings load() override {
        return value;
    }
    bool save(const Settings & next) override {
        value = next;
        return true;
    }
};

uint32_t nowMs = 1000; // läuft über alle Tests weiter

uint32_t clockMs() {
    return nowMs;
}

struct Fixture {
    RamStore           real;
    DemoStore          store{real};
    DemoGateway        gateway;
    HeatingServiceImpl heating;

    explicit Fixture(bool whole = true, const char * language = "de")
        : gateway(store, whole, clockMs)
        , heating(gateway, store, core::WritePolicy::Production) {
        real.value.demo = 1;
        strcpy(real.value.language, language);
        store.begin();
        run(3000);
    }
    void run(uint32_t ms) {
        for (const uint32_t end = nowMs + ms; nowMs < end; nowMs += 100) {
            heating.tick(nowMs, WifiPhase::Connected);
        }
    }
    bool write(const char * device, const char * name, const char * text) {
        TEST_ASSERT_TRUE(heating.write(device, name, text));
        run(500);
        return heating.writeState() == WriteState::Done;
    }
    bool write(const char * device, const char * name, float value) {
        TEST_ASSERT_TRUE(heating.write(device, name, value));
        run(500);
        return heating.writeState() == WriteState::Done;
    }
};

void test_demo_plant_is_recognised() {
    Fixture          f;
    core::SystemInfo info;
    TEST_ASSERT_EQUAL(Link::Online, f.heating.link());
    TEST_ASSERT_TRUE(f.heating.system(info));
    TEST_ASSERT_EQUAL(0b111, info.heatingCircuits);
    TEST_ASSERT_EQUAL_STRING("RC310", info.master.name);
    TEST_ASSERT_TRUE(info.hasDevice("solar"));
    TEST_ASSERT_TRUE(info.writable);

    Fixture small(false);
    TEST_ASSERT_TRUE(small.heating.system(info));
    TEST_ASSERT_FALSE(info.hasDevice("solar"));
    TEST_ASSERT_FALSE(info.hasDevice("mixer"));
}

void test_demo_lists_are_complete() {
    for (const char * language : {"de", "en"}) {
        Fixture f(true, language);
        f.heating.viewCircuit(2);
        for (const List list : {List::Circuit, List::HotWater, List::Holiday, List::Info, List::Generator, List::Solar, List::System}) {
            f.heating.openList(list);
            f.run(8000);
            TEST_ASSERT_EQUAL(ListState::Ready, f.heating.listState());
            TEST_ASSERT_GREATER_THAN(0, f.heating.listSize());
        }
    }
}

void test_demo_room_follows_the_wish() {
    Fixture     f;
    const float before = f.heating.circuit(2).room;
    TEST_ASSERT_TRUE(f.write("thermostat", "hc2.mode", "Manuell"));
    TEST_ASSERT_TRUE(f.write("thermostat", "hc2.seltemp", 25.0f));
    f.run(12000);
    TEST_ASSERT_EQUAL_FLOAT(25, f.heating.circuit(2).roomTarget);
    TEST_ASSERT_TRUE(f.heating.home().heating);
    f.run(5 * 60 * 1000);
    TEST_ASSERT_GREATER_THAN_FLOAT(before + 1, f.heating.circuit(2).room);
    TEST_ASSERT_FALSE(f.write("thermostat", "hc2.seltemp", 99.0f));
    TEST_ASSERT_FALSE(f.write("thermostat", "hc2.mode", "gibt es nicht"));
}

void test_demo_changes_the_program() {
    Fixture     f;
    WeekProgram week;
    TEST_ASSERT_TRUE(f.heating.circuitProgram(1, week));
    TEST_ASSERT_TRUE(week.editable);
    TEST_ASSERT_EQUAL(5 * 60 + 30, week.days[1][0].minutes);
    TEST_ASSERT_TRUE(f.write("thermostat", "hc1.switchtime", "tu 0 06:15 comfort"));
    TEST_ASSERT_TRUE(f.write("thermostat", "hc1.switchtime", "tu 1 not_set"));
    f.run(5000);
    TEST_ASSERT_TRUE(f.heating.circuitProgram(1, week));
    TEST_ASSERT_EQUAL(6 * 60 + 15, week.days[1][0].minutes);
    TEST_ASSERT_EQUAL(WeekProgram::kEmpty, week.days[1][1].minutes);
    TEST_ASSERT_EQUAL(5 * 60 + 30, week.days[2][0].minutes);
    for (const char * wrong : {"tu 0 25:00 comfort", "tu 0 06:60 comfort", "tu 0 -1:00 comfort", "tu 0 06 comfort", "tu 0 06:15", "tu 6 06:15 comfort", "xx 0 06:15 comfort"}) {
        TEST_ASSERT_FALSE_MESSAGE(f.write("thermostat", "hc1.switchtime", wrong), wrong);
    }
}

void test_demo_heats_water_once() {
    Fixture f;
    TEST_ASSERT_TRUE(f.write("boiler", "dhw.onetime", "true"));
    f.run(12000);
    TEST_ASSERT_TRUE(f.heating.plant().charging);
    f.run(3 * 60 * 1000);
    TEST_ASSERT_FALSE(f.heating.plant().charging);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 52, f.heating.home().hotWater);
}

/// Heizkreis 3 ist frei: Erst mit dem Sensor des Displays gibt es dort eine Raumtemperatur.
void test_demo_accepts_the_display_as_room_unit() {
    Fixture f;
    f.run(20000);
    TEST_ASSERT_TRUE(core::CircuitAssignment::Master == f.heating.assignment(1));
    TEST_ASSERT_TRUE(core::CircuitAssignment::RoomDevice == f.heating.assignment(2));
    TEST_ASSERT_TRUE(core::CircuitAssignment::Free == f.heating.assignment(3));
    TEST_ASSERT_TRUE(std::isnan(f.heating.circuit(3).room));
    TEST_ASSERT_TRUE(f.write("thermostat", "hc3.control", "RC100H"));
    TEST_ASSERT_TRUE(f.write("thermostat", "hc3.remotetemp", 22.3f));
    TEST_ASSERT_TRUE(f.write("thermostat", "hc3.remotehum", 47.0f));
    f.run(12000);
    TEST_ASSERT_EQUAL_FLOAT(22.3f, f.heating.circuit(3).room);
    TEST_ASSERT_EQUAL_FLOAT(47, f.heating.circuit(3).humidity);
    TEST_ASSERT_TRUE(f.write("thermostat", "hc3.remotetemp", -1.0f));
    f.run(12000);
    TEST_ASSERT_TRUE(std::isnan(f.heating.circuit(3).room));
}

void test_demo_keeps_real_settings() {
    RamStore real;
    strcpy(real.value.gatewayHost, "ems-esp.local");
    strcpy(real.value.gatewayKey, "geheim");
    real.value.circuit = 2;
    real.value.demo    = 1;
    DemoStore store(real);
    store.begin();

    Settings s = store.load();
    TEST_ASSERT_EQUAL_STRING(DemoStore::kHost, s.gatewayHost);
    TEST_ASSERT_EQUAL_STRING(DemoStore::kHost, s.gatewayKey);
    TEST_ASSERT_EQUAL(0, s.circuit);
    s.circuit    = 3;
    s.brightness = 40;
    TEST_ASSERT_TRUE(store.save(s));
    TEST_ASSERT_EQUAL(3, store.load().circuit);
    TEST_ASSERT_EQUAL(2, real.value.circuit);
    TEST_ASSERT_EQUAL(40, real.value.brightness);
    TEST_ASSERT_EQUAL_STRING("ems-esp.local", real.value.gatewayHost);
    TEST_ASSERT_EQUAL_STRING("geheim", real.value.gatewayKey);
    TEST_ASSERT_FALSE(store.restartNeeded());

    s      = store.load();
    s.demo = 0;
    TEST_ASSERT_TRUE(store.save(s));
    TEST_ASSERT_TRUE(store.restartNeeded());
    TEST_ASSERT_EQUAL_STRING("ems-esp.local", real.value.gatewayHost);

    DemoStore chosen(real); // vorgewählter Heizkreis, bleibt aus den echten Einstellungen heraus
    real.value.demo = 1;
    chosen.begin(1);
    TEST_ASSERT_EQUAL(1, chosen.load().circuit);
    TEST_ASSERT_EQUAL(2, real.value.circuit);
}

void test_real_gateway_ends_the_demo() {
    RamStore real;
    real.value.demo = 1;
    DemoStore store(real);
    store.begin();
    Settings s = store.load();
    strcpy(s.gatewayHost, "192.0.2.1");
    TEST_ASSERT_TRUE(store.save(s)); // ohne Schlüssel
    TEST_ASSERT_EQUAL(0, real.value.demo);
    TEST_ASSERT_EQUAL_STRING("192.0.2.1", real.value.gatewayHost);
    TEST_ASSERT_EQUAL_STRING("", real.value.gatewayKey);
    TEST_ASSERT_TRUE(store.restartNeeded());
}

void test_reset_ends_the_demo() {
    RamStore real;
    real.value.demo    = 1;
    real.value.circuit = 2;
    strcpy(real.value.gatewayHost, "ems-esp.local");
    DemoStore store(real);
    store.begin();
    TEST_ASSERT_TRUE(store.save(Settings{}));
    TEST_ASSERT_EQUAL(0, real.value.circuit);
    TEST_ASSERT_EQUAL_STRING("", real.value.gatewayHost);
    TEST_ASSERT_TRUE(store.restartNeeded());
}

} // namespace

void run_demo_tests() {
    RUN_TEST(test_demo_plant_is_recognised);
    RUN_TEST(test_demo_lists_are_complete);
    RUN_TEST(test_demo_room_follows_the_wish);
    RUN_TEST(test_demo_changes_the_program);
    RUN_TEST(test_demo_heats_water_once);
    RUN_TEST(test_demo_accepts_the_display_as_room_unit);
    RUN_TEST(test_demo_keeps_real_settings);
    RUN_TEST(test_real_gateway_ends_the_demo);
    RUN_TEST(test_reset_ends_the_demo);
}
