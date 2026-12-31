/**
 * @file settings.h
 * Dauerhafte Einstellungen des Displays. Ohne Arduino-Header, damit Oberfläche und Tests am PC bauen.
 */
#pragma once

#include <cstdint>

namespace app {

/// Neue Werte nur hinten anfügen, die Zahlen stehen im Speicher des Displays.
enum class SensorType : uint8_t { None, Dht11, Dht22, Ds18b20, Sht3x, Bme280, Auto };

/// Alle Texte enden mit einem Nullbyte. Leerer Text = noch nicht eingerichtet.
struct Settings {
    char wifiSsid[33]     = {};
    char wifiPassword[65] = {}; ///< geheim: nie ins Log, nie über die Weboberfläche ausgeben
    char gatewayHost[64]  = {}; ///< IP-Adresse oder Hostname ohne http://
    char gatewayKey[193]  = {}; ///< geheim, wie wifiPassword. Bis EMS-ESP 3.9 ein JWT mit bis zu 160 Zeichen

    char setupCode[9]    = {}; ///< geheim. Würfelt der SettingsStore beim ersten Start: Passwort des Zugangspunkts und
                               ///< erstes Passwort der Weboberfläche. Nur das Display zeigt ihn.
    char webPassword[97] = {}; ///< geheim. Salz und Prüfsumme als Hex, leer = setupCode gilt
    char webLogins[97]   = {}; ///< geheim. Bis zu drei Anmeldungen mit "Angemeldet bleiben", je 32 Zeichen, neueste vorn
    char timezone[48]    = "CET-1CEST,M3.5.0,M10.5.0/3"; ///< POSIX-Zeitzone
    char timeServer[64]  = {}; ///< eigener Zeitserver, leer = automatisch, siehe time_server.h

    uint8_t circuit = 0; ///< Heizkreis dieses Displays, 0 = noch keiner gewählt

    SensorType sensor            = SensorType::Auto; ///< Auto sucht am Sensorstecker
    int8_t     sensorDataPin     = -1; ///< -1 = beide Pins aus hal::BOARD probieren
    float      temperatureOffset = 0;  ///< K
    float      humidityOffset    = 0;  ///< Prozentpunkte

    char    language[4]      = {}; ///< Sprache des Displays wie in locales/, z. B. "de". Leer = noch nicht gewählt
    uint8_t menuLevel        = 0;  ///< 0 Standard, 1 Erweitert, 2 Fachmann, 3 Minimal
    char    pin[5]           = {}; ///< Fachmann-PIN, geheim wie wifiPassword. Leer = keine PIN
    uint8_t brightness       = 80; ///< %
    uint8_t screenOffMinutes = 5;  ///< 0 = nie
    uint8_t standbyBrightness = 0; ///< danach: 0 = Bildschirm aus, sonst Uhr und Temperatur mit so viel %
    uint8_t flipped          = 0;  ///< 1 = Bild und Touch um 180° gedreht
    uint8_t demo             = 0;  ///< 1 = erfundene Anlage statt Gateway, siehe demo_gateway.h

    // Nur auf Displays für die ganze Anlage
    static constexpr uint8_t kNamedCircuits = 8;

    uint8_t hiddenCircuits = 0; ///< abgewählte Heizkreise, Bit 0 = hc1
    uint8_t hiddenParts    = 0; ///< abgewählte Teile der Anlage, Bits wie ui::Part
    uint8_t viewChosen     = 0; ///< 1 = die Auswahl wurde in der Einrichtung einmal bestätigt
    char    circuitNames[kNamedCircuits][17] = {}; ///< eigene Namen, leer = "Heizkreis 1"
};

/// Auf dem ESP32 im NVS, in Tests im RAM. Aufrufe sind aus jedem Task erlaubt.
class SettingsStore {
  public:
    virtual ~SettingsStore()                      = default;
    virtual Settings load()                       = 0; ///< Kopie des aktuellen Stands
    virtual bool     save(const Settings & value) = 0; ///< false, wenn nicht gespeichert wurde
};

} // namespace app
