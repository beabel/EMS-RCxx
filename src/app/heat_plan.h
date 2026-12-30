/**
 * @file heat_plan.h
 * Zeitprogramm so, wie Menschen es einstellen: Heizzeiten "von bis" je Tag statt einzelner Schaltpunkte.
 * Gemeinsame Grundlage von Display und Weboberfläche, ohne Arduino-Header.
 *
 * Jeder Tag hat eine Stufe für die übrige Zeit (rest). Sie gilt ab dem Ende einer Heizzeit bis zur nächsten, also auch
 * noch am nächsten Morgen. Eine Heizzeit darf über Mitternacht reichen, dann ist end größer als 1440.
 */
#pragma once

#include "app/program_points.h"

namespace app {

struct HeatPeriod {
    uint16_t start; ///< Minuten seit Mitternacht
    uint16_t end;   ///< bis 2880, ab 1440 am nächsten Tag
    uint8_t  level;

    bool operator==(const HeatPeriod & other) const {
        return start == other.start && end == other.end && level == other.level;
    }
};

struct DayPlan {
    static constexpr uint8_t kMax = 12; ///< RC35 hat keine Grenze je Tag

    HeatPeriod periods[kMax];
    uint8_t    count = 0;
    uint8_t    rest  = 0;

    bool operator==(const DayPlan & other) const;
    bool operator!=(const DayPlan & other) const {
        return !(*this == other);
    }
};

struct HeatPlan {
    static constexpr uint16_t kDay = 1440;

    DayPlan days[7]; ///< 0 = Montag

    /// Stufe, die um 0 Uhr noch vom Vortag gilt
    uint8_t before(uint8_t day) const;
};

/// false, wenn ein Tag mehr Heizzeiten hat, als sich darstellen lassen
bool planFromPoints(const ProgramPoints & points, HeatPlan & out);

enum class PlanError : uint8_t { None, Invalid, Overlap, TooMany };

/// Schaltpunkte für "plan". Was sich gegenüber "stored" nicht geändert hat, bleibt auf seinem Platz.
PlanError pointsFromPlan(const ProgramPoints & stored, const HeatPlan & plan, ProgramPoints & out);

/// Übernimmt "day" für alle Tage in "mask" (Bit 0 = Montag)
void applyDay(HeatPlan & plan, uint8_t mask, const DayPlan & day);

/// Tage, die genauso sind wie "day"
uint8_t sameDays(const HeatPlan & plan, uint8_t day);

/// Erlaubter Bereich für Anfang oder Ende einer Heizzeit von "draft", wenn er für die Tage in "mask" gelten soll
void periodRange(const HeatPlan & plan, uint8_t mask, const DayPlan & draft, uint8_t index, bool end, uint8_t step, uint16_t & low, uint16_t & high);

/// Fügt eine Heizzeit in die größte Lücke ein. Liefert ihre Stelle oder -1, wenn nichts mehr passt.
int addPeriod(const ProgramPoints & stored, const HeatPlan & plan, uint8_t mask, DayPlan & draft);

void removePeriod(DayPlan & draft, uint8_t index);

/// Was an einem Tag wann gilt, lückenlos von 0 bis 1440, für die farbige Leiste
struct DaySegment {
    uint16_t start;
    uint16_t end;
    uint8_t  level;
};
constexpr uint8_t kMaxSegments = 2 * DayPlan::kMax + 2;
uint8_t daySegments(const HeatPlan & plan, uint8_t day, DaySegment (&out)[kMaxSegments]);

/// Stufen, zwischen denen dieses Programm wählen lässt, kalt zuerst. 0 bei Temperaturen und bei festen Stufen.
uint8_t programLevels(const ProgramPoints & points, uint8_t (&out)[WeekProgram::Other]);

} // namespace app
