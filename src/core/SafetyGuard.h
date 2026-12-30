#pragma once

#include <cstdint>

#include "HttpTransport.h"

// Ohne ausdrückliche Angabe ist der Schreibschutz an. Nur die Produktiv-Firmware setzt -DTEST_SAFE_MODE=0.
// Für erste Schreibversuche an einer echten Anlage: 2 lässt nur die Solltemperatur eines Heizkreises zu (auch aufheben), 3 dazu das
// simulierte Raumgerät.
#ifndef TEST_SAFE_MODE
#define TEST_SAFE_MODE 1
#endif

// Rolle des Boards: 1 = kleine Raum-Bedieneinheit für einen Heizkreis, Warmwasser und Urlaub (2,8"-Display)
#ifndef DEVICE_ROLE_SINGLE_ZONE_RC2XX
#define DEVICE_ROLE_SINGLE_ZONE_RC2XX 0
#endif

namespace core {

constexpr bool kBuildSingleCircuit = DEVICE_ROLE_SINGLE_ZONE_RC2XX != 0;

enum class WritePolicy {
    TestEntitiesOnly,    ///< Schreiben nur auf /api/custom/test_*
    RoomTargetOnly,      ///< Schreiben nur auf seltemp und tempautotemp eines Heizkreises
    RoomTargetAndRemote, ///< dazu control, remotetemp und remotehum für das simulierte Raumgerät
    Production,          ///< Schreiben auf Heizungs-Entitäten, aber nie auf Systembefehle
};

constexpr WritePolicy kBuildWritePolicy = TEST_SAFE_MODE == 0   ? WritePolicy::Production
                                          : TEST_SAFE_MODE == 2 ? WritePolicy::RoomTargetOnly
                                          : TEST_SAFE_MODE == 3 ? WritePolicy::RoomTargetAndRemote
                                                                : WritePolicy::TestEntitiesOnly;

/// Prüft jede Anfrage, bevor sie das Gerät verlässt. Erlaubt ist nur, was hier ausdrücklich zugelassen ist.
///
/// Auch GET wird geprüft, denn EMS-ESP führt über GET Befehle aus: /api/system/restart startet das
/// Gateway neu, /api/commands/<name> und /api/profiles/<name> lösen gespeicherte Aktionen aus, und
/// /api?device=...&data=... schreibt Werte.
bool isRequestAllowed(WritePolicy policy, HttpMethod method, const char * path);

/// Was ein Display für nur einen Heizkreis ändern darf: diesen Heizkreis, Warmwasser und Urlaub.
bool isInSingleCircuitScope(const char * path, uint8_t hc);

/// Urlaubseinstellungen ohne Heizkreis (thermostat/absent, thermostat/vacations). Sie können die ganze Anlage
/// betreffen, die Oberfläche muss darauf hinweisen.
bool isSystemWideHoliday(const char * path);

/// Prüft den Speicherort einer Custom Entity ("ram", "nvs" oder "ems").
/// Eine Entität mit "ems" schreibt auf den EMS-Bus, also in die echte Heizung, auch wenn sie test_* heißt.
bool isTestStorage(const char * storage);

} // namespace core
