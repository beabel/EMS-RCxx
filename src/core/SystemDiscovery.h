#pragma once

#include <cstdint>

#include "EmsEspRestClient.h"

namespace core {

constexpr uint8_t kMaxDevices         = 16;
constexpr uint8_t kMaxHeatingCircuits = 8;

struct DeviceInfo {
    char     type[16];  ///< z. B. "thermostat", "boiler"
    char     name[32];  ///< vom Nutzer umbenennbar, daher nur zur Anzeige
    uint8_t  deviceId;  ///< Busadresse, 0 bei Geräten ohne Adresse
    uint16_t productId;
};

/// Was die Anlage tatsächlich hergibt. Grundlage dafür, was das Display anbietet.
struct SystemInfo {
    char       version[24];
    bool       writable;   ///< false im Nur-Lese-Modus oder wenn das Gateway ihn nicht meldet
    bool       fahrenheit; ///< Gateway rechnet in °F
    uint32_t   clock;      ///< Uhrzeit des Gateways in Sekunden seit 1970 (UTC), 0 wenn sie nicht gestellt ist
    char       timeServer[64]; ///< im Gateway eingetragener Zeitserver, leer wenn es keinen benutzt
    bool       truncated;  ///< mehr als kMaxDevices Geräte gemeldet, "devices" ist unvollständig
    DeviceInfo master;     ///< Hauptthermostat, deviceId 0 = keins
    DeviceInfo devices[kMaxDevices];
    uint8_t    deviceCount;
    uint8_t    heatingCircuits; ///< Bit 0 = hc1 ... Bit 7 = hc8
    uint8_t    physicalRemotes; ///< gleiche Bits: Heizkreise mit Raumgerät am Bus
    uint8_t    certainRemotes;  ///< davon die, deren Raumgerät sicher nicht vom Gateway simuliert wird

    bool hasDevice(const char * type) const;
    bool hasHeatingCircuit(uint8_t hc) const;
    bool hasPhysicalRemote(uint8_t hc) const;
    /// EMS-ESP führt ein selbst simuliertes Raumgerät unter Umständen bis zum Neustart als Gerät weiter. Dann false.
    bool hasCertainRemote(uint8_t hc) const;
    bool hasMasterThermostat() const {
        return master.deviceId != 0;
    }
};

/// Liest die Anlage aus, ohne Annahmen über Hersteller, Regler oder Zahl der Heizkreise. Sendet ausschließlich GET.
[[nodiscard]] ApiStatus discoverSystem(EmsEspRestClient & client, SystemInfo & out);

/// Wer im Raum eines Heizkreises misst
enum class CircuitAssignment {
    Unknown,    ///< nicht feststellbar, etwa weil das Gateway gerade erst gestartet ist
    Free,       ///< niemand misst dort
    Master,     ///< der Hauptregler sitzt in diesem Heizkreis und misst die Raumtemperatur selbst
    RoomDevice, ///< Raumgerät vorhanden oder eingetragen, auch wenn das Gateway es gerade nicht sieht
};

/// Erkennt aus den EMS-Werten, wem ein Heizkreis zugeordnet ist. Liest nur.
[[nodiscard]] ApiStatus readAssignment(EmsEspRestClient & client, const SystemInfo & system, uint8_t hc, CircuitAssignment & out);

} // namespace core
