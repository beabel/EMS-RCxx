/**
 * @file schedule.h
 * Texte rund um Zeitprogramme und Datumsbereiche. Ohne LVGL.
 *
 * Quelle: parse_holiday in thermostat.cpp (3.10.0-dev.41).
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "app/heating_service.h"
#include "app/program_points.h"

namespace ui {

/// Was auf der Hauptseite hinter der Betriebsart steht, z. B. "Komfort bis 22:00" oder "22,5° bis 22:00".
/// week = nullptr: kein Programm bekannt. localTime = 0: Uhr nicht gestellt. changed = Temperatur, die gerade gewählt wird, sonst NAN.
void programLine(const app::HomeValues & values, const app::WeekProgram * week, uint32_t localTime, float changed, char * out, size_t size);
const char * modeName(const char * mode); ///< "comfort" -> "Komfort", in der Sprache des Displays
uint8_t      weekday(uint32_t localTime); ///< 0 = Montag

/// Tage in Kurzform: "Mo–Fr", "Sa, So". Bit 0 = Montag
void formatDays(uint8_t days, char * out, size_t size);
/// "05:30–08:00". Ab 1440 zählt der nächste Tag, 24:00 bleibt stehen.
void formatPeriod(uint16_t start, uint16_t end, char * out, size_t size);
void formatClock(uint16_t minutes, char * out, size_t size);
/// Stufe eines Zeitprogramms in der Sprache des Displays, bei Temperaturen "21,5°"
void formatLevel(bool absolute, uint8_t level, char * out, size_t size);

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
