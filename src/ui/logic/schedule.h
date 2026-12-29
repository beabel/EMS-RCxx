/**
 * @file schedule.h
 * Zeitprogramme und Datumsbereiche in den Textformaten von EMS-ESP. Ohne LVGL.
 *
 * Quelle: set_switchtime, set_rc300_switchtime, render_switchday und parse_holiday in thermostat.cpp (3.10.0-dev.41).
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace ui {

struct SwitchPoint {
    uint16_t minutes; ///< seit Mitternacht
    char     mode[10]; ///< wie vom Gateway gemeldet: "comfort", "eco", "off", "on", "T2" oder "21.5"
};

/// Was "switchtime" gerade zeigt.
struct Schedule {
    enum class Format : uint8_t {
        Unknown,
        Day,   ///< RC300, UI800: ein ganzer Tag mit bis zu 6 Punkten
        Point, ///< RC35, RC30, RC20: ein einzelner Punkt aus einer Liste von 42
    };
    static constexpr uint8_t kMaxPoints = 6;

    Format      format = Format::Unknown;
    uint8_t     day    = 0; ///< 0 = Montag
    uint8_t     number = 0; ///< nur bei Point, 0 bis 41
    uint8_t     count  = 0;
    SwitchPoint points[kMaxPoints]{};

    uint8_t minuteStep() const {
        return format == Format::Day ? 15 : 10;
    }
};

bool parseSchedule(const char * text, Schedule & out);

/// Befehl, der einen Platz schreibt. Bei Day ist "slot" der Platz am Tag (0 bis 5), sonst wird schedule.number benutzt.
/// Gibt es dort keinen Punkt, wird der Platz geleert.
bool formatPoint(const Schedule & schedule, uint8_t slot, char * out, size_t size);

/// Befehl, der einen anderen Tag oder Punkt nur anzeigen lässt.
void formatSelect(const Schedule & schedule, char * out, size_t size);

/// Nach Uhrzeit sortieren, die Reihenfolge der Plätze ist dem Regler wichtig.
void sortPoints(Schedule & schedule);
bool hasDuplicateTimes(const Schedule & schedule);

struct Date {
    uint8_t  day;
    uint8_t  month;
    uint16_t year;

    bool operator<(const Date & other) const {
        return year != other.year ? year < other.year : month != other.month ? month < other.month : day < other.day;
    }
};

uint8_t daysInMonth(uint8_t month, uint16_t year);
Date    dateFromTime(uint32_t localTime);
Date    addDays(Date date, int days);
bool    parseDateRange(const char * text, Date & from, Date & to); ///< "24.12.2026-02.01.2027"
void    formatDateRange(const Date & from, const Date & to, char * out, size_t size);

} // namespace ui
