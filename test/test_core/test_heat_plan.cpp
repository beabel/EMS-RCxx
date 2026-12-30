#include <unity.h>

#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "app/heat_plan.h"

using namespace app;
using Kind = ProgramPoints::Kind;

namespace {

ProgramPoints program(Kind kind, const std::vector<const char *> & texts) {
    ProgramPoints out;
    uint8_t       number;
    for (const char * text : texts) {
        TEST_ASSERT_TRUE_MESSAGE(parseProgramText(text, out, number), text);
    }
    out.kind     = kind;
    out.exact    = true;
    out.editable = true;
    out.switches = kind == Kind::List;
    return out;
}

ProgramPoints usual(Kind kind = Kind::Levels) {
    return program(kind, {"mo 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco", "tu 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco",
                          "we 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco", "th 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco",
                          "fr 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco", "sa 07:00 comfort, 22:30 eco", "su 07:00 comfort, 22:30 eco"});
}

HeatPlan plan(const ProgramPoints & points) {
    HeatPlan out;
    TEST_ASSERT_TRUE(planFromPoints(points, out));
    return out;
}

std::string text(const DayPlan & day) {
    std::string out;
    for (uint8_t i = 0; i < day.count; i++) {
        char part[40];
        snprintf(part, sizeof(part), "%u-%u:%u ", day.periods[i].start, day.periods[i].end, day.periods[i].level);
        out += part;
    }
    return out + "/" + std::to_string(day.rest);
}

std::string commands(const ProgramPoints & from, const ProgramPoints & to) {
    uint8_t       order[ProgramPoints::kPoints];
    const uint8_t count = programChanges(from, to, order);
    std::string   out;
    for (uint8_t i = 0; i < count; i++) {
        char part[40];
        formatProgramPoint(to, order[i], part, sizeof(part));
        out += (i ? " | " : "") + std::string(part);
    }
    return out;
}

/// Stufe zu jeder Minute der Woche, so wie sie der Regler ausführt
std::vector<uint8_t> levels(const ProgramPoints & points) {
    std::vector<int> week(7 * 1440, -1);
    for (const auto & point : points.points) {
        if (point.minutes != ProgramPoints::kEmpty) {
            week[(point.day * 1440 + point.minutes) % week.size()] = point.level;
        }
    }
    int running = -1;
    for (size_t i = 0; i < 2 * week.size(); i++) {
        int & minute = week[i % week.size()];
        running      = minute >= 0 ? minute : running;
        minute       = running;
    }
    return std::vector<uint8_t>(week.begin(), week.end());
}

} // namespace

void test_plan_shows_periods_instead_of_points() {
    const HeatPlan week = plan(usual());
    TEST_ASSERT_EQUAL_STRING("330-480:3 930-1320:3 /1", text(week.days[0]).c_str());
    TEST_ASSERT_EQUAL_STRING("420-1350:3 /1", text(week.days[6]).c_str());
    TEST_ASSERT_EQUAL_HEX8(0x1F, sameDays(week, 2));
    TEST_ASSERT_EQUAL_HEX8(0x60, sameDays(week, 5));
}

void test_plan_writes_only_what_changed() {
    const ProgramPoints before = usual();
    HeatPlan            week   = plan(before);
    ProgramPoints       after;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("", commands(before, after).c_str());

    DayPlan day          = week.days[0];
    day.periods[0].start = 360;
    applyDay(week, 0x0F, day);
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("mo 0 06:00 comfort | tu 0 06:00 comfort | we 0 06:00 comfort | th 0 06:00 comfort", commands(before, after).c_str());
    TEST_ASSERT_EQUAL_HEX8(0x0F, sameDays(plan(after), 0));

    // Ohne bekannte Plätze muss der ganze Tag neu geschrieben werden
    ProgramPoints unsure = before;
    unsure.exact         = false;
    applyDay(week, 0x7F, plan(before).days[5]);
    applyDay(week, 0x1F, plan(before).days[0]);
    week.days[5].periods[0].end = 1320;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(unsure, week, after));
    TEST_ASSERT_EQUAL_STRING("sa 0 07:00 comfort | sa 1 22:00 eco | sa 2 not_set | sa 3 not_set | sa 4 not_set | sa 5 not_set", commands(unsure, after).c_str());
}

void test_plan_over_midnight() {
    const ProgramPoints before = usual();
    HeatPlan            week   = plan(before);
    ProgramPoints       after;
    week.days[4].periods[1].end = 1440 + 60;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("fr 3 not_set | sa 0 01:00 eco | sa 1 07:00 comfort | sa 2 22:30 eco", commands(before, after).c_str());
    const HeatPlan again = plan(after);
    TEST_ASSERT_EQUAL_STRING("330-480:3 930-1500:3 /1", text(again.days[4]).c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x60, sameDays(again, 5), "Samstag bleibt wie Sonntag, das Ende gehört zum Freitag");
    TEST_ASSERT_EQUAL(WeekProgram::Comfort, again.before(5));

    // weiter als bis zur ersten Heizzeit am nächsten Tag geht es nicht
    uint16_t low;
    uint16_t high;
    periodRange(week, 1 << 4, week.days[4], 1, true, 15, low, high);
    TEST_ASSERT_EQUAL_UINT16(945, low);
    TEST_ASSERT_EQUAL_UINT16(1440 + 420, high);
    periodRange(week, 1 << 5, week.days[5], 0, false, 15, low, high);
    TEST_ASSERT_EQUAL_UINT16(60, low);
    week.days[4].periods[1].end = 1440 + 480;
    TEST_ASSERT_EQUAL(PlanError::Overlap, pointsFromPlan(before, week, after));

    // genau bis 24 Uhr
    week.days[4].periods[1].end = 1440;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("330-480:3 930-1440:3 /1", text(plan(after).days[4]).c_str());
}

void test_plan_day_without_periods() {
    const ProgramPoints before = usual();
    HeatPlan            week   = plan(before);
    ProgramPoints       after;
    week.days[2].count = 0;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("we 0 not_set | we 1 not_set | we 2 not_set | we 3 not_set", commands(before, after).c_str());
    TEST_ASSERT_EQUAL_STRING("/1", text(plan(after).days[2]).c_str());

    week.days[2].rest = WeekProgram::Off; // den ganzen Tag aus, danach wieder wie vorher
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("we 0 00:00 off | we 1 not_set | we 2 not_set | we 3 not_set", commands(before, after).c_str());
    TEST_ASSERT_EQUAL_STRING("/0", text(plan(after).days[2]).c_str());
}

void test_plan_fixed_levels() {
    const ProgramPoints before = usual(Kind::Fixed);
    HeatPlan            week   = plan(before);
    ProgramPoints       after;
    DayPlan             day = week.days[0];
    TEST_ASSERT_EQUAL(1, addPeriod(before, week, 1, day));
    applyDay(week, 1, day);
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_INT(-1, addPeriod(before, week, 1, day)); // mehr als drei gibt es nicht
    uint8_t       order[ProgramPoints::kPoints];
    const uint8_t count = programChanges(before, after, order);
    ProgramPoints step  = before;
    for (uint8_t i = 0; i < count; i++) { // Das Gateway verlangt nach jedem Auftrag aufsteigende Zeiten
        step.points[order[i]] = after.points[order[i]];
        uint16_t last         = 0;
        for (uint8_t slot = 0; slot < 6; slot++) {
            const uint16_t minutes = step.points[slot].minutes;
            if (minutes != ProgramPoints::kEmpty) {
                TEST_ASSERT_TRUE(minutes > last);
                last = minutes;
            }
        }
    }
    // Endet eine Heizzeit am nächsten Tag, bleibt dort der erste Platz frei: Er würde heizen.
    week                        = plan(before);
    week.days[4].periods[1].end = 1500;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    char text[32];
    formatProgramPoint(after, 5 * 6, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("sa 0 not_set", text);
    formatProgramPoint(after, 5 * 6 + 1, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("sa 1 01:00 eco", text);
}

void test_plan_list_of_the_whole_week() {
    const ProgramPoints before = program(Kind::List, {"00 mo 05:30 on", "01 mo 22:00 off", "02 tu 05:30 on", "03 tu 22:00 off", "04 not_set"});
    HeatPlan            week   = plan(before);
    ProgramPoints       after;
    TEST_ASSERT_EQUAL_STRING("330-1320:4 /0", text(week.days[0]).c_str());
    TEST_ASSERT_EQUAL_STRING("/0", text(week.days[3]).c_str());
    week.days[1].periods[0].end = 1330;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("03 tu 22:10 off", commands(before, after).c_str());
    applyDay(week, 0x0C, week.days[0]);
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, after));
    TEST_ASSERT_EQUAL_STRING("03 tu 22:10 off | 04 we 05:30 on | 05 we 22:00 off | 06 th 05:30 on | 07 th 22:00 off", commands(before, after).c_str());

    // voll: 42 Punkte in der Woche, also höchstens drei Heizzeiten an jedem Tag
    DayPlan day;
    for (int i = 0; i < 3; i++) {
        TEST_ASSERT_TRUE(addPeriod(before, week, 0x7F, day) >= 0);
    }
    TEST_ASSERT_EQUAL_INT(-1, addPeriod(before, week, 0x7F, day));

    // Unsortierte Listen behalten ihre Plätze
    const ProgramPoints mixed = program(Kind::List, {"05 mo 22:00 off", "07 mo 05:30 on"});
    week                      = plan(mixed);
    week.days[0].periods[0].start = 340;
    TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(mixed, week, after));
    TEST_ASSERT_EQUAL_INT(2, static_cast<int>(commands(mixed, after).find("mo 05:40 on")) > 0 ? 2 : 0);
    TEST_ASSERT_TRUE(commands(mixed, after).find("22:00") == std::string::npos);
}

void test_plan_temperatures() {
    ProgramPoints before = program(Kind::Levels, {"mo 05:00=21.5 22:00=17.0", "tu 05:00=21.5 22:00=17.0"});
    TEST_ASSERT_TRUE(before.absolute);
    const HeatPlan week = plan(before);
    TEST_ASSERT_EQUAL_STRING("300-1320:43 /34", text(week.days[0]).c_str());
    char out[32];
    formatProgramPoint(before, 0, out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("mo 0 05:00 21.5", out);
}

void test_program_text_rejects_unknown_formats() {
    ProgramPoints out;
    uint8_t       number;
    for (const char * bad : {"", "xx 05:00 eco", "mo 5:00 eco", "mo 05:00 warm", "42 mo 05:00 on", "05 mo 05:00", "mo 25:00 eco",
                             "mo 01:00 eco, 02:00 eco, 03:00 eco, 04:00 eco, 05:00 eco, 06:00 eco, 07:00 eco"}) {
        TEST_ASSERT_FALSE_MESSAGE(parseProgramText(bad, out, number), bad);
    }
    TEST_ASSERT_TRUE(parseProgramText("mo 05:00c 07:15e 11:00c 13:00e 17:00+ 22:00o", out, number));
    TEST_ASSERT_EQUAL(WeekProgram::EcoPlus, out.points[4].level);
    TEST_ASSERT_TRUE(parseProgramText("07 sa 23:50 T2", out, number));
    TEST_ASSERT_EQUAL_UINT8(7, number);
}

/// Beliebige Programme: Umrechnen in Heizzeiten und zurück darf an keiner Minute der Woche etwas ändern.
void test_plan_never_changes_the_meaning() {
    std::mt19937 random(7);
    const auto   pick = [&random](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    int          full = 0;
    for (int run = 0; run < 20000; run++) {
        ProgramPoints before;
        const int     what = pick(4);
        before.kind        = what == 3 ? Kind::List : Kind::Levels;
        before.absolute    = what == 2;
        before.switches    = what == 1 || what == 3;
        for (uint8_t i = 0; i < ProgramPoints::kPoints; i++) {
            const uint8_t day = before.kind == Kind::List ? static_cast<uint8_t>(pick(7)) : i / 6;
            const uint8_t level = before.switches ? static_cast<uint8_t>(pick(2) * WeekProgram::On) : before.absolute ? static_cast<uint8_t>(34 + pick(4) * 2) : static_cast<uint8_t>(pick(4));
            before.points[i].day = day;
            if (pick(run % 5 + 1) == 0) {
                before.points[i] = {static_cast<uint16_t>(pick(97) * 15), day, level};
                for (uint8_t other = 0; other < i; other++) { // zwei Stufen zur selben Zeit sind sinnlos
                    const auto & p = before.points[other];
                    if (p.minutes != ProgramPoints::kEmpty && (p.day * 1440 + p.minutes) % 10080 == (day * 1440 + before.points[i].minutes) % 10080) {
                        before.points[i].minutes = ProgramPoints::kEmpty;
                    }
                }
            }
        }
        HeatPlan week;
        if (!planFromPoints(before, week)) {
            full++;
            continue;
        }
        ProgramPoints same;
        TEST_ASSERT_EQUAL(PlanError::None, pointsFromPlan(before, week, same));
        TEST_ASSERT_EQUAL_STRING("", commands(before, same).c_str());

        ProgramPoints blank; // alles neu schreiben
        blank.kind     = before.kind;
        blank.absolute = before.absolute;
        blank.switches = before.switches;
        ProgramPoints after;
        const PlanError error = pointsFromPlan(blank, week, after);
        if (error == PlanError::TooMany) {
            full++;
            continue;
        }
        TEST_ASSERT_EQUAL(PlanError::None, error);
        bool any = false;
        for (const auto & point : before.points) {
            any = any || point.minutes != ProgramPoints::kEmpty;
        }
        if (any && levels(after) != levels(before) && !(levels(after)[0] == 0xFF)) {
            printf("run %d\n", run);
            for (const auto & point : before.points) {
                if (point.minutes != ProgramPoints::kEmpty) {
                    printf("  %u %u:%02u %u\n", point.day, point.minutes / 60, point.minutes % 60, point.level);
                }
            }
            for (const auto & day : week.days) {
                printf("  %s\n", text(day).c_str());
            }
            TEST_FAIL();
        }

        // Ein Tag geändert: Die übrigen heizen weiter wie bisher. Bei mehr als zwei Stufen gehört der frühe Morgen zur Nacht davor.
        const uint8_t day = static_cast<uint8_t>(pick(7));
        if (any && before.switches && week.days[day].count) {
            HeatPlan changed = week;
            removePeriod(changed.days[day], 0);
            if (pointsFromPlan(before, changed, after) != PlanError::None) {
                continue;
            }
            const auto was = levels(before);
            const auto now = levels(after);
            const auto & gone = week.days[day].periods[0];
            for (int minute = 0; minute < 10080; minute++) {
                const int at = (minute - day * 1440 + 10080) % 10080;
                if ((at < gone.start || at >= gone.end) && was[minute] != now[minute] && now[minute] != 0xFF) {
                    printf("run %d day %d minute %d: %u -> %u\n", run, day, minute, was[minute], now[minute]);
                    TEST_FAIL();
                }
            }
        }
    }
    printf("%d von 20000 passen nicht\n", full);
    TEST_ASSERT_TRUE(full < 6000);
}

void run_heat_plan_tests() {
    RUN_TEST(test_plan_shows_periods_instead_of_points);
    RUN_TEST(test_plan_writes_only_what_changed);
    RUN_TEST(test_plan_over_midnight);
    RUN_TEST(test_plan_day_without_periods);
    RUN_TEST(test_plan_fixed_levels);
    RUN_TEST(test_plan_list_of_the_whole_week);
    RUN_TEST(test_plan_temperatures);
    RUN_TEST(test_program_text_rejects_unknown_formats);
    RUN_TEST(test_plan_never_changes_the_meaning);
}
