/**
 * @file heating_service.h
 * Einzige Verbindung zwischen Oberfläche und Gateway.
 *
 * Alle Netzwerkzugriffe laufen in einem eigenen Task. Die Oberfläche ruft diese Schnittstelle aus loop() auf,
 * keine Methode wartet auf das Netz. LVGL wird nur aus loop() benutzt.
 * Ohne Arduino-Header, damit der Simulator eine Nachbildung einsetzen kann.
 */
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "EmsEspRestClient.h"
#include "EntityCatalog.h"
#include "HeatCurveLearner.h"
#include "SystemDiscovery.h"

namespace app {

enum class Link : uint8_t {
    NotConfigured, ///< WLAN oder Gateway fehlt in den Einstellungen
    WifiConnecting,
    WifiFailed,
    GatewayUnreachable,
    Unauthorized, ///< API-Key fehlt oder ist falsch
    UnsupportedFirmware,
    Online,
};

/// Werte der Hauptansicht für den gewählten Heizkreis. NAN oder leer = Anlage meldet den Wert nicht.
struct HomeValues {
    float room       = NAN; ///< °C
    float roomTarget = NAN;
    float targetMin  = NAN; ///< Grenzen für roomTarget, NAN = nicht änderbar
    float targetMax  = NAN;
    float outdoor    = NAN;
    float hotWater   = NAN;
    float humidity   = NAN; ///< %
    char  mode[24]   = {}; ///< Betriebsart in der Sprache des Gateways
    char  fault[80]  = {}; ///< Störung im Klartext, leer = keine
    bool  heating    = false;
};

struct WifiNetwork {
    char   ssid[33];
    int8_t rssi; ///< dBm
    bool   secured;
};

/// Ein Eintrag der geöffneten Liste, Aufbau wie core::EntityInfo.
struct Item {
    char             device[16];
    char             name[40]; ///< mit Kreis, z. B. "hc2.seltemp"
    char             label[80];
    char             unit[12];
    char             value[80];
    core::EntityType type;
    bool             writable;
    bool             hasRange;
    float            min;
    float            max;
    uint8_t          optionCount;
};

enum class List : uint8_t { None, Circuit, HotWater, Holiday, Info };
enum class ListState : uint8_t { Empty, Loading, Ready, Failed };
enum class WriteState : uint8_t { Idle, Pending, Done, Failed };

class HeatingService {
  public:
    virtual ~HeatingService() = default;

    virtual Link       link()                         = 0;
    virtual HomeValues home()                         = 0;
    virtual bool       system(core::SystemInfo & out) = 0; ///< false, solange die Anlage nicht ausgelesen ist

    /// Lädt eine Liste im Hintergrund. Es liegt immer nur eine im RAM, None gibt sie frei.
    virtual void      openList(List list)                                             = 0;
    virtual ListState listState()                                                     = 0;
    virtual uint32_t  listRevision()                                                  = 0; ///< ändert sich mit jedem neuen Stand
    virtual size_t    listSize()                                                      = 0;
    virtual bool      item(size_t index, Item & out)                                  = 0;
    virtual bool      option(size_t index, uint8_t option, char * out, size_t size) = 0; ///< Auswahltext bei Enum

    /// Schreibt im Hintergrund, immer durch den Schreibschutz. false, wenn noch ein Auftrag läuft.
    virtual bool            write(const char * device, const char * name, const char * text) = 0;
    virtual bool            write(const char * device, const char * name, float value)       = 0;
    virtual WriteState      writeState()                                                     = 0;
    virtual core::ApiStatus writeResult()                                                    = 0; ///< Grund bei Failed

    /// WLAN-Suche im Hintergrund, auch bei Link::NotConfigured.
    virtual void      scanWifi()                             = 0;
    virtual ListState wifiState()                            = 0;
    virtual size_t    wifiCount()                            = 0;
    virtual bool      wifi(size_t index, WifiNetwork & out) = 0;

    virtual uint32_t                localTime()            = 0; ///< Ortszeit in Sekunden seit 1970, 0 = Uhr nicht gestellt
    virtual core::CurveAdvice       curveAdvice()          = 0; ///< Vorschlag der lernenden Heizkurve
    virtual core::CircuitAssignment assignment(uint8_t hc) = 0; ///< Unknown, solange nicht gelesen

    /// Nach geänderten Einstellungen aufrufen: verbindet neu und liest die Anlage neu ein.
    virtual void settingsChanged() = 0;
};

/// Arbeit, die den REST-Client braucht, z. B. das Fernthermostat. Läuft im Netzwerk-Task,
/// etwa jede Sekunde und nur bei Link::Online. Nur dort darf der Client benutzt werden.
class GatewayJob {
  public:
    virtual ~GatewayJob()                                        = default;
    virtual void run(core::EmsEspRestClient & client, uint32_t now) = 0;
};

} // namespace app
