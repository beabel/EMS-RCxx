/**
 * @file board.h
 * Eigenschaften der unterstützten Boards. Der übrige Code fragt nur diese
 * Werte ab und enthält keine eigenen Fallunterscheidungen je Board.
 * Bewusst ohne Arduino-Header, damit die Datei auch am PC baut.
 */
#pragma once

#include <cstdint>

namespace hal {

/// Rolle der Bedieneinheit.
enum class DeviceRole : uint8_t {
    SingleZone, ///< RC2xx: genau ein Heizkreis
    System      ///< RC3xx: ganze Anlage, bis zu vier Heizkreise
};

struct BoardCapabilities {
    const char * name;
    uint16_t     width;
    uint16_t     height;
    DeviceRole   role;
    bool         hasPsram;
    int8_t       sensorDataPin; ///< Datenpin für DHT/DS18B20, zugleich I2C SDA; -1 = keiner
    int8_t       sensorSclPin;  ///< I2C SCL; -1 = keiner

    constexpr uint8_t maxHeatingCircuits() const {
        return role == DeviceRole::SingleZone ? 1 : 4;
    }
};

inline constexpr BoardCapabilities ESP32_2432S028{"ESP32-2432S028", 320, 240, DeviceRole::SingleZone, false, 27, 22};
inline constexpr BoardCapabilities ESP32_8048S050C{"ESP32-8048S050C", 800, 480, DeviceRole::System, true, 17, 18};
inline constexpr BoardCapabilities ES3R50T{"ES3R50T", 800, 480, DeviceRole::System, true, 17, 18};
inline constexpr BoardCapabilities SIMULATOR_LARGE{"Simulator", 800, 480, DeviceRole::System, true, -1, -1};
inline constexpr BoardCapabilities SIMULATOR_SMALL{"Simulator", 320, 240, DeviceRole::SingleZone, false, -1, -1};

#if defined(BOARD_ESP32_2432S028)
inline constexpr const BoardCapabilities & BOARD = ESP32_2432S028;
#elif defined(BOARD_ESP32_8048S050C)
inline constexpr const BoardCapabilities & BOARD = ESP32_8048S050C;
#elif defined(BOARD_ES3R50T)
inline constexpr const BoardCapabilities & BOARD = ES3R50T;
#elif defined(BOARD_SIMULATOR_800X480)
inline constexpr const BoardCapabilities & BOARD = SIMULATOR_LARGE;
#elif defined(BOARD_SIMULATOR_320X240)
inline constexpr const BoardCapabilities & BOARD = SIMULATOR_SMALL;
#endif

} // namespace hal
