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

void formatDays(uint8_t days, char * out, size_t size) {
    size_t length = 0;
    out[0]        = '\0';
    for (uint8_t day = 0; day < 7 && length < size;) {
        uint8_t end = day;
        while (end < 7 && (days >> end & 1)) {
            end++;
        }
        if (end == day) {
            day++;
            continue;
        }
        const bool    range = end - day > 2; // zwei Tage lieber einzeln nennen
        const char *  gap   = length ? ", " : "";
        const uint8_t last  = static_cast<uint8_t>(end - 1);
        length += static_cast<size_t>(range ? snprintf(out + length, size - length, "%s%s–%s", gap, tr(Text::ShortMonday, day), tr(Text::ShortMonday, last))
                                            : snprintf(out + length, size - length, "%s%s", gap, tr(Text::ShortMonday, day)));
        day = range ? end : static_cast<uint8_t>(day + 1);
    }
}

void formatClock(uint16_t minutes, char * out, size_t size) {
    const unsigned shown = minutes > 1440 ? minutes - 1440u : minutes;
    snprintf(out, size, "%02u:%02u", shown / 60, shown % 60);
}

void formatPeriod(uint16_t start, uint16_t end, char * out, size_t size) {
    char from[8];
    char until[8];
    formatClock(start, from, sizeof(from));
    formatClock(end, until, sizeof(until));
    snprintf(out, size, "%s–%s", from, until);
}

void formatLevel(bool absolute, uint8_t level, char * out, size_t size) {
    if (absolute) {
        char text[12];
        formatNumber(level / 2.0f, 0.5f, "", text, sizeof(text));
        snprintf(out, size, "%s°", text);
        return;
    }
    char mode[12];
    app::levelName(false, level, mode, sizeof(mode));
    snprintf(out, size, "%s", modeName(mode));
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
    unsigned long part[6]; // Tag, Monat, Jahr zweimal. Ohne sscanf, das allein kostet rund 9 KB Flash
    for (size_t i = 0; i < 6; i++) {
        char * end;
        part[i] = strtoul(text, &end, 10);
        if (end == text || part[i] > 9999 || (i < 5 && (*end == '\0' || !strchr(i == 2 ? "-+" : ".", *end)))) {
            return false;
        }
        text = end + 1;
    }
    const auto [d1, m1, y1, d2, m2, y2] = part;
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
