/**
 * @file program_points.h
 * Schaltpunkte eines Zeitprogramms so, wie der Regler sie ablegt, und die Befehle, die sie ändern. Ohne Arduino-Header.
 *
 * Quelle: set_switchtime, set_rc300_switchtime und render_switchday in thermostat.cpp (EMS-ESP 3.10.0-dev.41).
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "app/week_program.h"

namespace app {

struct ProgramPoints {
    enum class Kind : uint8_t {
        Levels, ///< RC300, UI800: sechs Plätze je Tag, Stufe frei wählbar
        Fixed,  ///< RC200, CW100: sechs Plätze je Tag, abwechselnd Komfort und Absenken, Uhrzeiten steigen an
        List,   ///< RC35, RC30, RC20: 42 Plätze für die ganze Woche
    };
    static constexpr uint8_t  kSlots  = WeekProgram::kSlots; ///< Plätze je Tag, nicht bei List
    static constexpr uint8_t  kPoints = 42;                  ///< in beiden Fällen gleich viele
    static constexpr uint16_t kEmpty  = WeekProgram::kEmpty;

    struct Point {
        uint16_t minutes = kEmpty; ///< seit Mitternacht
        uint8_t  day     = 0;      ///< 0 = Montag
        uint8_t  level   = WeekProgram::Other; ///< WeekProgram::Level, bei absolute halbe Grad

        bool operator==(const Point & other) const {
            return minutes == other.minutes && (minutes == kEmpty || (day == other.day && level == other.level));
        }
        bool operator!=(const Point & other) const {
            return !(*this == other);
        }
    };

    Kind  kind     = Kind::Levels;
    bool  absolute = false; ///< Temperaturen statt Stufen
    bool  switches = false; ///< nur Ein und Aus
    bool  exact    = true;  ///< false: Plätze unbekannt, weil das Gateway nur den Text eines Tages liefert
    bool  editable = false;
    Point points[kPoints]; ///< bei Levels und Fixed: Tag * kSlots + Platz

    uint8_t step() const { ///< Minuten
        return kind == Kind::List ? 10 : 15;
    }
};

/// Antwort von .../switchprogram
ProgramPoints pointsFromWeek(const WeekProgram & week, bool switches);

/// Übernimmt den Wert von "switchtime": einen ganzen Tag ("mo 05:00 comfort, 07:15 eco") oder einen Punkt der Liste
/// ("05 tu 07:10 on"). number: Tag oder Nummer, die darin stand. false: unbekannter Aufbau.
bool parseProgramText(const char * text, ProgramPoints & out, uint8_t & number);

/// Befehl, der den Tag oder die Nummer nur anzeigen lässt
void formatProgramSelect(ProgramPoints::Kind kind, uint8_t number, char * out, size_t size);

/// Befehl, der einen Platz schreibt oder leert
void formatProgramPoint(const ProgramPoints & program, uint8_t index, char * out, size_t size);

/// Plätze, die sich unterscheiden, in der Reihenfolge, in der sie zu schreiben sind. Bei festen Stufen lehnt das
/// Gateway jeden Zwischenstand ab, in dem die Uhrzeiten eines Tages nicht aufsteigen.
uint8_t programChanges(const ProgramPoints & from, const ProgramPoints & to, uint8_t (&order)[ProgramPoints::kPoints]);

/// Name einer Stufe in der Schreibweise des Gateways: "comfort", "T2" oder "21.5"
void    levelName(bool absolute, uint8_t level, char * out, size_t size);
uint8_t parseLevel(bool absolute, const char * name); ///< WeekProgram::Other, wenn unbekannt

} // namespace app
