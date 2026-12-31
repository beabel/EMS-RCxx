#pragma once

#include <cstdint>

#include "HttpTransport.h"

// Rolle des Boards: 1 = kleine Raum-Bedieneinheit für einen Heizkreis und Warmwasser (2,8"-Display)
#ifndef DEVICE_ROLE_SINGLE_ZONE_RC2XX
#define DEVICE_ROLE_SINGLE_ZONE_RC2XX 0
#endif

namespace core {

constexpr bool kBuildSingleCircuit = DEVICE_ROLE_SINGLE_ZONE_RC2XX != 0;

/// Prüft jede Anfrage, bevor sie das Gerät verlässt. Erlaubt ist nur, was hier ausdrücklich zugelassen ist.
///
/// Auch GET wird geprüft, denn EMS-ESP führt über GET Befehle aus: /api/system/restart startet das
/// Gateway neu, /api/commands/<name> und /api/profiles/<name> lösen gespeicherte Aktionen aus, und
/// /api?device=...&data=... schreibt Werte.
bool isRequestAllowed(HttpMethod method, const char * path);

/// Was ein Display für nur einen Heizkreis ändern darf: diesen Heizkreis und Warmwasser.
bool isInSingleCircuitScope(const char * path, uint8_t hc);

} // namespace core
