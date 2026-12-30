#include <unity.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "EntityCatalog.h"
#include "app/history.h"
#include "ui/logic/chart_scale.h"
#include "ui/logic/connection.h"
#include "ui/logic/entity_rules.h"
#include "ui/logic/fault.h"
#include "ui/logic/pin_guard.h"
#include "ui/logic/schedule.h"
#include "ui/logic/texts.h"
#include "ui/logic/view_rules.h"

using namespace ui;

void setUp() {
}
void tearDown() {
}

namespace {

app::Item make(const char * name, const char * value, core::EntityType type = core::EntityType::Number, const char * unit = "", bool writable = true) {
    app::Item item{};
    snprintf(item.name, sizeof(item.name), "%s", name);
    snprintf(item.value, sizeof(item.value), "%s", value);
    snprintf(item.unit, sizeof(item.unit), "%s", unit);
    item.type     = type;
    item.writable = writable;
    return item;
}

app::Item withRange(app::Item item, float min, float max) {
    item.hasRange = true;
    item.min      = min;
    item.max      = max;
    return item;
}

void expectValue(const char * expected, const app::Item & item) {
    char text[80];
    formatValue(item, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(expected, text);
}

void expectLabel(const char * expected, const char * name, const char * label) {
    app::Item item = make(name, "1");
    snprintf(item.label, sizeof(item.label), "%s", label);
    char text[80];
    formatLabel(item, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(expected, text);
}

// --- Einordnung ---

void test_unknown_entities_stay_reachable() {
    const app::Item item = make("hc1.ganzneu", "3");
    TEST_ASSERT_TRUE(classify(item).group == Group::Other);
    TEST_ASSERT_FALSE(isVisible(item, Advanced));
    TEST_ASSERT_TRUE(isVisible(item, Expert));
    TEST_ASSERT_TRUE(editorFor(item) == Editor::Number);
}

void test_read_only_entities_are_never_editable() {
    const app::Item item = make("hc1.seltemp", "21", core::EntityType::Number, "°C", false);
    TEST_ASSERT_TRUE(classify(item).group == Group::Values);
    TEST_ASSERT_TRUE(editorFor(item) == Editor::None);
}

void test_remote_values_belong_to_the_remote_page() {
    for (const char * name : {"hc1.control", "hc1.remotetemp", "hc1.remotehum"}) {
        TEST_ASSERT_TRUE(editorFor(make(name, "1")) == Editor::None);
    }
}

void test_holiday_settings_are_visible_for_everyone() {
    TEST_ASSERT_TRUE(isVisible(make("absent", "", core::EntityType::Boolean), Standard));
    TEST_ASSERT_TRUE(isVisible(make("hc1.vacations3", "", core::EntityType::Text), Standard));
    TEST_ASSERT_TRUE(editorFor(make("hc1.holidays", "", core::EntityType::Text)) == Editor::DateRange);
    TEST_ASSERT_FALSE(isVisible(make("hc1.tempautotemp", ""), Standard)); // ohne Wert meist ohne Funktion
}

void test_ranges_are_narrowed_to_sensible_values() {
    const Range room = rangeFor(withRange(make("hc1.seltemp", "21", core::EntityType::Number, "°C"), 0, 127));
    TEST_ASSERT_EQUAL_FLOAT(5, room.low);
    TEST_ASSERT_EQUAL_FLOAT(30, room.high);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, room.step);
    const Range fahrenheit = rangeFor(withRange(make("hc1.seltemp", "70", core::EntityType::Number, "°F"), 32, 260));
    TEST_ASSERT_EQUAL_FLOAT(41, fahrenheit.low);
    TEST_ASSERT_EQUAL_FLOAT(86, fahrenheit.high);
    const Range water = rangeFor(withRange(make("dhw.seltemp", "55", core::EntityType::Number, "°C"), 0, 254));
    TEST_ASSERT_EQUAL_FLOAT(20, water.low);
    TEST_ASSERT_EQUAL_FLOAT(80, water.high);
    // Alles andere bleibt, wie das Gateway es meldet
    const Range design = rangeFor(withRange(make("hc1.designtemp", "55", core::EntityType::Number, "°C"), 0, 254));
    TEST_ASSERT_EQUAL_FLOAT(254, design.high);
}

void test_contradicting_range_falls_back_to_gateway() {
    const Range range = rangeFor(withRange(make("hc1.seltemp", "2", core::EntityType::Number, "°C"), 0, 3));
    TEST_ASSERT_EQUAL_FLOAT(0, range.low);
    TEST_ASSERT_EQUAL_FLOAT(3, range.high);
}

void test_off_value_differs_between_controllers() {
    float off;
    TEST_ASSERT_TRUE(offValue(withRange(make("hc1.tempautotemp", "-1"), -1, 30), off));
    TEST_ASSERT_EQUAL_FLOAT(-1, off);
    TEST_ASSERT_TRUE(offValue(withRange(make("hc1.tempautotemp", "0"), 0, 26), off));
    TEST_ASSERT_EQUAL_FLOAT(0, off);
    TEST_ASSERT_FALSE(offValue(withRange(make("hc1.seltemp", "21"), 0, 30), off));
}

// --- Texte ---

void test_values_are_readable() {
    expectValue("21,5 °C", make("hc1.seltemp", "21.5", core::EntityType::Number, "°C"));
    expectValue("55 °C", make("dhw.seltemp", "55.0", core::EntityType::Number, "°C"));
    expectValue("Aus", withRange(make("hc1.tempautotemp", "-1", core::EntityType::Number, "°C"), -1, 30));
    expectValue("02:00 Uhr", make("dhw.disinfecttime", "120", core::EntityType::Number, "min"));
    expectValue("An", make("dhw.onetime", "an", core::EntityType::Boolean));
    expectValue("Auto", make("hc1.mode", "auto", core::EntityType::Enum));
    expectValue("unbekannt", make("absent", "", core::EntityType::Boolean));
    expectValue("24.12. bis 01.01.27", make("hc1.holidays", "24.12.2026-01.01.2027", core::EntityType::Text));
    expectValue("keine", make("hc1.holidays", "00.00.2000-00.00.2000", core::EntityType::Text));
}

void test_switches_are_read_in_any_format() {
    for (const char * word : {"1", "true", "on", "AN", "aan", "zap", "włączono", "wł.", "AÇIK", "开", "ВКЛ."}) {
        TEST_ASSERT_TRUE_MESSAGE(core::isOn(word), word);
        TEST_ASSERT_FALSE_MESSAGE(core::isOff(word), word);
    }
    for (const char * word : {"0", "false", "off", "aus", "uit", "wyłączono", "KAPALI", "关", "изкл."}) {
        TEST_ASSERT_FALSE_MESSAGE(core::isOn(word), word);
        TEST_ASSERT_TRUE_MESSAGE(core::isOff(word), word);
    }
    TEST_ASSERT_FALSE(core::isOn(""));
    TEST_ASSERT_FALSE(core::isOff(""));
}

void expectCapital(const char * expected, const char * word) {
    char text[40];
    snprintf(text, sizeof(text), "%s", word);
    capitalize(text);
    TEST_ASSERT_EQUAL_STRING(expected, text);
}

void test_first_letter_becomes_a_capital_in_every_language() {
    expectCapital("Śnieg", "śnieg");
    expectCapital("Žádné", "žádné");
    expectCapital("Ľad", "ľad");
    expectCapital("Štart", "štart");
    expectCapital("Isıtma", "ısıtma");
    expectCapital("Éco", "éco");
    expectCapital("Őr", "őr");
    expectCapital("Ръчен", "ръчен");
    expectCapital("Нощен", "нощен");
    for (const char * word : {"Žádné", "Őr", "Нощен", "关", "÷", "8", ""}) {
        expectCapital(word, word);
    }
}

// --- Sprache des Displays ---

void test_language_changes_texts_and_formats() {
    setLanguage("en");
    expectValue("21.5 °C", make("hc1.seltemp", "21.5", core::EntityType::Number, "°C"));
    expectValue("02:00", make("dhw.disinfecttime", "120", core::EntityType::Number, "min"));
    expectValue("On", make("dhw.onetime", "an", core::EntityType::Boolean)); // Gateway deutsch, Display englisch
    expectValue("24/12 to 01/01/27", make("hc1.holidays", "24.12.2026-01.01.2027", core::EntityType::Text));
    expectValue("Manuell", make("hc1.mode", "manuell", core::EntityType::Enum)); // Auswahltexte bleiben, wie das Gateway sie nennt
    TEST_ASSERT_EQUAL_STRING("Comfort", modeName("comfort"));
    setLanguage("");
    TEST_ASSERT_EQUAL_STRING("Komfort", modeName("comfort"));
    setLanguage("xx");
    TEST_ASSERT_EQUAL_STRING("Komfort", modeName("comfort"));
}

void test_every_language_is_complete() {
    for (const Language & entry : kLanguages) {
        setLanguage(entry.code);
        for (size_t i = 0; i < static_cast<size_t>(Text::Count); i++) {
            TEST_ASSERT_NOT_NULL(tr(static_cast<Text>(i)));
            TEST_ASSERT_TRUE_MESSAGE(*tr(static_cast<Text>(i)), entry.code);
        }
        // Eine Speicherung in app::Settings darf nichts abschneiden.
        TEST_ASSERT_LESS_THAN(sizeof(app::Settings::language), strlen(entry.code));
        char line[96];
        app::HomeValues values;
        snprintf(values.mode, sizeof(values.mode), "auto");
        values.roomTarget     = 22.5f;
        values.untilNextPoint = values.overridden = true;
        programLine(values, nullptr, 0, NAN, line, sizeof(line));
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(line, tr(Text::UntilNext)), entry.code);
        expectValue(tr(Text::Off), make("dhw.onetime", "0", core::EntityType::Boolean));
    }
    setLanguage("");
}

void test_mode_off_is_known_in_the_language_of_the_gateway() {
    for (const char * off : {"off", "aus", "uit", "wyłączono", "vyp", "изкл."}) {
        app::HomeValues values;
        snprintf(values.mode, sizeof(values.mode), "%s", off);
        values.roomTarget = 20;
        char line[96];
        programLine(values, nullptr, 0, 21, line, sizeof(line));
        TEST_ASSERT_EQUAL_STRING_MESSAGE("", line, off); // sonst stünde dort "gilt dauerhaft"
    }
}

void test_dates_follow_the_pattern() {
    char text[16];
    formatDate({5, 1, 2027}, "Y.m.d.", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("2027.01.05.", text);
    formatDate({5, 1, 2027}, "d/m/y", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("05/01/27", text);
    char small[6];
    formatDate({5, 1, 2027}, "d.m.Y", small, sizeof(small)); // zu klein: gekürzt, nie über das Ende
    TEST_ASSERT_LESS_THAN(sizeof(small), strlen(small));
}

void test_labels_lose_the_circuit_prefix() {
    expectLabel("Betriebsart", "hc2.mode", "HK2 Betriebsart");
    expectLabel("Übernahme", "hc2.x", "HK2 übernahme");
    expectLabel("Abwesend", "absent", "Abwesend");
}

// --- Zeitprogramme ---

void test_day_schedule_is_read() {
    Schedule plan;
    TEST_ASSERT_TRUE(parseSchedule("tu 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco", plan));
    TEST_ASSERT_TRUE(plan.format == Schedule::Format::Day);
    TEST_ASSERT_EQUAL(1, plan.day);
    TEST_ASSERT_EQUAL(4, plan.count);
    TEST_ASSERT_EQUAL(330, plan.points[0].minutes);
    TEST_ASSERT_EQUAL_STRING("eco", plan.points[3].mode);
}

void test_short_and_absolute_forms_are_read() {
    Schedule plan;
    TEST_ASSERT_TRUE(parseSchedule("mo 05:00c 07:15e 11:00c 13:00e 17:00c 22:00o", plan));
    TEST_ASSERT_EQUAL(6, plan.count);
    TEST_ASSERT_EQUAL_STRING("comfort", plan.points[0].mode);
    TEST_ASSERT_EQUAL_STRING("off", plan.points[5].mode);
    TEST_ASSERT_TRUE(parseSchedule("mo 05:00=21.5 22:00=17.0", plan));
    TEST_ASSERT_EQUAL_STRING("21.5", plan.points[0].mode);
}

void test_single_point_schedule_is_read() {
    Schedule plan;
    TEST_ASSERT_TRUE(parseSchedule("05 tu 07:10 on", plan));
    TEST_ASSERT_TRUE(plan.format == Schedule::Format::Point);
    TEST_ASSERT_EQUAL(5, plan.number);
    TEST_ASSERT_EQUAL(430, plan.points[0].minutes);
    TEST_ASSERT_TRUE(parseSchedule("05 not_set", plan));
    TEST_ASSERT_EQUAL(0, plan.count);
}

void test_broken_schedules_are_rejected() {
    Schedule plan;
    for (const char * text : {"", "xx 05:00 eco", "mo 5:00 eco", "mo 05:00", "99 mo 05:00 on", "mo 1:c", "mo 05:00c 06:00c 07:00c 08:00c 09:00c 10:00c 11:00c"}) {
        TEST_ASSERT_FALSE_MESSAGE(parseSchedule(text, plan), text);
    }
}

void test_slots_are_written_one_by_one_and_empty_ones_cleared() {
    Schedule plan;
    char     text[32];
    TEST_ASSERT_TRUE(parseSchedule("we 06:00 comfort", plan));
    TEST_ASSERT_TRUE(formatPoint(plan, 0, text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("we 0 06:00 comfort", text);
    TEST_ASSERT_TRUE(formatPoint(plan, 5, text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("we 5 not_set", text);
    formatSelect(plan, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("we", text);
    TEST_ASSERT_TRUE(parseSchedule("07 sa 23:50 off", plan));
    TEST_ASSERT_TRUE(formatPoint(plan, 0, text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("07 sa 23:50 off", text);
}

void test_points_are_sorted_and_duplicates_found() {
    Schedule plan;
    TEST_ASSERT_TRUE(parseSchedule("mo 22:00 eco, 06:00 comfort", plan));
    TEST_ASSERT_FALSE(hasDuplicateTimes(plan));
    sortPoints(plan);
    TEST_ASSERT_EQUAL(360, plan.points[0].minutes);
    plan.points[1].minutes = 360;
    TEST_ASSERT_TRUE(hasDuplicateTimes(plan));
}

void test_dates_cross_month_and_year() {
    Date date = addDays({29, 12, 2026}, 7);
    TEST_ASSERT_EQUAL(5, date.day);
    TEST_ASSERT_EQUAL(1, date.month);
    TEST_ASSERT_EQUAL(2027, date.year);
    date = addDays({1, 3, 2028}, -1);
    TEST_ASSERT_EQUAL(29, date.day);
    date = dateFromTime(1798502400); // 29.12.2026
    TEST_ASSERT_EQUAL(29, date.day);
    TEST_ASSERT_EQUAL(2026, date.year);
}

void test_date_range_round_trip() {
    Date from;
    Date to;
    char text[24];
    TEST_ASSERT_TRUE(parseDateRange("24.12.2026-02.01.2027", from, to));
    formatDateRange(from, to, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("24.12.2026-02.01.2027", text);
    TEST_ASSERT_FALSE(parseDateRange("31.02.2027-01.03.2027", from, to));
    TEST_ASSERT_FALSE(parseDateRange("", from, to));
}

// --- Wochenprogramm ---

app::WeekProgram week(bool timesOnly = false) {
    app::WeekProgram out;
    out.timesOnly = timesOnly;
    out.editable  = true;
    for (auto & day : out.days) {
        day[0] = {330, app::WeekProgram::Comfort};
        day[1] = {480, app::WeekProgram::Eco};
        day[2] = {930, app::WeekProgram::Comfort};
        day[3] = {1320, app::WeekProgram::Eco};
    }
    return out;
}

constexpr uint32_t kTuesday = 1798502400; // 29.12.2026, 00:00

app::HomeValues home(const char * mode, bool untilNext, bool overridden) {
    app::HomeValues values;
    snprintf(values.mode, sizeof(values.mode), "%s", mode);
    values.roomTarget     = 21.5f;
    values.untilNextPoint = untilNext;
    values.overridden     = overridden;
    return values;
}

void expectLine(const char * expected, const app::HomeValues & values, const app::WeekProgram * program, uint32_t time, float changed = NAN) {
    char text[64];
    programLine(values, program, time, changed, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(expected, text);
}

void test_program_line_names_the_running_section() {
    const app::WeekProgram program = week();
    TEST_ASSERT_EQUAL(1, weekday(kTuesday));
    expectLine("Komfort bis 22:00", home("auto", true, false), &program, kTuesday + 17 * 3600);
    expectLine("Absenken bis 05:30", home("auto", true, false), &program, kTuesday + 60); // läuft seit Montag
    expectLine("Absenken bis Mi 05:30", home("auto", true, false), &program, kTuesday + 22 * 3600); // genau zum Schaltpunkt
    expectLine("", home("auto", true, false), &program, 0); // Uhr nicht gestellt
    const app::WeekProgram empty;
    expectLine("", home("auto", true, false), &empty, kTuesday);
}

void test_program_line_says_how_long_a_change_lasts() {
    const app::WeekProgram program = week();
    const uint32_t         time    = kTuesday + 17 * 3600;
    expectLine("22,5° bis 22:00", home("auto", true, false), &program, time, 22.5f);
    expectLine("21,5° bis 22:00", home("auto", true, true), &program, time); // auch am Regler geändert
    expectLine("22,5° bis zum nächsten Schaltpunkt", home("auto", true, false), nullptr, time, 22.5f); // RC35
    expectLine("", home("auto", false, false), nullptr, time, 22.5f); // Wirkung unklar: nichts behaupten
    expectLine("22,5° gilt dauerhaft", home("Manuell", false, false), &program, time, 22.5f);
    expectLine("Programm ruht", home("Manuell", false, false), &program, time);
    expectLine("Programm ruht", home("aus", false, false), &program, time, 22.5f);
    app::HomeValues vacation = home("auto", true, false);
    vacation.vacation        = true;
    expectLine("Urlaub, Programm ruht", vacation, &program, time);
}

void test_week_program_is_read_from_the_gateway() {
    JsonDocument     json;
    app::WeekProgram program;
    std::string      text = R"({"rc300":true,"absolute":false,"times_only":false,"complete":true,"days":[)";
    for (const char * day : {"mo", "tu", "we", "th", "fr", "sa", "su"}) {
        text += std::string(R"({"day":")") + day + R"(","points":[{"no":0,"minutes":330,"mode":"comfort"},{"no":3,"minutes":1320,"mode":"eco+"}]},)";
    }
    text.back() = ']';
    deserializeJson(json, text + "}");
    TEST_ASSERT_TRUE(app::parseWeekProgram(json, program));
    TEST_ASSERT_TRUE(program.editable);
    TEST_ASSERT_EQUAL(330, program.days[6][0].minutes);
    TEST_ASSERT_EQUAL(app::WeekProgram::kEmpty, program.days[6][1].minutes); // Lücken bleiben erhalten
    TEST_ASSERT_EQUAL(app::WeekProgram::EcoPlus, program.days[6][3].value);

    json["complete"] = false;
    TEST_ASSERT_FALSE(app::parseWeekProgram(json, program));
    json["complete"]                      = true;
    json["days"][2]["points"][0]["mode"] = "2A";
    TEST_ASSERT_TRUE(app::parseWeekProgram(json, program));
    TEST_ASSERT_FALSE(program.editable);
    json["days"][2]["points"][0]["no"] = 6;
    TEST_ASSERT_FALSE(app::parseWeekProgram(json, program));
}

void test_week_program_with_temperatures() {
    app::WeekProgram program;
    program.absolute    = true;
    program.days[1][0]  = {360, 43};
    const Schedule plan = fromWeek(program, 1);
    TEST_ASSERT_EQUAL_STRING("21.5", plan.points[0].mode);
    program.days[1][0] = {};
    toWeek(plan, program);
    TEST_ASSERT_EQUAL(43, program.days[1][0].value);
    expectLine("21,5° bis Di 06:00", home("auto", true, false), &program, kTuesday + 7 * 3600);
}

// Prüft wie set_rc300_switchtime: Nach jedem einzelnen Auftrag müssen die Uhrzeiten aufsteigen.
void expectOrderAccepted(const uint16_t (&from)[6], const uint16_t (&to)[6]) {
    Schedule before;
    before.format     = Schedule::Format::Day;
    before.fixedSlots = true;
    before.count      = 6;
    Schedule after    = before;
    for (int i = 0; i < 6; i++) {
        before.points[i].minutes = from[i];
        after.points[i].minutes  = to[i];
    }
    uint8_t       order[6];
    const uint8_t count = writeOrder(before, after, order);
    for (uint8_t n = 0; n < count; n++) {
        before.points[order[n]] = after.points[order[n]];
        uint16_t last           = 0;
        for (const SwitchPoint & point : before.points) {
            if (point.minutes != Schedule::kEmpty) {
                TEST_ASSERT_TRUE(last == 0 || point.minutes > last);
                last = point.minutes;
            }
        }
    }
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_EQUAL(to[i], before.points[i].minutes);
    }
}

void test_fixed_slots_are_written_in_an_accepted_order() {
    constexpr uint16_t e = Schedule::kEmpty;
    expectOrderAccepted({330, 480, 930, 1320, e, e}, {500, 600, 1330, 1400, e, e});
    expectOrderAccepted({500, 600, 1330, 1400, e, e}, {330, 480, 930, 1320, e, e});
    expectOrderAccepted({100, 200, 300, 400, 500, 600}, {150, 350, 360, 370, 700, 800});
    expectOrderAccepted({100, 200, 300, e, 500, 600}, {e, 50, 60, 70, 80, e});
    expectOrderAccepted({100, 200, 300, 400, 500, 600}, {100, 200, 300, 400, 500, 600});
}

void test_fixed_slots_stay_between_their_neighbours() {
    const Schedule plan = fromWeek(week(true), 0);
    uint16_t       low;
    uint16_t       high;
    TEST_ASSERT_EQUAL(6, plan.count);
    TEST_ASSERT_EQUAL_STRING("eco", plan.points[5].mode);
    TEST_ASSERT_TRUE(fixedRange(plan, 1, low, high));
    TEST_ASSERT_EQUAL(345, low);
    TEST_ASSERT_EQUAL(915, high);
    TEST_ASSERT_TRUE(fixedRange(plan, 5, low, high));
    TEST_ASSERT_EQUAL(1335, low);
    TEST_ASSERT_EQUAL(1425, high);
    char text[32];
    TEST_ASSERT_TRUE(formatPoint(plan, 5, text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("mo 5 not_set", text);
}

// --- Fachmann-PIN ---

void test_pin_unlock_expires_without_use() {
    PinGuard guard;
    TEST_ASSERT_TRUE(guard.isUnlocked("", 0)); // keine PIN vergeben
    TEST_ASSERT_FALSE(guard.isUnlocked("1234", 0));
    TEST_ASSERT_TRUE(guard.tryUnlock("1234", "1234", 1000));
    guard.touch(200000);
    TEST_ASSERT_TRUE(guard.isUnlocked("1234", 200000 + PinGuard::kUnlockMs - 1));
    TEST_ASSERT_FALSE(guard.isUnlocked("1234", 200000 + PinGuard::kUnlockMs));
    guard.touch(200000 + PinGuard::kUnlockMs + 1); // abgelaufen bleibt abgelaufen
    TEST_ASSERT_FALSE(guard.isUnlocked("1234", 200000 + PinGuard::kUnlockMs + 2));
}

void test_pin_locks_out_after_five_failures() {
    PinGuard guard;
    for (int i = 0; i < PinGuard::kMaxAttempts; i++) {
        TEST_ASSERT_FALSE(guard.tryUnlock("1234", "0000", 100));
    }
    TEST_ASSERT_TRUE(guard.isLockedOut(200));
    TEST_ASSERT_FALSE(guard.tryUnlock("1234", "1234", 200)); // auch die richtige wartet
    TEST_ASSERT_TRUE(guard.tryUnlock("1234", "1234", 100 + PinGuard::kLockoutMs));
}

void test_pin_survives_clock_overflow() {
    PinGuard guard;
    TEST_ASSERT_TRUE(guard.tryUnlock("1", "1", 0xFFFFFF00u));
    TEST_ASSERT_TRUE(guard.isUnlocked("1", 100));
}

core::SystemInfo plantWith(std::initializer_list<const char *> devices, uint8_t circuits) {
    core::SystemInfo info{};
    for (const char * device : devices) {
        snprintf(info.devices[info.deviceCount++].type, sizeof(info.devices[0].type), "%s", device);
    }
    info.heatingCircuits = circuits;
    return info;
}

void test_view_offers_only_what_the_plant_has() {
    const app::Settings all;
    TEST_ASSERT_EQUAL(0, visibleParts(plantWith({}, 0), false, all));
    TEST_ASSERT_EQUAL(PartGenerator | PartSystem | PartHoliday, availableParts(plantWith({"boiler", "thermostat"}, 1), false));
    TEST_ASSERT_EQUAL(PartGenerator | PartHotWater | PartCirculation, availableParts(plantWith({"heatpump"}, 0), true));
    TEST_ASSERT_EQUAL(PartSolar | PartSystem, availableParts(plantWith({"solar", "mixer", "gateway"}, 0), false));
}

void test_view_shows_new_devices_by_itself() {
    app::Settings settings;
    settings.hiddenParts    = PartHoliday;
    settings.hiddenCircuits = 0b0010;
    TEST_ASSERT_EQUAL(PartGenerator | PartSystem, visibleParts(plantWith({"boiler", "thermostat"}, 0b0011), false, settings));
    TEST_ASSERT_EQUAL(PartGenerator | PartSystem | PartSolar, visibleParts(plantWith({"boiler", "thermostat", "solar"}, 0b0011), false, settings));
    TEST_ASSERT_EQUAL(0b0001, visibleCircuits(plantWith({}, 0b0011), settings));
    TEST_ASSERT_EQUAL(0b0101, visibleCircuits(plantWith({}, 0b0111), settings));
}

void test_view_circuits_may_have_gaps() {
    TEST_ASSERT_EQUAL(3, countBits(0b10000101));
    TEST_ASSERT_EQUAL(1, circuitAt(0b10000101, 0));
    TEST_ASSERT_EQUAL(3, circuitAt(0b10000101, 1));
    TEST_ASSERT_EQUAL(8, circuitAt(0b10000101, 2));
    TEST_ASSERT_EQUAL(0, circuitAt(0b10000101, 3));
    TEST_ASSERT_EQUAL(0, circuitAt(0, 0));
    TEST_ASSERT_EQUAL(2, circuitOf("hc2.seltemp"));
    TEST_ASSERT_EQUAL(0, circuitOf("hc9.seltemp"));
    TEST_ASSERT_EQUAL(0, circuitOf("hc"));
    TEST_ASSERT_EQUAL(0, circuitOf(""));
}

void test_own_circuit_names() {
    app::Settings settings;
    snprintf(settings.circuitNames[7], sizeof(settings.circuitNames[7]), "Bad");
    TEST_ASSERT_EQUAL_STRING("Bad", ownCircuitName(settings, 8));
    TEST_ASSERT_EQUAL_STRING("", ownCircuitName(settings, 1));
    TEST_ASSERT_EQUAL_STRING("", ownCircuitName(settings, 0));
    TEST_ASSERT_EQUAL_STRING("", ownCircuitName(settings, 9));
}

void test_fault_codes_are_explained() {
    setLanguage("de");
    TEST_ASSERT_EQUAL(816, faultNumber("A01(816)"));
    TEST_ASSERT_EQUAL(227, faultNumber("6A 227"));
    TEST_ASSERT_EQUAL(0, faultNumber("A21"));
    TEST_ASSERT_EQUAL(0, faultNumber(""));
    TEST_ASSERT_EQUAL(0, faultNumber("A21 Fühler"));
    TEST_ASSERT_EQUAL_STRING(tr(Text::FaultBus), faultHelp("A01(816)"));
    TEST_ASSERT_EQUAL_STRING(tr(Text::FaultRoomSensor), faultHelp("A62(3092)"));
    TEST_ASSERT_EQUAL_STRING(tr(Text::FaultBurner), faultHelp("6A(227)"));
    TEST_ASSERT_EQUAL_STRING(tr(Text::FaultPressure), faultHelp("H07"));
    TEST_ASSERT_EQUAL_STRING(tr(Text::FaultService), faultHelp("H03(1017)"));
    TEST_ASSERT_EQUAL_STRING(tr(Text::FaultUnknown), faultHelp("A21 Fühler"));
    TEST_ASSERT_EQUAL_STRING(tr(Text::FaultUnknown), faultHelp("6C(228)"));
}

void test_chart_scale_covers_all_values() {
    for (float low = -30; low < 60; low += 0.7f) {
        for (float span = 0; span < 120; span += 1.3f) {
            const Scale scale = scaleFor(low, low + span);
            TEST_ASSERT_TRUE(scale.low <= low && scale.high() >= low + span);
        }
    }
    TEST_ASSERT_EQUAL_FLOAT(0.5f, scaleFor(20.1f, 20.9f).step);
}

void test_history_keeps_gaps_and_the_last_week() {
    static app::History history;
    float               values[app::History::kSeries];
    for (float & value : values) {
        value = NAN;
    }
    TEST_ASSERT_TRUE(std::isnan(history.at(app::History::Outdoor, 0)));
    for (size_t i = 0; i < app::History::kPoints + 5; i++) {
        values[app::History::Outdoor] = i % 2 ? NAN : static_cast<float>(i) / 10;
        history.push(values);
    }
    TEST_ASSERT_EQUAL(app::History::kPoints, history.size());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, (app::History::kPoints + 4) / 10.0f, history.at(app::History::Outdoor, 0));
    TEST_ASSERT_TRUE(std::isnan(history.at(app::History::Outdoor, 1)));
    TEST_ASSERT_TRUE(std::isnan(history.at(app::History::Outdoor, app::History::kPoints)));
    TEST_ASSERT_TRUE(std::isnan(history.at(app::History::kSeries, 0)));
}

void test_connection_blames_only_what_is_broken() {
    app::Settings settings;
    app::NetworkState network;
    const auto check = [&](ui::Health wifi, ui::Health gateway, app::Link link) {
        const ui::Connection found = ui::connectionOf(network, link, settings);
        TEST_ASSERT_EQUAL(wifi, found.wifi);
        TEST_ASSERT_EQUAL(gateway, found.gateway);
    };
    check(ui::Health::Off, ui::Health::Off, app::Link::NotConfigured);
    snprintf(settings.wifiSsid, sizeof(settings.wifiSsid), "Zuhause");
    check(ui::Health::Busy, ui::Health::Off, app::Link::WifiConnecting);
    check(ui::Health::Bad, ui::Health::Off, app::Link::WifiFailed); // über das Gateway ist dann nichts bekannt

    network.connected = true;
    network.rssi      = -60;
    check(ui::Health::Good, ui::Health::Busy, app::Link::WifiConnecting);
    check(ui::Health::Good, ui::Health::Off, app::Link::NotConfigured);
    check(ui::Health::Good, ui::Health::Bad, app::Link::GatewayUnreachable);
    check(ui::Health::Good, ui::Health::Bad, app::Link::Unauthorized);
    check(ui::Health::Good, ui::Health::Bad, app::Link::UnsupportedFirmware);
    check(ui::Health::Good, ui::Health::Good, app::Link::Online);
    network.rssi = -84;
    check(ui::Health::Weak, ui::Health::Good, app::Link::Online);

    settings.demo = 1; // die Simulation braucht weder WLAN noch Gateway
    network       = {};
    check(ui::Health::Off, ui::Health::Off, app::Link::Online);
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_unknown_entities_stay_reachable);
    RUN_TEST(test_read_only_entities_are_never_editable);
    RUN_TEST(test_remote_values_belong_to_the_remote_page);
    RUN_TEST(test_holiday_settings_are_visible_for_everyone);
    RUN_TEST(test_ranges_are_narrowed_to_sensible_values);
    RUN_TEST(test_contradicting_range_falls_back_to_gateway);
    RUN_TEST(test_off_value_differs_between_controllers);
    RUN_TEST(test_values_are_readable);
    RUN_TEST(test_switches_are_read_in_any_format);
    RUN_TEST(test_first_letter_becomes_a_capital_in_every_language);
    RUN_TEST(test_language_changes_texts_and_formats);
    RUN_TEST(test_every_language_is_complete);
    RUN_TEST(test_mode_off_is_known_in_the_language_of_the_gateway);
    RUN_TEST(test_dates_follow_the_pattern);
    RUN_TEST(test_labels_lose_the_circuit_prefix);
    RUN_TEST(test_day_schedule_is_read);
    RUN_TEST(test_short_and_absolute_forms_are_read);
    RUN_TEST(test_single_point_schedule_is_read);
    RUN_TEST(test_broken_schedules_are_rejected);
    RUN_TEST(test_slots_are_written_one_by_one_and_empty_ones_cleared);
    RUN_TEST(test_points_are_sorted_and_duplicates_found);
    RUN_TEST(test_dates_cross_month_and_year);
    RUN_TEST(test_date_range_round_trip);
    RUN_TEST(test_program_line_names_the_running_section);
    RUN_TEST(test_program_line_says_how_long_a_change_lasts);
    RUN_TEST(test_week_program_is_read_from_the_gateway);
    RUN_TEST(test_week_program_with_temperatures);
    RUN_TEST(test_fixed_slots_are_written_in_an_accepted_order);
    RUN_TEST(test_fixed_slots_stay_between_their_neighbours);
    RUN_TEST(test_pin_unlock_expires_without_use);
    RUN_TEST(test_pin_locks_out_after_five_failures);
    RUN_TEST(test_pin_survives_clock_overflow);
    RUN_TEST(test_view_offers_only_what_the_plant_has);
    RUN_TEST(test_view_shows_new_devices_by_itself);
    RUN_TEST(test_view_circuits_may_have_gaps);
    RUN_TEST(test_own_circuit_names);
    RUN_TEST(test_fault_codes_are_explained);
    RUN_TEST(test_connection_blames_only_what_is_broken);
    RUN_TEST(test_chart_scale_covers_all_values);
    RUN_TEST(test_history_keeps_gaps_and_the_last_week);
    return UNITY_END();
}
