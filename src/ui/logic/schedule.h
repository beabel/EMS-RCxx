/**
 * @file schedule.h
 * Zeitprogramme und Datumsbereiche in den Textformaten von EMS-ESP. Ohne LVGL.
 *
 * Quelle: set_switchtime, set_rc300_switchtime, render_switchday und parse_holiday in thermostat.cpp (3.10.0-dev.41).
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "app/heating_service.h"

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
    static constexpr uint8_t  kMaxPoints  = 6; ///< Plätze je Tag beim RC300 und seinen Verwandten, für Heizkreis, Warmwasser und Zirkulation
    static constexpr uint8_t  kMaxNumbers = 42; ///< Plätze je Woche bei RC35, RC30 und RC20
    static constexpr uint16_t kEmpty      = app::WeekProgram::kEmpty; ///< leerer Platz, nur bei fixedSlots

    Format      format = Format::Unknown;
    uint8_t     day    = 0; ///< 0 = Montag
    uint8_t     number = 0; ///< nur bei Point, 0 bis 41
    uint8_t     count  = 0;
    SwitchPoint points[kMaxPoints]{};
    bool        fixedSlots = false; ///< RC200, CW100: immer sechs Einträge, Stufen liegen fest, Uhrzeiten steigen an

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

/// Ein Tag aus dem Wochenprogramm des Gateways
Schedule fromWeek(const app::WeekProgram & week, uint8_t day);
void     toWeek(const Schedule & schedule, app::WeekProgram & week);

/// Reihenfolge, in der die Plätze zu schreiben sind. Bei festen Plätzen lehnt das Gateway jeden Zwischenstand ab,
/// in dem die Uhrzeiten nicht aufsteigen. Sonst alle sechs, weil der Text des Gateways leere Plätze nicht nennt.
uint8_t writeOrder(const Schedule & from, const Schedule & to, uint8_t (&order)[Schedule::kMaxPoints]);

/// Erlaubter Bereich für einen festen Platz zwischen seinen Nachbarn. false, wenn dort nichts mehr passt.
bool fixedRange(const Schedule & schedule, uint8_t slot, uint16_t & low, uint16_t & high);

/// Was auf der Hauptseite hinter der Betriebsart steht, z. B. "Komfort bis 22:00" oder "22,5° bis 22:00".
/// week = nullptr: kein Programm bekannt. localTime = 0: Uhr nicht gestellt. changed = Temperatur, die gerade gewählt wird, sonst NAN.
void programLine(const app::HomeValues & values, const app::WeekProgram * week, uint32_t localTime, float changed, char * out, size_t size);
const char * modeName(const char * mode); ///< "comfort" -> "Komfort", in der Sprache des Displays
uint8_t      weekday(uint32_t localTime); ///< 0 = Montag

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
void    formatDateRange(const Date & from, const Date & to, char * out, size_t size); ///< für das Gateway

/// Datum zum Anzeigen. In pattern stehen d, m, Y und y (zweistellig) für die Zahlen, alles andere bleibt.
void formatDate(const Date & date, const char * pattern, char * out, size_t size);

} // namespace ui
