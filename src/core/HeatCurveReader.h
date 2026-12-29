#pragma once

#include <cmath>

#include "EmsEspRestClient.h"

namespace core {

/// Wonach der Regler die Vorlauftemperatur bestimmt. Nur bei Weather wirkt die Heizkurve.
enum class CurveMode : uint8_t {
    Unknown, ///< vom Gateway nicht oder unbekannt gemeldet
    Weather, ///< außentemperaturgeführt, mit oder ohne Fußpunkt
    Room,    ///< raumtemperaturgeführt
    Other,   ///< Leistung oder konstant
    Off,     ///< Heizkreis abgeschaltet
};

/// Kurvenwerte und Messwerte eines Heizkreises in °C und K. NAN heißt: Diese Anlage meldet den Wert nicht.
struct HeatCurveReading {
    CurveMode mode        = CurveMode::Unknown;
    bool      floor       = false; ///< Fußbodenheizung
    bool      boost       = false;
    float     design      = NAN; ///< Auslegungstemperatur, Vorlauf am kältesten Tag
    float     designMin   = NAN;
    float     designMax   = NAN;
    float     offset      = NAN; ///< Parallelverschiebung
    float     offsetMin   = NAN;
    float     offsetMax   = NAN;
    float     minFlow     = NAN;
    float     maxFlow     = NAN;
    float     flowTarget  = NAN; ///< Vorlauf-Soll des Reglers, 0 = heizt gerade nicht
    float     roomTarget  = NAN;
    float     room        = NAN; ///< Messwert des Reglers. Ein eigener Sensor des Displays hat Vorrang.
    float     roomControl = NAN; ///< was der Regler wegen der Raumtemperatur schon am Vorlauf korrigiert
    float     outdoor     = NAN; ///< möglichst gedämpft, damit rechnet auch der Regler
    float     minOutdoor  = NAN; ///< kälteste Außentemperatur der Kurve. Wird nur bei raumgeführter Regelung gelesen.
};

/// Liest alles, was die lernende Heizkurve braucht. Sendet ausschließlich GET.
/// "fahrenheit" kommt aus SystemInfo.
[[nodiscard]] ApiStatus readHeatCurve(EmsEspRestClient & client, uint8_t hc, bool fahrenheit, HeatCurveReading & out);

} // namespace core
