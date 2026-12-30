/**
 * @file week_program.h
 * Wochenprogramm eines Kreises. Aufbau nach "switchprogram" von EMS-ESP ab 3.10: sieben Tage mit je sechs festen
 * Plätzen, die leer sein dürfen. Ohne Arduino-Header, damit alles am PC testbar ist.
 */
#pragma once

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>

namespace app {

struct WeekProgram {
    static constexpr uint8_t  kDays  = 7;
    static constexpr uint8_t  kSlots = 6;
    static constexpr uint16_t kEmpty = 0xFFFF;

    enum Level : uint8_t { Off, Eco, EcoPlus, Comfort, On, T1, T2, T3, T4, Other }; ///< T1 bis T4: Moduline und RC20RF, aufsteigend warm

    struct Slot {
        uint16_t minutes = kEmpty; ///< seit Mitternacht
        uint8_t  value   = Other; ///< Level, bei absolute halbe Grad
    };

    bool absolute  = false; ///< Temperaturen statt Stufen
    bool timesOnly = false; ///< RC200, CW100 und Verwandte: Stufen liegen fest, Uhrzeiten müssen aufsteigen
    bool editable  = false;
    Slot days[kDays][kSlots]; ///< Tag 0 = Montag

    /// Der Punkt, der nach "minutes" als nächster kommt. false, wenn das Programm leer ist.
    bool next(uint8_t day, uint16_t minutes, uint8_t & daysAhead, Slot & out) const;

    /// Der Punkt, der gerade gilt, auch wenn er von einem Vortag stammt.
    bool current(uint8_t day, uint16_t minutes, Slot & out) const;
};

/// Name einer Stufe in der Schreibweise des Gateways: "comfort", "eco" oder "21.5"
void programMode(const WeekProgram & program, const WeekProgram::Slot & slot, char * out, size_t size);

/// Antwort von .../switchprogram übernehmen. false, solange das Gateway noch nicht alle Tage kennt.
bool parseWeekProgram(JsonVariantConst json, WeekProgram & out);
void filterWeekProgram(JsonDocument & filter); ///< Felder, die parseWeekProgram() braucht

} // namespace app
