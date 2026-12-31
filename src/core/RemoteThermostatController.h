#pragma once

#include <cstdint>

#include "EmsEspRestClient.h"
#include "SensorManager.h"
#include "SystemDiscovery.h"

namespace core {

/// Ein Raumgerät, als das sich das Display gegenüber dem Hauptthermostat ausgeben kann.
struct RemoteProfile {
    const char * name; ///< Wert für "control"
    bool         humidity;
    bool         restrictsMaster = false; ///< Hauptthermostat schränkt dann eigene Einstellungen ein, Oberfläche zeigt einen Hinweis
};

/// Warum das Fernthermostat nicht angeboten oder nicht gestartet wird
enum class RemoteResult {
    Ok,
    NoSensor,
    NoMasterThermostat,
    UnsupportedMaster,
    GatewayReadOnly,
    CircuitMissing,
    CircuitNotAssigned,  ///< Display ist einem anderen Heizkreis zugewiesen
    CircuitNotSupported, ///< EMS-ESP simuliert Raumgeräte nur für hc1 bis hc4
    CircuitOccupied,     ///< echtes Raumgerät vorhanden oder eine andere Quelle liefert schon remotetemp
    ProfileNotAvailable, ///< passt nicht zu Hauptthermostat und Sensor
    AlreadyRunning,
    UnsupportedFirmware,
    ConfirmationRequired, ///< möglich, im Kreis misst aber schon jemand, siehe RemoteOptions::assignment
    GatewayError,
    NotAccepted,          ///< der Hauptregler hat das Raumgerät kurz nach dem Start nicht behalten
    Replaced,             ///< im Betrieb beendet, weil "control" auf etwas anderes gestellt wurde
    BlockedBySafetyGuard, ///< TEST_SAFE_MODE ist an, das Gateway wurde nicht verändert
};

struct RemoteOptions {
    static constexpr uint8_t kMax = 4;
    /// ConfirmationRequired: profiles ist gefüllt, start() verlangt aber die ausdrückliche Zustimmung
    RemoteResult             result     = RemoteResult::GatewayError;
    CircuitAssignment        assignment = CircuitAssignment::Unknown;
    const RemoteProfile *    profiles[kMax] = {}; ///< Vorschlag zuerst, ohne abgelehnte
    uint8_t                  count          = 0;
    bool                     fahrenheit     = false;
    /// true: Das Gateway verrät nicht, ob schon eine andere Quelle remotetemp liefert (vor 3.10).
    /// Die Oberfläche muss dann nachfragen, etwa nach einer Hausautomation.
    bool otherSourceUnknown = false;
};

/// Alles, was nach einem Neustart zum Weiterführen oder sauberen Beenden nötig ist.
struct RemoteSession {
    uint8_t hc                  = 0; ///< 0 = keine Sitzung
    bool    humidity            = false;
    bool    fahrenheit          = false;
    char    previousControl[32] = {}; ///< Ausgangswert von "control"
    char    profile[16]         = {}; ///< Raumgerät, als das sich das Display meldet
};

/// Dauerhafter Speicher für die Sitzung, auf dem ESP32 im NVS
class RemoteSessionStore {
  public:
    virtual ~RemoteSessionStore()                    = default;
    virtual bool save(const RemoteSession & session) = 0;
    virtual void clear()                             = 0;
};

/// Startet, betreibt und beendet die Fernthermostat-Simulation von EMS-ESP für einen Heizkreis.
///
/// Start:  control sichern, control setzen, sofort remotetemp (und remotehum) senden
///         und die ersten 90 s öfter prüfen, ob der Hauptregler das Raumgerät behält. Erst danach folgt die Feuchte.
/// Betrieb: jede Minute den neuesten Messwert senden, ohne neue Messung nichts
///          Steht control nicht mehr auf dem eigenen Raumgerät, wird es einmal neu gesetzt. Wird es danach wieder
///          verstellt, endet die Simulation, und die fremde Einstellung bleibt.
/// Stopp:  remotetemp = -1, danach control zurücksetzen. Bei Fehlern wird wiederholt, bis beides gelungen ist.
class RemoteThermostatController {
  public:
    static constexpr uint8_t kMaxCircuit = 4;

    enum class State { Off, Active, Stopping };

    /// EMS-ESP verwirft gleiche Werte innerhalb von 55 s als Wiederholung. Mit 60 s kommt jeder an.
    static constexpr uint32_t kSendIntervalMs  = 60 * 1000;
    static constexpr uint32_t kRetryIntervalMs = 10 * 1000;
    /// EMS-ESP zeigt den geschriebenen Wert, bis es control vom Hauptregler neu gelesen hat, höchstens etwa eine Minute.
    static constexpr uint32_t kAcceptMs = 90 * 1000;
    /// Wird control so bald nach dem Neusetzen wieder verstellt, ist das gewollt, dann endet die Simulation.
    static constexpr uint32_t kRenewedMs = 10 * 60 * 1000;

    RemoteThermostatController(EmsEspRestClient & client, SensorManager & sensors, RemoteSessionStore & store)
        : client_(client)
        , sensors_(sensors)
        , store_(store) {
    }

    /// Ermittelt, was Hauptthermostat, Heizkreis und Sensor gemeinsam hergeben. Liest nur.
    RemoteOptions options(uint8_t hc, uint32_t now);

    /// Prüft alles noch einmal frisch und startet. Schlägt ein Schritt fehl, wird zurückgenommen.
    /// confirmed nur setzen, wenn der Benutzer der Übernahme eines schon zugeordneten Kreises zugestimmt hat.
    RemoteResult start(uint8_t hc, const char * profile, uint32_t now, bool confirmed = false);

    /// Führt nach einem Neustart die gespeicherte Sitzung fort.
    void resume(const RemoteSession & session, uint32_t now);

    void stop(uint32_t now);

    /// Regelmäßig aufrufen, etwa jede Sekunde
    void tick(uint32_t now);

    State state() const {
        return state_;
    }
    /// false, solange nach dem Start noch offen ist, ob der Hauptregler das Raumgerät behält
    bool accepted() const {
        return accepted_;
    }
    /// Warum die letzte Sitzung von selbst endete: NotAccepted, Replaced, NoSensor oder Ok (kein Grund)
    RemoteResult ended() const {
        return ended_;
    }
    const RemoteSession & session() const {
        return session_;
    }

  private:
    ApiStatus sendReading(uint32_t now);
    void      tryStop(uint32_t now);
    ApiStatus sendHumidity(uint32_t now);
    /// true nur, wenn "control" lesbar ist und ein anderes Raumgerät nennt. Der gelesene Wert steht dann in control.
    bool      controlChanged(char * control, size_t size);
    /// Setzt cooling. false: Das Gateway hat nicht geantwortet.
    bool      coolingEnabled(uint8_t hc, bool & cooling);
    /// Bietet das Raumgerät bis zum Neustart des Displays nicht mehr an, solange es andere gibt.
    void      refuse(const char * name);
    void      path(char (&out)[48], const char * entity) const;

    EmsEspRestClient &   client_;
    SensorManager &      sensors_;
    RemoteSessionStore & store_;
    RemoteSession        session_;
    State                state_     = State::Off;
    uint32_t             lastTryAt_ = 0;
    uint32_t             waitMs_    = 0; ///< Abstand bis zum nächsten Versuch
    bool                 suspect_   = false; ///< control passte zuletzt nicht, die nächste Prüfung entscheidet
    bool                 renewed_   = false; ///< control wurde vor Kurzem neu gesetzt
    uint32_t             renewedAt_ = 0;
    uint32_t             startedAt_ = 0;
    uint32_t             sentAt_    = 0; ///< letzte gesendete Temperatur
    bool                 accepted_  = true;  ///< false, bis control nach dem Start kAcceptMs lang gehalten hat
    RemoteResult         ended_     = RemoteResult::Ok;
    uint32_t             refused_   = 0; ///< vom Hauptregler abgelehnte Raumgeräte
};

} // namespace core
