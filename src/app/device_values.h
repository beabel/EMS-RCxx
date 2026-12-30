/**
 * @file device_values.h
 * Werte des Displays selbst für die Systemseite. Ohne Arduino-Header, damit der Simulator erfundene einsetzen kann.
 */
#pragma once

#include <cstdint>

namespace app {

enum class RestartReason : uint8_t { PowerOn, Wanted, Crash, Frozen, LowVoltage, Other };

struct DeviceValues {
    const char *  board         = "";
    const char *  panel         = ""; ///< erkannter Display-Chip, leer = steht nicht zur Wahl
    char          chip[24]      = {};
    uint8_t       cores         = 0;
    uint16_t      mhz           = 0;
    char          mac[18]       = {};
    uint32_t      uptime        = 0; ///< s
    RestartReason restart       = RestartReason::Other;
    uint32_t      freeHeap      = 0; ///< Byte, nur interner Speicher
    uint32_t      lowestHeap    = 0; ///< kleinster Wert seit dem Start
    uint32_t      freePsram     = 0;
    uint32_t      psram         = 0; ///< 0 = keiner vorhanden
    uint32_t      firmwareSize  = 0;
    uint32_t      firmwareSpace = 0; ///< so groß darf eine Firmware höchstens sein
};

} // namespace app
