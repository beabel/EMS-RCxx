#include "ui/logic/schedule.h"

#include <algorithm>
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
        length = slot < schedule.count ? snprintf(out, size, "%s %u %02d:%02d %s", kDays[schedule.day], slot, hour, min, point.mode)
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

void sortPoints(Schedule & schedule) {
    std::sort(schedule.points, schedule.points + schedule.count, [](const SwitchPoint & a, const SwitchPoint & b) { return a.minutes < b.minutes; });
}

bool hasDuplicateTimes(const Schedule & schedule) {
    for (uint8_t i = 0; i < schedule.count; i++) {
        for (uint8_t j = i + 1; j < schedule.count; j++) {
            if (schedule.points[i].minutes == schedule.points[j].minutes) {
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

} // namespace ui
