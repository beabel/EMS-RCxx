/**
 * @file settings.h
 * Dauerhafte Einstellungen des Displays. Ohne Arduino-Header, damit Oberfläche und Tests am PC bauen.
 */
#pragma once

#include <cstdint>

namespace app {

enum class SensorType : uint8_t { None, Dht11, Dht22, Ds18b20, Sht3x, Bme280 };

/// Alle Texte enden mit einem Nullbyte. Leerer Text = noch nicht eingerichtet.
struct Settings {
    char wifiSsid[33]     = {};
    char wifiPassword[65] = {}; ///< geheim: nie ins Log, nie über die Weboberfläche ausgeben
    char gatewayHost[64]  = {}; ///< IP-Adresse oder Hostname ohne http://
    char gatewayKey[65]   = {}; ///< geheim, wie wifiPassword

    uint8_t circuit = 0; ///< Heizkreis dieses Displays, 0 = noch keiner gewählt

    SensorType sensor            = SensorType::None;
    int8_t     sensorDataPin     = -1; ///< -1 = Vorgabe aus hal::BOARD
    int8_t     sensorSclPin      = -1; ///< -1 = Vorgabe aus hal::BOARD, nur für I2C
    float      temperatureOffset = 0;  ///< K
    float      humidityOffset    = 0;  ///< Prozentpunkte

    uint8_t menuLevel        = 0;  ///< 0 Standard, 1 Erweitert, 2 Fachmann
    char    pin[5]           = {}; ///< Fachmann-PIN, geheim wie wifiPassword. Leer = keine PIN
    uint8_t brightness       = 80; ///< %
    uint8_t screenOffMinutes = 5;  ///< 0 = nie
};

/// Auf dem ESP32 im NVS, in Tests im RAM. Aufrufe sind aus jedem Task erlaubt.
class SettingsStore {
  public:
    virtual ~SettingsStore()                      = default;
    virtual Settings load()                       = 0; ///< Kopie des aktuellen Stands
    virtual bool     save(const Settings & value) = 0; ///< false, wenn nicht gespeichert wurde
};

} // namespace app
