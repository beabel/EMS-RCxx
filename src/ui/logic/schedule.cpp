#include "ui/logic/schedule.h"

#include "EntityCatalog.h"
#include "ui/logic/entity_rules.h"
#include "ui/logic/texts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ui {
namespace {

// Das Gateway schreibt Wochentage in Schaltzeiten immer englisch.
constexpr const char * kDays[] = {"mo", "tu", "we", "th", "fr", "sa", "su"};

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

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

bool parseTime(const char *& text, uint16_t & minutes) {
    if (!isDigit(text[0]) || !isDigit(text[1]) || text[2] != ':' || !isDigit(text[3]) || !isDigit(text[4])) {
        return false;
    }
    minutes = static_cast<uint16_t>(((text[0] - '0') * 10 + text[1] - '0') * 60 + (text[3] - '0') * 10 + text[4] - '0');
    text += 5;
    return minutes <= 24 * 60;
}

// Bei sechs Punkten kürzt das Gateway: "05:00c 07:15e", mit Temperaturen "05:00=21.5"
const char * expandMode(char letter) {
    switch (letter) {
    case 'o':
        return "off";
    case 'e':
        return "eco";
    case 'c':
        return "comfort";
    case '+':
        return "eco+";
    case 'n':
        return "on";
    default:
        return nullptr;
    }
}

bool parsePoint(const char *& text, SwitchPoint & point) {
    if (!parseTime(text, point.minutes)) {
        return false;
    }
    const bool compact = *text != ' ';
    if (*text == ' ' || *text == '=') {
        text++;
    }
    const size_t length = strcspn(text, ", ");
    if (length == 0 || length >= sizeof(point.mode)) {
        return false;
    }
    const char * full = compact && length == 1 ? expandMode(*text) : nullptr;
    snprintf(point.mode, sizeof(point.mode), "%.*s", full ? static_cast<int>(sizeof(point.mode)) : static_cast<int>(length), full ? full : text);
    text += length;
    return true;
}

} // namespace

bool parseSchedule(const char * text, Schedule & out) {
    out = Schedule{};
    if (isDigit(text[0]) && isDigit(text[1]) && text[2] == ' ') { // "05 mo 06:30 on"
        out.number = static_cast<uint8_t>((text[0] - '0') * 10 + text[1] - '0');
        text += 3;
        if (out.number > 41) {
            return false;
        }
        if (strcmp(text, "not_set") != 0) {
            if (!parseDay(text, out.day) || !parsePoint(text, out.points[0]) || *text != '\0') {
                return false;
            }
            out.count = 1;
        }
        out.format = Schedule::Format::Point;
        return true;
    }
    if (!parseDay(text, out.day)) {
        return false;
    }
    if (strcmp(text, "not_set") != 0) {
        while (*text) {
            if (out.count == Schedule::kMaxPoints || !parsePoint(text, out.points[out.count])) {
                return false;
            }
            out.count++;
            text += strspn(text, ", ");
        }
    }
    out.format = Schedule::Format::Day;
    return true;
}

bool formatPoint(const Schedule & schedule, uint8_t slot, char * out, size_t size) {
    const SwitchPoint & point = schedule.points[slot < Schedule::kMaxPoints ? slot : 0];
    const int           hour  = point.minutes / 60;
    const int           min   = point.minutes % 60;
    int                 length;
    if (schedule.format == Schedule::Format::Point) {
        length = schedule.count ? snprintf(out, size, "%02u %s %02d:%02d %s", schedule.number, kDays[schedule.day], hour, min, point.mode)
                                : snprintf(out, size, "%02u not_set", schedule.number);
    } else {
        length = slot < schedule.count && point.minutes != Schedule::kEmpty ? snprintf(out, size, "%s %u %02d:%02d %s", kDays[schedule.day], slot, hour, min, point.mode)
                                       : snprintf(out, size, "%s %u not_set", kDays[schedule.day], slot);
    }
    return length > 0 && static_cast<size_t>(length) < size;
}

void formatSelect(const Schedule & schedule, char * out, size_t size) {
    if (schedule.format == Schedule::Format::Point) {
        snprintf(out, size, "%02u", schedule.number);
    } else {
        snprintf(out, size, "%s", kDays[schedule.day]);
    }
}

Schedule fromWeek(const app::WeekProgram & week, uint8_t day) {
    Schedule out;
    out.format     = Schedule::Format::Day;
    out.day        = day;
    out.fixedSlots = week.timesOnly;
    for (uint8_t i = 0; i < Schedule::kMaxPoints; i++) {
        const app::WeekProgram::Slot & slot = week.days[day][i];
        if (slot.minutes == Schedule::kEmpty && !week.timesOnly) {
            continue;
        }
        SwitchPoint & point = out.points[out.count++];
        point.minutes       = slot.minutes;
        if (week.timesOnly) { // auch leere Plätze haben ihre feste Stufe
            snprintf(point.mode, sizeof(point.mode), "%s", i % 2 ? "eco" : "comfort");
        } else {
            programMode(week, slot, point.mode, sizeof(point.mode));
        }
    }
    sortPoints(out);
    return out;
}

void toWeek(const Schedule & schedule, app::WeekProgram & week) {
    for (uint8_t i = 0; i < Schedule::kMaxPoints; i++) {
        app::WeekProgram::Slot & slot = week.days[schedule.day][i];
        slot                          = {};
        if (i >= schedule.count || schedule.points[i].minutes == Schedule::kEmpty) {
            continue;
        }
        slot.minutes = schedule.points[i].minutes;
        if (week.absolute) {
            slot.value = static_cast<uint8_t>(strtof(schedule.points[i].mode, nullptr) * 2 + 0.5f);
            continue;
        }
        for (uint8_t level = app::WeekProgram::Off; level < app::WeekProgram::Other; level++) {
            char name[sizeof(SwitchPoint::mode)];
            programMode(week, {0, level}, name, sizeof(name));
            slot.value = !strcmp(name, schedule.points[i].mode) ? level : slot.value;
        }
    }
}

uint8_t writeOrder(const Schedule & from, const Schedule & to, uint8_t (&order)[Schedule::kMaxPoints]) {
    constexpr uint8_t n     = Schedule::kMaxPoints;
    uint8_t           count = 0;
    if (!to.fixedSlots) {
        for (; count < n; count++) {
            order[count] = count;
        }
        return count;
    }
    const auto before = [&from](uint8_t i) { return from.points[i].minutes; };
    const auto after  = [&to](uint8_t i) { return to.points[i].minutes; };
    for (uint8_t i = 0; i < n; i++) { // leeren geht immer
        if (after(i) == Schedule::kEmpty && before(i) != Schedule::kEmpty) {
            order[count++] = i;
        }
    }
    for (uint8_t i = n; i-- > 0;) { // spätere Zeiten von hinten, dann ist der Nachbar schon aus dem Weg
        if (after(i) != Schedule::kEmpty && before(i) != Schedule::kEmpty && after(i) > before(i)) {
            order[count++] = i;
        }
    }
    for (uint8_t i = 0; i < n; i++) {
        if (after(i) != Schedule::kEmpty && before(i) != Schedule::kEmpty && after(i) < before(i)) {
            order[count++] = i;
        }
    }
    for (uint8_t i = 0; i < n; i++) {
        if (after(i) != Schedule::kEmpty && before(i) == Schedule::kEmpty) {
            order[count++] = i;
        }
    }
    return count;
}

bool fixedRange(const Schedule & schedule, uint8_t slot, uint16_t & low, uint16_t & high) {
    const uint16_t step = schedule.minuteStep();
    low                 = 0;
    high                = static_cast<uint16_t>(24 * 60 - step);
    for (uint8_t i = 0; i < schedule.count; i++) {
        const uint16_t minutes = schedule.points[i].minutes;
        if (minutes == Schedule::kEmpty || i == slot) {
            continue;
        }
        if (i < slot) {
            low = static_cast<uint16_t>(minutes + step);
        } else {
            high = minutes < step ? 0 : static_cast<uint16_t>(minutes - step);
            return low <= high && minutes >= step;
        }
    }
    return low <= high;
}

const char * modeName(const char * mode) {
    constexpr struct {
        const char * mode;
        Text         text;
    } names[] = {{"comfort", Text::ModeComfort}, {"eco", Text::ModeEco}, {"eco+", Text::ModeEcoPlus}, {"off", Text::Off}, {"on", Text::On}};
    for (const auto & name : names) {
        if (!strcmp(mode, name.mode)) {
            return tr(name.text);
        }
    }
    return mode;
}

uint8_t weekday(uint32_t localTime) {
    return static_cast<uint8_t>((localTime / 86400 + 3) % 7); // der 1.1.1970 war ein Donnerstag
}

void programLine(const app::HomeValues & values, const app::WeekProgram * week, uint32_t localTime, float changed, char * out, size_t size) {
    out[0] = '\0';
    if (values.mode[0] == '\0') {
        return;
    }
    if (values.vacation) {
        snprintf(out, size, "%s", tr(Text::ProgramVacation));
        return;
    }
    const bool  pending     = !std::isnan(changed);
    const float temperature = pending ? changed : values.roomTarget;
    char        what[24]    = "";
    if ((pending || values.overridden) && !std::isnan(temperature)) {
        formatNumber(temperature, temperature > 40 ? 1 : 0.5f, "", what, sizeof(what)); // über 40 sind es °F
        strcat(what, "°");
    }

    if (strcmp(values.mode, "auto") != 0) { // die Übersetzungen von EMS-ESP lassen dieses Wort überall gleich
        const bool off = core::isOff(values.mode);
        if (pending && !off) {
            snprintf(out, size, tr(Text::ProgramPermanent), what);
        } else if (week) {
            snprintf(out, size, "%s", tr(Text::ProgramResting));
        }
        return;
    }

    char                   until[80];
    snprintf(until, sizeof(until), "%s", tr(Text::UntilNext));
    app::WeekProgram::Slot slot;
    const uint8_t          day     = weekday(localTime);
    const auto             minutes = static_cast<uint16_t>(localTime / 60 % 1440);
    uint8_t                ahead   = 0;
    const bool             known   = week && localTime && week->next(day, minutes, ahead, slot);
    if (known) {
        const char * when = ahead == 0 ? "" : tr(Text::ShortMonday, (day + ahead) % 7u);
        char         time[24];
        snprintf(time, sizeof(time), "%s%s%02u:%02u", when, ahead ? " " : "", slot.minutes / 60, slot.minutes % 60);
        snprintf(until, sizeof(until), tr(Text::UntilTime), time);
    }
    if (what[0]) {
        if (values.untilNextPoint) {
            snprintf(out, size, "%s %s", what, until);
        }
        return; // bei den übrigen Reglern ist die Wirkung im Automatikbetrieb nicht einheitlich
    }
    if (known && week->current(day, minutes, slot)) {
        char mode[12];
        programMode(*week, slot, mode, sizeof(mode));
        if (week->absolute) {
            formatNumber(slot.value / 2.0f, 0.5f, "", what, sizeof(what));
            strcat(what, "°");
        }
        snprintf(out, size, "%s %s", week->absolute ? what : modeName(mode), until);
    }
}

void sortPoints(Schedule & schedule) {
    if (schedule.fixedSlots) {
        return;
    }
    std::sort(schedule.points, schedule.points + schedule.count, [](const SwitchPoint & a, const SwitchPoint & b) { return a.minutes < b.minutes; });
}

bool hasDuplicateTimes(const Schedule & schedule) {
    for (uint8_t i = 0; i < schedule.count; i++) {
        for (uint8_t j = i + 1; j < schedule.count; j++) {
            if (schedule.points[i].minutes != Schedule::kEmpty && schedule.points[i].minutes == schedule.points[j].minutes) {
                return true;
            }
        }
    }
    return false;
}

uint8_t daysInMonth(uint8_t month, uint16_t year) {
    constexpr uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool        leap   = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return month == 2 && leap ? 29 : days[(month - 1) % 12];
}

Date addDays(Date date, int days) {
    int day = date.day + days;
    while (day > daysInMonth(date.month, date.year)) {
        day -= daysInMonth(date.month, date.year);
        if (++date.month > 12) {
            date.month = 1;
            date.year++;
        }
    }
    while (day < 1) {
        if (--date.month < 1) {
            date.month = 12;
            date.year--;
        }
        day += daysInMonth(date.month, date.year);
    }
    date.day = static_cast<uint8_t>(day);
    return date;
}

Date dateFromTime(uint32_t localTime) {
    return addDays({1, 1, 1970}, static_cast<int>(localTime / 86400));
}

bool parseDateRange(const char * text, Date & from, Date & to) {
    unsigned d1, m1, y1, d2, m2, y2;
    if (sscanf(text, "%2u.%2u.%4u%*1[-+]%2u.%2u.%4u", &d1, &m1, &y1, &d2, &m2, &y2) != 6) {
        return false;
    }
    if (m1 < 1 || m1 > 12 || m2 < 1 || m2 > 12 || y1 < 2000 || y2 < 2000 || d1 < 1 || d2 < 1 || d1 > daysInMonth(m1, y1) || d2 > daysInMonth(m2, y2)) {
        return false; // leerer Eintrag des Reglers, z. B. "00.00.2000-00.00.2000"
    }
    from = {static_cast<uint8_t>(d1), static_cast<uint8_t>(m1), static_cast<uint16_t>(y1)};
    to   = {static_cast<uint8_t>(d2), static_cast<uint8_t>(m2), static_cast<uint16_t>(y2)};
    return true;
}

void formatDateRange(const Date & from, const Date & to, char * out, size_t size) {
    snprintf(out, size, "%02u.%02u.%04u-%02u.%02u.%04u", from.day, from.month, from.year, to.day, to.month, to.year);
}

void formatDate(const Date & date, const char * pattern, char * out, size_t size) {
    size_t length = 0;
    out[0]        = '\0';
    for (; *pattern && length + 1 < size; pattern++) {
        const char * format = *pattern == 'd' || *pattern == 'm' || *pattern == 'y' ? "%02u" : *pattern == 'Y' ? "%04u" : "%c";
        const unsigned value = *pattern == 'd' ? date.day : *pattern == 'm' ? date.month : *pattern == 'y' ? date.year % 100u : *pattern == 'Y' ? date.year : static_cast<unsigned char>(*pattern);
        length += static_cast<size_t>(snprintf(out + length, size - length, format, value));
    }
}

} // namespace ui
