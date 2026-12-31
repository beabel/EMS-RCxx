/**
 * @file view_rules.h
 * Was ein Display für die ganze Anlage zeigt: alles, was das Gateway meldet, ohne das, was in der Einrichtung
 * abgewählt wurde. Gespeichert wird das Abgewählte, damit neu gefundene Geräte von selbst erscheinen. Ohne LVGL.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "SystemDiscovery.h"
#include "app/settings.h"

namespace ui {

/// Teile der Anlage neben den Heizkreisen, Bits wie in app::Settings::hiddenParts. Neue nur hinten anfügen.
enum Part : uint8_t {
    PartHotWater    = 1,
    PartCirculation = 2,
    // 4 war Urlaub und bleibt frei, die Bits sind auf den Displays gespeichert.
    PartGenerator   = 8, ///< Kessel oder Wärmepumpe
    PartSolar       = 16,
    PartSystem      = 32, ///< Regler, Mischer, Lüftung, Pool
};
constexpr uint8_t kPartCount = 6; ///< Bits samt dem freien

/// hotWater: Ob es Warmwasser gibt, steht nicht in der Geräteliste, sondern zeigt sich erst an den Werten.
uint8_t availableParts(const core::SystemInfo & info, bool hotWater);
uint8_t visibleParts(const core::SystemInfo & info, bool hotWater, const app::Settings & settings);
uint8_t visibleCircuits(const core::SystemInfo & info, const app::Settings & settings); ///< Bit 0 = hc1

uint8_t countBits(uint8_t bits);
uint8_t circuitAt(uint8_t bits, size_t index); ///< 1 bis 8, 0 = gibt es nicht

/// Zu welchem Teil ein Gerätetyp des Gateways gehört
Part partOf(const char * device);

/// Heizkreis im Namen einer Entität, z. B. 2 bei "hc2.seltemp", sonst 0
uint8_t circuitOf(const char * name);

/// Eigener Name eines Heizkreises, sonst leer
const char * ownCircuitName(const app::Settings & settings, uint8_t hc);

} // namespace ui
