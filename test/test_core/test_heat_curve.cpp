// Lernende Heizkurve: Auslesen der Kurvenwerte und Vorschläge gegen ein simuliertes Haus
#include <unity.h>

#include <cmath>
#include <string>

#include "HeatCurveLearner.h"
#include "MockEmsEspRestServer.h"

using namespace core;

namespace {

using Status = CurveAdvice::Status;
using Reason = CurveAdvice::Reason;
using Value  = CurveAdvice::Value;

constexpr uint32_t kStart = 20000u * 86400u + 12u * 3600u; // mittags

HeatCurveReading radiators() {
    HeatCurveReading r;
    r.mode       = CurveMode::Weather;
    r.design     = 55;
    r.designMin  = 0; // so meldet es ein RC300
    r.designMax  = 254;
    r.offset     = 0;
    r.offsetMin  = -126;
    r.offsetMax  = 126;
    r.maxFlow    = 75;
    r.flowTarget = 40;
    r.roomTarget = 21;
    return r;
}

/// Lässt Tage im 5-Minuten-Takt ablaufen. "error" liefert je Tag die Raumabweichung (Ist minus Soll).
struct House {
    HeatCurveLearner learner;
    HeatCurveReading reading = radiators();
    uint32_t         now     = kStart;

    template <typename F>
    void days(int count, F && step) {
        for (int day = 0; day < count; day++) {
            for (int i = 0; i < 288; i++, now += 300) {
                float room = reading.roomTarget;
                step(day, i, room);
                learner.update(now, room, reading);
            }
        }
        // Ein paar Minuten in den Nachmittag, damit die letzte Nacht abgeschlossen ist
        learner.update(now, reading.roomTarget, reading);
    }
    /// Jede Nacht gleiche Außentemperatur und Abweichung
    void constant(int count, float outdoor, float error) {
        days(count, [&](int, int, float & room) {
            reading.outdoor = outdoor;
            room += error;
        });
    }
};

void expect(const CurveAdvice & a, Status status, Value value = Value::None, float proposed = NAN) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(status), static_cast<int>(a.status));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(value), static_cast<int>(a.value));
    if (!std::isnan(proposed)) {
        TEST_ASSERT_EQUAL_FLOAT(proposed, a.proposed);
    }
}

void test_needs_five_nights() {
    House h;
    h.constant(4, 2, -0.8f);
    expect(h.learner.advice(), Status::Collecting);
    TEST_ASSERT_EQUAL(4, h.learner.advice().nights);
    h.constant(1, 2, -0.8f);
    expect(h.learner.advice(), Status::Suggest, Value::Offset, 1);
}

void test_too_warm_lowers_offset_and_good_curve_stays() {
    House warm;
    warm.constant(6, 5, 0.6f);
    expect(warm.learner.advice(), Status::Suggest, Value::Offset, -1);
    House good;
    good.constant(6, 5, 0.1f);
    expect(good.learner.advice(), Status::Fits);
}

// Nur bei Kälte zu kühl: Die Kurve ist zu flach, die Verschiebung würde milde Tage überheizen.
void test_error_growing_with_cold_changes_design() {
    House h;
    h.days(7, [&](int day, int, float & room) {
        h.reading.outdoor = 8.0f - 2.0f * day;
        room -= 0.1f * day * 1.5f;
    });
    expect(h.learner.advice(), Status::Suggest, Value::Design, 56);
}

// Nur bei mildem Wetter zu warm: Hier hilft erst die Verschiebung.
void test_error_in_mild_weather_changes_offset() {
    House h;
    h.days(7, [&](int day, int, float & room) {
        h.reading.outdoor = 10.0f - 2.0f * day;
        room += 0.15f * (6 - day);
    });
    expect(h.learner.advice(), Status::Suggest, Value::Offset, -1);
}

void test_single_storm_night_is_ignored_and_chaos_is_unclear() {
    House storm;
    storm.days(7, [&](int day, int, float & room) {
        storm.reading.outdoor = 3;
        room += day == 3 ? -2.5f : 0.0f;
    });
    expect(storm.learner.advice(), Status::Fits);
    House chaos;
    chaos.days(8, [&](int day, int, float & room) {
        chaos.reading.outdoor = 3;
        room += day % 2 ? 0.9f : -0.9f;
    });
    expect(chaos.learner.advice(), Status::Unclear);
}

// Nachts abgesenkt: Der Raum kühlt aus und ist lange wärmer als das neue Soll. Das ist kein Fehler der Kurve.
void test_night_setback_is_not_a_wrong_curve() {
    House h;
    h.days(8, [&](int, int i, float & room) {
        const bool night     = i >= 120 && i < 204; // 22 bis 5 Uhr
        h.reading.outdoor    = 3;
        h.reading.roomTarget = night ? 17 : 21;
        h.reading.flowTarget = night ? 0 : 40; // Regler schaltet ab, bis der Raum das Absenk-Soll erreicht
        room                 = night ? 21 - (i - 120) * 0.02f : 21;
    });
    // Gezählt wird nur die Stunde vor der Absenkung, und da stimmt die Temperatur.
    expect(h.learner.advice(), Status::Fits);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0, h.learner.advice().needCold);
}

// Gut gedämmt: Der Raum kühlt so langsam aus, dass er ruhig wirkt, und der Regler heizt mit abgesenktem Vorlauf weiter.
void test_slow_house_with_setback_is_not_a_wrong_curve() {
    const auto advice = [](float error) {
        House h;
        h.days(8, [&](int, int i, float & room) {
            const bool night     = i >= 120 && i < 204; // 22 bis 5 Uhr
            h.reading.outdoor    = 3;
            h.reading.roomTarget = night ? 18 : 21;
            h.reading.flowTarget = night ? 34 : 40;
            room                 = 21 + error - (night ? (i - 120) * 0.005f : 0); // 0,06 K je Stunde
        });
        return h.learner.advice();
    };
    expect(advice(0), Status::Fits);
    expect(advice(-0.8f), Status::Suggest, Value::Offset, 1); // vor der Absenkung zu kühl zählt weiterhin
}

// Ofen, Sonne im Mauerwerk oder offenes Fenster: Der Raum ändert sich noch, obwohl das Soll gleich bleibt.
void test_drifting_room_is_not_counted() {
    House h;
    h.days(6, [&](int, int i, float & room) {
        h.reading.outdoor = 3;
        room += 2.0f - 0.0125f * ((i + 144) % 288); // 0,15 K je Stunde, Sprung nur mittags
    });
    TEST_ASSERT_EQUAL(0, h.learner.advice().nights);
}

// Der Regler gleicht über den Raumeinfluss schon aus. Der Raum stimmt, die Kurve trotzdem nicht.
void test_room_influence_counts_as_missing_heat() {
    House h;
    h.reading.roomControl = 3;
    h.constant(6, 2, 0);
    expect(h.learner.advice(), Status::Suggest, Value::Offset, 1);
}

void test_unusable_readings_are_not_learned() {
    const auto nights = [](auto change) {
        House h;
        h.reading.outdoor = 3;
        change(h);
        h.days(6, [&](int, int, float & room) { room -= 1; });
        return h.learner.advice().nights;
    };
    TEST_ASSERT_EQUAL(6, nights([](House &) {}));
    TEST_ASSERT_EQUAL(0, nights([](House & h) { h.reading.boost = true; }));
    TEST_ASSERT_EQUAL(0, nights([](House & h) { h.reading.flowTarget = 0; }));
    TEST_ASSERT_EQUAL(0, nights([](House & h) { h.reading.flowTarget = NAN; }));
    TEST_ASSERT_EQUAL(0, nights([](House & h) { h.reading.flowTarget = 75; })); // am Anschlag
    TEST_ASSERT_EQUAL(0, nights([](House & h) { h.reading.outdoor = NAN; }));
    TEST_ASSERT_EQUAL(0, nights([](House & h) { h.reading.outdoor = 16; }));
    TEST_ASSERT_EQUAL(0, nights([](House & h) { h.reading.roomTarget = NAN; }));
}

void test_missing_room_or_clock_learns_nothing() {
    HeatCurveLearner learner;
    HeatCurveReading reading = radiators();
    reading.outdoor          = 3;
    for (int i = 0; i < 288 * 7; i++) {
        learner.update(kStart + i * 300, NAN, reading);
        learner.update(0, 20, reading); // Uhr nicht gestellt
    }
    TEST_ASSERT_EQUAL(0, learner.advice().nights);
}

void test_modes_without_curve_rest_with_reason() {
    const struct {
        CurveMode mode;
        Reason    reason;
    } cases[] = {{CurveMode::Room, Reason::RoomControlled}, // kälteste Außentemperatur unbekannt
                 {CurveMode::Other, Reason::OtherControlMode}, {CurveMode::Off, Reason::HeatingOff}};
    for (const auto & c : cases) {
        House h;
        h.reading.mode = c.mode;
        h.constant(1, 3, -1);
        expect(h.learner.advice(), Status::Resting);
        TEST_ASSERT_TRUE(h.learner.advice().reason == c.reason);
    }
    House none;
    none.reading.design = none.reading.offset = NAN;
    none.constant(1, 3, -1);
    TEST_ASSERT_TRUE(none.learner.advice().reason == Reason::NoCurveValues);
}

// ---- Raumgeführt: passende Kurve für eine Umstellung ----

/// Vorlauf, den ein Haus mit dieser Auslegungstemperatur bei -14 °C braucht. Gerechnet wie in EMS-ESP.
float neededFlow(float design, float room, float outdoor, bool floor) {
    return room + (design - 21) * std::pow((room - outdoor) / 35.0f, 1 / (floor ? 1.1f : 1.15f));
}

House roomControlled(float needed, bool floor, float warmest, int days = 7) {
    House h;
    h.reading.mode       = CurveMode::Room;
    h.reading.floor      = floor;
    h.reading.minOutdoor = -14;
    h.reading.design     = floor ? 45 : 50;
    h.reading.offset     = -2;
    h.days(days, [&](int day, int, float &) {
        h.reading.outdoor    = warmest - 1.5f * day;
        h.reading.flowTarget = neededFlow(needed, h.reading.roomTarget, h.reading.outdoor, floor);
    });
    return h;
}

void test_room_controlled_finds_curve_for_switching() {
    for (const bool floor : {false, true}) {
        const float       needed = floor ? 38 : 57;
        const CurveAdvice a      = roomControlled(needed, floor, 6).learner.advice();
        expect(a, Status::SwitchCurve, Value::Design, needed);
        TEST_ASSERT_TRUE(a.reason == Reason::RoomControlled);
        TEST_ASSERT_EQUAL_FLOAT(floor ? 45 : 50, a.current);
        TEST_ASSERT_EQUAL_FLOAT(0, a.offset);
    }
}

// Fußboden hat eine andere Krümmung. Das zeigt sich, wenn von milderen Nächten hochgerechnet wird.
void test_room_controlled_floor_uses_own_shape() {
    House h;
    h.reading.mode       = CurveMode::Room;
    h.reading.floor      = true;
    h.reading.minOutdoor = -14;
    h.reading.flowTarget = neededFlow(58, 21, 3, true);
    h.constant(6, 3, 0);
    expect(h.learner.advice(), Status::SwitchCurve, Value::Design, 58);
}

void test_room_controlled_other_setpoint_gives_same_curve() {
    House h;
    h.reading.mode       = CurveMode::Room;
    h.reading.minOutdoor = -14;
    h.reading.roomTarget = 19;
    h.reading.outdoor    = 0;
    h.reading.flowTarget = neededFlow(57, 19, 0, false);
    h.constant(6, 0, 0);
    expect(h.learner.advice(), Status::SwitchCurve, Value::Design, 57);
}

void test_room_controlled_waits_for_nights_and_cold() {
    const CurveAdvice few = roomControlled(57, false, 3, 4).learner.advice();
    expect(few, Status::Collecting);
    TEST_ASSERT_TRUE(few.reason == Reason::RoomControlled);
    const CurveAdvice mild = roomControlled(57, false, 13, 6).learner.advice(); // kälteste Nacht 5,5 °C
    expect(mild, Status::NeedsCold);
    TEST_ASSERT_TRUE(mild.reason == Reason::RoomControlled);
}

void test_room_controlled_contradiction_and_limits() {
    House h;
    h.reading.mode       = CurveMode::Room;
    h.reading.minOutdoor = -14;
    h.days(8, [&](int day, int, float &) {
        h.reading.outdoor    = 0;
        h.reading.flowTarget = day % 2 ? 30 : 50;
    });
    expect(h.learner.advice(), Status::Unclear);
    expect(roomControlled(70, true, 6).learner.advice(), Status::LimitReached, Value::Design);
    expect(roomControlled(26, true, 6).learner.advice(), Status::LimitReached, Value::Design);
}

void test_room_controlled_without_needed_values_rests() {
    House h              = roomControlled(57, false, 6);
    h.reading.minOutdoor = NAN;
    h.learner.update(h.now += 300, 21, h.reading);
    expect(h.learner.advice(), Status::Resting);
    TEST_ASSERT_TRUE(h.learner.advice().reason == Reason::RoomControlled);
    House none;
    none.reading.mode       = CurveMode::Room;
    none.reading.minOutdoor = -14;
    none.reading.design     = NAN;
    none.constant(6, 0, 0);
    expect(none.learner.advice(), Status::Resting);
}

// Nach der Umstellung gelten die Nächte aus dem Raumbetrieb nicht mehr
void test_switching_to_weather_starts_over() {
    House h        = roomControlled(57, false, 6);
    h.reading.mode = CurveMode::Weather; // Kurvenwerte bleiben gleich, die alten Nächte zählen trotzdem nicht
    h.constant(1, 0, 0);
    TEST_ASSERT_TRUE(h.learner.advice().reason == Reason::None);
    TEST_ASSERT_TRUE(h.learner.advice().nights <= 1);
    h.constant(6, 0, 0);
    expect(h.learner.advice(), Status::Fits);
}

// Junkers FW: nur Auslegungstemperatur, Regelungsart unbekannt
void test_controller_without_offset() {
    House cold;
    cold.reading.mode   = CurveMode::Unknown;
    cold.reading.offset = NAN;
    cold.constant(6, -3, -0.8f);
    expect(cold.learner.advice(), Status::Suggest, Value::Design, 56);
    House mild; // passt bei Kälte, nur mildes Wetter ist zu warm: über die Steilheit nicht lösbar
    mild.reading.offset = NAN;
    mild.days(7, [&](int day, int, float & room) {
        mild.reading.outdoor = 10.0f - 2.0f * day;
        room += 0.15f * (6 - day);
    });
    expect(mild.learner.advice(), Status::NotAdjustable);
}

void test_following_advice_starts_over_and_stops_at_limit() {
    House h;
    for (int step = 1; step <= 3; step++) {
        h.constant(7, 2, -0.9f);
        expect(h.learner.advice(), Status::Suggest, Value::Offset, static_cast<float>(step));
        h.reading.offset = static_cast<float>(step);
        h.constant(1, 2, -0.9f); // Nacht direkt nach der Änderung zählt nicht
        expect(h.learner.advice(), Status::Collecting);
        TEST_ASSERT_EQUAL(0, h.learner.advice().nights);
    }
    h.constant(7, 2, -0.9f);
    expect(h.learner.advice(), Status::LimitReached, Value::Offset);
    // Eine eigene Einstellung der Person setzt den Bezug neu
    h.reading.offset = 5;
    h.constant(8, 2, -0.9f);
    expect(h.learner.advice(), Status::Suggest, Value::Offset, 6);
}

void test_range_of_controller_and_max_flow_limit() {
    House rc35;
    rc35.reading.offset    = 5;
    rc35.reading.offsetMin = -5;
    rc35.reading.offsetMax = 5;
    rc35.constant(6, 2, -0.9f);
    expect(rc35.learner.advice(), Status::LimitReached, Value::Offset);
    House capped;
    capped.reading.offset  = NAN;
    capped.reading.maxFlow = 55;
    capped.constant(6, 2, -0.9f);
    expect(capped.learner.advice(), Status::LimitReached, Value::Design);
}

// Nach einem Neustart des Gateways stimmen Werte kurz nicht oder fehlen
void test_short_glitch_keeps_nights() {
    House h;
    h.constant(6, 2, -0.9f);
    HeatCurveReading glitch = h.reading;
    glitch.design           = 75;
    h.learner.update(h.now += 300, 21, glitch);
    h.learner.update(h.now += 300, 21, glitch);
    h.learner.update(h.now += 300, 21, h.reading);
    TEST_ASSERT_EQUAL(6, h.learner.advice().nights);
}

void test_floor_heating_needs_longer_rest() {
    const auto run = [](bool floor) {
        House h;
        h.reading.floor = floor;
        h.days(6, [&](int, int i, float &) {
            h.reading.outdoor    = 3;
            h.reading.roomTarget = i >= 144 ? 20 : 21; // ab Mitternacht neues Soll, Zählzeit endet um 6 Uhr
        });
        return h.learner.advice().nights;
    };
    TEST_ASSERT_EQUAL(6, run(false));
    // Radiatoren zählen ab 3 Uhr. Fußboden zählt nur vor Mitternacht, dort seit 6 Stunden gleich.
    House h;
    h.reading.floor = true;
    h.days(6, [&](int, int i, float &) {
        h.reading.outdoor    = 3;
        h.reading.roomTarget = i >= 100 ? 20 : 21; // ab 20:20 Uhr
    });
    TEST_ASSERT_EQUAL(6, h.learner.advice().nights); // ab 2:20 Uhr
    House late;
    late.reading.floor = true;
    late.days(6, [&](int, int i, float &) {
        late.reading.outdoor    = 3;
        late.reading.roomTarget = i >= 100 && i < 150 ? 20 : 21; // zwei Wechsel in der Nacht
    });
    TEST_ASSERT_EQUAL(0, late.learner.advice().nights);
}

void test_state_survives_restart() {
    House h;
    h.constant(6, 2, -0.9f);
    TEST_ASSERT_TRUE(h.learner.takeChanged());
    TEST_ASSERT_FALSE(h.learner.takeChanged());
    TEST_ASSERT_TRUE(sizeof(HeatCurveLearner::State) <= 128);
    TEST_ASSERT_TRUE(sizeof(HeatCurveLearner) <= 512);

    HeatCurveLearner restarted;
    restarted.restore(h.learner.state());
    restarted.update(h.now + 300, 21, h.reading);
    expect(restarted.advice(), Status::Suggest, Value::Offset, 1);

    HeatCurveLearner::State damaged = h.learner.state();
    damaged.count                   = 200;
    HeatCurveLearner fresh;
    fresh.restore(damaged);
    expect(fresh.advice(), Status::Collecting);
    damaged         = h.learner.state();
    damaged.version = 99;
    fresh.restore(damaged);
    expect(fresh.advice(), Status::Collecting);
}

void test_old_nights_and_wrong_clock_are_dropped() {
    House h;
    h.constant(6, 2, -0.9f);
    h.reading.flowTarget = 0; // Sommer
    h.constant(40, 2, 0);
    TEST_ASSERT_EQUAL(0, h.learner.advice().nights);
    House back;
    back.constant(6, 2, -0.9f);
    back.now -= 300u * 86400u;
    back.learner.update(back.now, 21, back.reading);
    TEST_ASSERT_EQUAL(0, back.learner.advice().nights);
}

// ---- Auslesen ----

std::string entity(const char * name, const char * value, const char * extra = R"("type":"number")") {
    return std::string("\"") + name + R"(":{"name":"x","value":)" + value + "," + extra + R"(,"readable":true,"writeable":true})";
}

struct Gateway {
    MockEmsEspRestServer mock;
    EmsEspRestClient     client{mock, "test-key", WritePolicy::Production};
    HeatCurveReading     reading;

    ApiStatus read(uint8_t hc, const std::string & entities, bool fahrenheit = false) {
        mock.entityLists["thermostat/hc" + std::to_string(hc) + "/entities"] = "{" + entities + "}";
        const ApiStatus status = readHeatCurve(client, hc, fahrenheit, reading);
        TEST_ASSERT_EQUAL(0, mock.postCount());
        TEST_ASSERT_EQUAL(0, mock.busWrites.size());
        return status;
    }
};

const char * const kModesDe = R"("type":"enum","enum":["Wetter kompensiert","Basispunkt Außentemp.","n/a","Raum","Leistung","konstant"])";
const char * const kTypesDe = R"("type":"enum","enum":["aus","Heizkörper","Konvektor","Fussboden"])";

void test_reads_curve_of_second_circuit_in_german() {
    Gateway g;
    g.mock.values["thermostat/dampedoutdoortemp"] = "7.2";
    TEST_ASSERT_TRUE(g.read(2, entity("designtemp", "45", R"("type":"number","min":0,"max":254)") + "," + entity("offsettemp", "-1") + ","
                                   + entity("controlmode", "\"Basispunkt Außentemp.\"", kModesDe) + "," + entity("heatingtype", "\"Fussboden\"", kTypesDe)
                                   + "," + entity("seltemp", "22") + "," + entity("currtemp", "21.4") + "," + entity("targetflowtemp", "31")
                                   + "," + entity("minflowtemp", "null"))
                     == ApiStatus::Ok);
    TEST_ASSERT_TRUE(g.reading.mode == CurveMode::Weather);
    TEST_ASSERT_TRUE(g.reading.floor);
    TEST_ASSERT_EQUAL_FLOAT(45, g.reading.design);
    TEST_ASSERT_EQUAL_FLOAT(254, g.reading.designMax);
    TEST_ASSERT_EQUAL_FLOAT(-1, g.reading.offset);
    TEST_ASSERT_EQUAL_FLOAT(21.4f, g.reading.room);
    TEST_ASSERT_EQUAL_FLOAT(31, g.reading.flowTarget);
    TEST_ASSERT_EQUAL_FLOAT(7.2f, g.reading.outdoor);
    TEST_ASSERT_TRUE(std::isnan(g.reading.minFlow));
    TEST_ASSERT_TRUE(std::isnan(g.reading.roomControl));
}

void test_control_mode_by_position() {
    const char * const rc35    = R"("type":"enum","enum":["outdoor","room"])";
    const char * const junkers = R"("type":"enum","enum":["off","unmixed","unmixed IPM","mixed"])";
    const struct {
        const char * value;
        const char * options;
        CurveMode    expected;
    } cases[] = {
        {"\"Wetter kompensiert\"", kModesDe, CurveMode::Weather},
        {"\"Raum\"", kModesDe, CurveMode::Room},
        {"\"konstant\"", kModesDe, CurveMode::Other},
        {"3", kModesDe, CurveMode::Room}, // Gateway auf Zahlen statt Texte gestellt
        {"9", kModesDe, CurveMode::Unknown},
        {"null", kModesDe, CurveMode::Unknown},
        {"\"outdoor\"", rc35, CurveMode::Weather},
        {"\"room\"", rc35, CurveMode::Room},
        {"\"off\"", junkers, CurveMode::Off},
        {"\"mixed\"", junkers, CurveMode::Unknown},
    };
    for (const auto & c : cases) {
        Gateway g;
        TEST_ASSERT_TRUE(g.read(1, entity("controlmode", c.value, c.options)) == ApiStatus::Ok);
        TEST_ASSERT_TRUE_MESSAGE(g.reading.mode == c.expected, c.value);
    }
}

void test_heating_type_off_and_junkers_floor() {
    const char * const junkers = R"("type":"enum","enum":["off","curve","radiator","convector","floor"])";
    Gateway            g;
    TEST_ASSERT_TRUE(g.read(1, entity("heatingtype", "\"floor\"", junkers)) == ApiStatus::Ok);
    TEST_ASSERT_TRUE(g.reading.floor);
    TEST_ASSERT_TRUE(g.read(1, entity("heatingtype", "\"convector\"", junkers)) == ApiStatus::Ok);
    TEST_ASSERT_FALSE(g.reading.floor);
    TEST_ASSERT_TRUE(g.read(1, entity("heatingtype", "\"aus\"", kTypesDe) + "," + entity("controlmode", "\"Wetter kompensiert\"", kModesDe))
                     == ApiStatus::Ok);
    TEST_ASSERT_TRUE(g.reading.mode == CurveMode::Off);
}

void test_fahrenheit_and_boiler_outdoor_sensor() {
    Gateway g;
    g.mock.values["boiler/outdoortemp"] = "41";
    TEST_ASSERT_TRUE(g.read(1, entity("designtemp", "131") + "," + entity("offsettemp", "-3.6") + "," + entity("currtemp", "69.8"), true)
                     == ApiStatus::Ok);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 55, g.reading.design);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -2, g.reading.offset);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 21, g.reading.room);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5, g.reading.outdoor);
}

void test_coldest_outdoor_is_read_only_when_room_controlled() {
    Gateway g;
    g.mock.values["thermostat/minexttemp"] = "-14";
    TEST_ASSERT_TRUE(g.read(1, entity("controlmode", "\"Raum\"", kModesDe)) == ApiStatus::Ok);
    TEST_ASSERT_EQUAL_FLOAT(-14, g.reading.minOutdoor);
    TEST_ASSERT_TRUE(g.read(1, entity("controlmode", "\"Wetter kompensiert\"", kModesDe)) == ApiStatus::Ok);
    TEST_ASSERT_TRUE(std::isnan(g.reading.minOutdoor));
    Gateway missing;
    TEST_ASSERT_TRUE(missing.read(1, entity("controlmode", "\"Raum\"", kModesDe)) == ApiStatus::Ok);
    TEST_ASSERT_TRUE(std::isnan(missing.reading.minOutdoor));
}

void test_read_errors() {
    Gateway g;
    TEST_ASSERT_TRUE(readHeatCurve(g.client, 0, false, g.reading) == ApiStatus::InvalidArgument);
    TEST_ASSERT_TRUE(readHeatCurve(g.client, 9, false, g.reading) == ApiStatus::InvalidArgument);
    g.mock.offline = -1;
    TEST_ASSERT_TRUE(readHeatCurve(g.client, 1, false, g.reading) == ApiStatus::TransportError);
}

} // namespace

void run_heat_curve_tests() {
    RUN_TEST(test_needs_five_nights);
    RUN_TEST(test_too_warm_lowers_offset_and_good_curve_stays);
    RUN_TEST(test_error_growing_with_cold_changes_design);
    RUN_TEST(test_error_in_mild_weather_changes_offset);
    RUN_TEST(test_single_storm_night_is_ignored_and_chaos_is_unclear);
    RUN_TEST(test_night_setback_is_not_a_wrong_curve);
    RUN_TEST(test_slow_house_with_setback_is_not_a_wrong_curve);
    RUN_TEST(test_drifting_room_is_not_counted);
    RUN_TEST(test_room_influence_counts_as_missing_heat);
    RUN_TEST(test_unusable_readings_are_not_learned);
    RUN_TEST(test_missing_room_or_clock_learns_nothing);
    RUN_TEST(test_modes_without_curve_rest_with_reason);
    RUN_TEST(test_room_controlled_finds_curve_for_switching);
    RUN_TEST(test_room_controlled_floor_uses_own_shape);
    RUN_TEST(test_room_controlled_other_setpoint_gives_same_curve);
    RUN_TEST(test_room_controlled_waits_for_nights_and_cold);
    RUN_TEST(test_room_controlled_contradiction_and_limits);
    RUN_TEST(test_room_controlled_without_needed_values_rests);
    RUN_TEST(test_switching_to_weather_starts_over);
    RUN_TEST(test_controller_without_offset);
    RUN_TEST(test_following_advice_starts_over_and_stops_at_limit);
    RUN_TEST(test_range_of_controller_and_max_flow_limit);
    RUN_TEST(test_short_glitch_keeps_nights);
    RUN_TEST(test_floor_heating_needs_longer_rest);
    RUN_TEST(test_state_survives_restart);
    RUN_TEST(test_old_nights_and_wrong_clock_are_dropped);
    RUN_TEST(test_reads_curve_of_second_circuit_in_german);
    RUN_TEST(test_control_mode_by_position);
    RUN_TEST(test_heating_type_off_and_junkers_floor);
    RUN_TEST(test_fahrenheit_and_boiler_outdoor_sensor);
    RUN_TEST(test_coldest_outdoor_is_read_only_when_room_controlled);
    RUN_TEST(test_read_errors);
}
