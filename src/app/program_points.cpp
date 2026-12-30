#include "app/program_points.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace app {
namespace {

using Kind  = ProgramPoints::Kind;
using Point = ProgramPoints::Point;

// Das Gateway schreibt Wochentage in Schaltzeiten immer englisch.
constexpr const char * kDays[] = {"mo", "tu", "we", "th", "fr", "sa", "su"};

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

bool parseDay(const char *& text, uint8_t & day) {
    for (uint8_t i = 0; i < 7; i++) {
        if (!strncmp(text, kDays[i], 2) && text[2] == ' ') {
            day = i;
            text += 3;
            return true;
        }
    }
    return false;
}

// Bei sechs Punkten kürzt das Gateway: "05:00c 07:15e", mit Temperaturen "05:00=21.5"
uint8_t shortLevel(char letter) {
    constexpr char kLetters[] = "oe+cn"; // Reihenfolge von WeekProgram::Level
    const char *   found      = strchr(kLetters, letter);
    return found && letter ? static_cast<uint8_t>(found - kLetters) : static_cast<uint8_t>(WeekProgram::Other);
}

bool parsePoint(const char *& text, Point & point, bool & absolute) {
    if (!isDigit(text[0]) || !isDigit(text[1]) || text[2] != ':' || !isDigit(text[3]) || !isDigit(text[4])) {
        return false;
    }
    point.minutes = static_cast<uint16_t>(((text[0] - '0') * 10 + text[1] - '0') * 60 + (text[3] - '0') * 10 + text[4] - '0');
    text += 5;
    const bool compact = *text != ' ';
    if (*text == ' ' || *text == '=') {
        text++;
    }
    char         name[10];
    const size_t length = strcspn(text, ", ");
    if (point.minutes > 24 * 60 || length == 0 || length >= sizeof(name)) {
        return false;
    }
    memcpy(name, text, length);
    name[length] = '\0';
    text += length;
    absolute    = isDigit(name[0]);
    point.level = compact && length == 1 && !absolute ? shortLevel(name[0]) : parseLevel(absolute, name);
    return absolute || point.level != WeekProgram::Other;
}

/// Reihenfolge für feste Stufen an einem Tag
uint8_t fixedOrder(const Point * from, const Point * to, uint8_t (&order)[ProgramPoints::kSlots]) {
    constexpr uint8_t  n      = ProgramPoints::kSlots;
    constexpr uint16_t kEmpty = ProgramPoints::kEmpty;
    uint8_t            count  = 0;
    for (uint8_t i = 0; i < n; i++) { // leeren geht immer
        if (to[i].minutes == kEmpty && from[i].minutes != kEmpty) {
            order[count++] = i;
        }
    }
    for (uint8_t i = n; i-- > 0;) { // spätere Zeiten von hinten, dann ist der Nachbar schon aus dem Weg
        if (to[i].minutes != kEmpty && from[i].minutes != kEmpty && to[i].minutes > from[i].minutes) {
            order[count++] = i;
        }
    }
    for (uint8_t i = 0; i < n; i++) {
        if (to[i].minutes != kEmpty && from[i].minutes != kEmpty && to[i].minutes < from[i].minutes) {
            order[count++] = i;
        }
    }
    for (uint8_t i = 0; i < n; i++) {
        if (to[i].minutes != kEmpty && from[i].minutes == kEmpty) {
            order[count++] = i;
        }
    }
    return count;
}

} // namespace

void levelName(bool absolute, uint8_t level, char * out, size_t size) {
    WeekProgram week;
    week.absolute = absolute;
    programMode(week, {0, level}, out, size);
}

uint8_t parseLevel(bool absolute, const char * name) {
    if (absolute) {
        char *      end;
        const float value = strtof(name, &end);
        return end == name || !(value >= 0 && value <= 60) ? static_cast<uint8_t>(WeekProgram::Other) : static_cast<uint8_t>(value * 2 + 0.5f);
    }
    for (uint8_t level = 0; level < WeekProgram::Other; level++) {
        char known[12];
        levelName(false, level, known, sizeof(known));
        if (!strcmp(name, known)) {
            return level;
        }
    }
    return WeekProgram::Other;
}

ProgramPoints pointsFromWeek(const WeekProgram & week, bool switches) {
    ProgramPoints out;
    out.kind     = week.timesOnly ? Kind::Fixed : Kind::Levels;
    out.absolute = week.absolute;
    out.switches = switches;
    out.editable = week.editable;
    for (uint8_t i = 0; i < ProgramPoints::kPoints; i++) {
        const uint8_t             day  = i / ProgramPoints::kSlots;
        const WeekProgram::Slot & slot = week.days[day][i % ProgramPoints::kSlots];
        out.points[i]                  = {slot.minutes, day, week.timesOnly ? static_cast<uint8_t>(i % 2 ? WeekProgram::Eco : WeekProgram::Comfort) : slot.value};
    }
    return out;
}

bool parseProgramText(const char * text, ProgramPoints & out, uint8_t & number) {
    bool absolute = false;
    if (isDigit(text[0]) && isDigit(text[1]) && text[2] == ' ') { // "05 tu 06:30 on"
        number = static_cast<uint8_t>((text[0] - '0') * 10 + text[1] - '0');
        text += 3;
        Point point;
        if (number >= ProgramPoints::kPoints
            || (strcmp(text, "not_set") != 0 && (!parseDay(text, point.day) || !parsePoint(text, point, absolute) || *text || absolute))) {
            return false;
        }
        out.kind           = Kind::List;
        out.points[number] = point;
        return true;
    }
    if (!parseDay(text, number)) {
        return false;
    }
    Point   day[ProgramPoints::kSlots];
    uint8_t count = 0;
    if (strcmp(text, "not_set") != 0) {
        while (*text) {
            if (count == ProgramPoints::kSlots || !parsePoint(text, day[count], absolute)) {
                return false;
            }
            day[count++].day = number;
            text += strspn(text, ", ");
        }
    }
    out.kind     = Kind::Levels;
    out.exact    = false; // leere Plätze stehen nicht im Text
    out.absolute = out.absolute || absolute;
    memcpy(static_cast<void *>(&out.points[number * ProgramPoints::kSlots]), day, sizeof(day));
    return true;
}

void formatProgramSelect(Kind kind, uint8_t number, char * out, size_t size) {
    if (kind == Kind::List) {
        snprintf(out, size, "%02u", number);
    } else {
        snprintf(out, size, "%s", kDays[number % 7]);
    }
}

void formatProgramPoint(const ProgramPoints & program, uint8_t index, char * out, size_t size) {
    const Point & point = program.points[index];
    const bool    list  = program.kind == Kind::List;
    char          place[8];
    if (list) {
        snprintf(place, sizeof(place), "%02u", index);
    } else {
        snprintf(place, sizeof(place), "%s %u", kDays[index / ProgramPoints::kSlots % 7], static_cast<unsigned>(index % ProgramPoints::kSlots));
    }
    if (point.minutes == ProgramPoints::kEmpty) {
        snprintf(out, size, "%s not_set", place);
        return;
    }
    char level[12];
    levelName(program.absolute, point.level, level, sizeof(level));
    snprintf(out, size, "%s%s%s %02u:%02u %s", place, list ? " " : "", list ? kDays[point.day % 7] : "", point.minutes / 60u, point.minutes % 60u, level);
}

uint8_t programChanges(const ProgramPoints & from, const ProgramPoints & to, uint8_t (&order)[ProgramPoints::kPoints]) {
    uint8_t count = 0;
    if (to.kind == Kind::Fixed) {
        for (uint8_t day = 0; day < 7; day++) {
            const uint8_t first = day * ProgramPoints::kSlots;
            uint8_t       slots[ProgramPoints::kSlots];
            const uint8_t n = fixedOrder(from.points + first, to.points + first, slots);
            for (uint8_t i = 0; i < n; i++) {
                order[count++] = first + slots[i];
            }
        }
        return count;
    }
    for (uint8_t i = 0; i < ProgramPoints::kPoints; i++) {
        bool differs = from.points[i] != to.points[i];
        if (!to.exact) { // dann den ganzen Tag schreiben, auch die leeren Plätze
            const uint8_t first = i / ProgramPoints::kSlots * ProgramPoints::kSlots;
            for (uint8_t slot = first; slot < first + ProgramPoints::kSlots; slot++) {
                differs = differs || from.points[slot] != to.points[slot];
            }
        }
        if (differs) {
            order[count++] = i;
        }
    }
    return count;
}

} // namespace app
