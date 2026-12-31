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
#include "SystemDiscovery.h"
#include "app/week_program.h"

namespace app {

class ProgramService;

enum class Link : uint8_t {
    NotConfigured, ///< WLAN oder Gateway fehlt in den Einstellungen
    WifiConnecting,
    WifiFailed,
    GatewayUnreachable,
    Unauthorized, ///< API-Key fehlt oder ist falsch
    UnsupportedFirmware,
    Online,
};

/// Ob ein Heizkreis gerade Wärme bekommt. Ein laufender Kessel allein sagt das nicht, er kann für einen anderen Kreis heizen.
enum class CircuitHeat : uint8_t {
    Unknown, ///< Der Regler meldet keine berechnete Vorlauftemperatur
    Idle,    ///< fordert keine Wärme an
    Waiting, ///< fordert Wärme an, der Wärmeerzeuger macht aber gerade Pause
    Heating,
};

/// Werte der Hauptansicht für den gewählten Heizkreis. NAN oder leer = Anlage meldet den Wert nicht.
/// Temperaturen in der Einheit des Gateways, siehe SystemInfo::fahrenheit.
struct HomeValues {
    float room               = NAN;
    float roomTarget         = NAN; ///< unter 5 °C: Der Regler heizt gerade nicht
    float roomTargetMin      = NAN;
    float roomTargetMax      = NAN;
    bool  roomTargetWritable = false;
    float outdoor            = NAN;
    float hotWater           = NAN;
    float humidity           = NAN; ///< %
    char  mode[24]           = {};  ///< Betriebsart in der Sprache des Gateways
    char  fault[80]          = {};  ///< Störung im Klartext, leer = keine
    bool  heating            = false; ///< Der Wärmeerzeuger heizt, egal für welchen Heizkreis
    CircuitHeat circuitHeat  = CircuitHeat::Unknown;

    bool  untilNextPoint = false; ///< Eine geänderte Wunschtemperatur gilt jetzt nur bis zum nächsten Schaltpunkt
    bool  overridden     = false; ///< Die Wunschtemperatur wurde so geändert, auch am Regler selbst
    float endTemporary   = NAN;   ///< Wert für "tempautotemp", der die Änderung aufhebt. NAN = keine oder nicht aufhebbar
    bool  vacation       = false; ///< Urlaub läuft, das Zeitprogramm ruht
};

/// Werte der übrigen Anlage für die Übersicht großer Displays. NAN = nicht gemeldet.
struct PlantValues {
    bool  hasHotWater    = false;
    float hotWaterTarget = NAN;
    bool  charging       = false; ///< Warmwasser wird gerade erwärmt
    bool  canHeatOnce    = false; ///< Der Wärmeerzeuger kennt die Einmalladung ("dhw.onetime")
    bool  heatingOnce    = false; ///< Eine Einmalladung läuft
    float flow           = NAN;   ///< Vorlauf am Wärmeerzeuger
    float pressure       = NAN;   ///< bar
    float collector      = NAN;   ///< Solarkollektor
    float solarToday     = NAN;   ///< Ertrag heute in Wh
    bool  solarPump      = false;
};

/// Zeitprogramme, die das Gateway als ganze Woche liefert
enum class Program : uint8_t { Circuit, HotWater, Circulation };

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

/// Generator, Solar und System gibt es nur auf Displays für die ganze Anlage.
enum class List : uint8_t {
    None,
    Circuit,
    HotWater,
    Info,      ///< Messwerte aller Geräte
    Generator, ///< Kessel oder Wärmepumpe, ohne Warmwasser
    Solar,
    System, ///< Regler ohne Heizkreise, Mischer, Lüftung, Pool
};
enum class ListState : uint8_t { Empty, Loading, Ready, Failed };
enum class WriteState : uint8_t { Idle, Pending, Done, Failed };

class HeatingService {
  public:
    virtual ~HeatingService() = default;

    // Diese drei und plant() liefern Kopien und sind aus jedem Task erlaubt, alles andere nur aus loop().
    virtual Link       link()                         = 0;
    virtual HomeValues home()                         = 0;
    virtual bool       system(core::SystemInfo & out) = 0; ///< false, solange die Anlage nicht ausgelesen ist

    /// Wie home(), aber für einen beliebigen Heizkreis. Kleine Displays kennen nur den zugewiesenen.
    virtual HomeValues circuit(uint8_t) {
        return home();
    }
    virtual PlantValues plant() {
        return {};
    }

    /// Wochenprogramm. false, wenn der Regler oder die Firmware keines liefert oder es noch fehlt.
    /// Circuit wird immer gelesen, die beiden anderen nur, solange die Liste HotWater offen ist.
    virtual bool program(Program, WeekProgram &) {
        return false;
    }

    /// Wochenprogramm eines beliebigen Heizkreises
    virtual bool circuitProgram(uint8_t, WeekProgram & out) {
        return program(Program::Circuit, out);
    }

    /// Zeitprogramme zum Bearbeiten, aus jedem Task erlaubt. nullptr: gibt es nicht
    virtual ProgramService * programs() {
        return nullptr;
    }

    /// Heizkreis, den List::Circuit zeigt. 0 = der zugewiesene. Vor openList() aufrufen.
    virtual void viewCircuit(uint8_t) {
    }

    /// Lädt eine Liste im Hintergrund. Es liegt immer nur eine im RAM, None gibt sie frei.
    virtual void      openList(List list)                                             = 0;
    virtual ListState listState()                                                     = 0;
    virtual uint32_t  listRevision()                                                  = 0; ///< ändert sich mit jedem neuen Stand
    virtual size_t    listSize()                                                      = 0;
    virtual bool      item(size_t index, Item & out)                                  = 0;
    virtual bool      option(size_t index, uint8_t option, char * out, size_t size) = 0; ///< Auswahltext bei Enum

    /// Schreibt im Hintergrund, immer über die Prüfung in SafetyGuard. false, wenn noch ein Auftrag läuft.
    virtual bool            write(const char * device, const char * name, const char * text) = 0;
    virtual bool            write(const char * device, const char * name, float value)       = 0;
    virtual WriteState      writeState()                                                     = 0;
    virtual core::ApiStatus writeResult()                                                    = 0; ///< Grund bei Failed

    virtual uint32_t                localTime()            = 0; ///< Ortszeit in Sekunden seit 1970, 0 = Uhr nicht gestellt. Aus jedem Task
    virtual core::CircuitAssignment assignment(uint8_t hc) = 0; ///< Unknown, solange nicht gelesen

    /// Nach geänderten Einstellungen aufrufen: verbindet neu und liest die Anlage neu ein.
    virtual void settingsChanged() = 0;
};

/// Arbeit, die den REST-Client braucht, z. B. das Fernthermostat. Läuft im Netzwerk-Task,
/// etwa jede Sekunde und nur bei Link::Online. Nur dort darf der Client benutzt werden.
class GatewayJob {
  public:
    virtual ~GatewayJob()                                           = default;
    virtual void run(core::EmsEspRestClient & client, uint32_t now) = 0;

    /// Vor einem Wechsel von Heizkreis oder Gateway, etwa jede Sekunde, bis true kommt.
    /// Das Fernthermostat beendet sich damit sauber im alten Heizkreis.
    virtual bool release(core::EmsEspRestClient &, uint32_t) {
        return true;
    }
};

} // namespace app
