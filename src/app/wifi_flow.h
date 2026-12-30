/**
 * @file wifi_flow.h
 * Entscheidet, wann das Display sich mit dem WLAN verbindet und wann es den eigenen Zugangspunkt öffnet.
 * Ohne Arduino-Header, damit der Ablauf am PC testbar ist.
 */
#pragma once

#include <cstdint>

namespace app {

/// Was der Ablauf vom Funkmodul braucht.
class WifiRadio {
  public:
    virtual ~WifiRadio() = default;

    virtual bool connected()                                       = 0;
    virtual void connect(const char * ssid, const char * password) = 0; ///< wartet nicht auf das Ergebnis
    virtual void disconnect()                                      = 0;
    virtual void openAccessPoint()                                 = 0;
    virtual void closeAccessPoint()                                = 0;
    virtual bool accessPointInUse()                                = 0; ///< jemand ist mit dem Zugangspunkt verbunden
    virtual bool scan()                                            = 0; ///< startet eine Suche
    virtual bool radioScanning()                                   = 0; ///< eine Suche läuft
    virtual int  signal()                                          = 0; ///< Empfang des verbundenen Senders in dBm
    virtual int  strongest()                                       = 0; ///< stärkster Sender des eingestellten WLAN bei der letzten Suche in dBm, kNoSignal = keiner
    static constexpr int kNoSignal                                 = -128;
};

enum class WifiPhase : uint8_t { NotConfigured, Connecting, Failed, Connected };

/// Verbindet immer wieder neu. Der Zugangspunkt ist offen, bis eine Verbindung mit neuen Zugangsdaten gelingt,
/// und wenn das WLAN länger fehlt. So sperrt weder ein Tippfehler noch ein neuer Router aus.
///
/// Hat das WLAN mehrere Sender (Mesh, Repeater) und bleibt der Empfang schwach, wechselt er zu einem deutlich
/// stärkeren. Dabei ist die Verbindung wenige Sekunden weg, deshalb nur selten und nur, wenn nichts zu tun ist.
class WifiFlow {
  public:
    static constexpr uint32_t kAttemptMs    = 20 * 1000;
    static constexpr uint32_t kFirstPauseMs = 5 * 1000; ///< verdoppelt sich bis kMaxPauseMs
    static constexpr uint32_t kMaxPauseMs   = 60 * 1000;
    static constexpr uint32_t kOpenAfterMs  = 3 * 60 * 1000;
    static constexpr uint32_t kCloseAfterMs = 2 * 60 * 1000; ///< Zeit, in der die Einrichtungsseite die neue Adresse zeigt

    static constexpr int      kWeakSignal  = -75; ///< dBm. Ab hier zählt der Empfang als schwach ...
    static constexpr int      kFairSignal  = -70; ///< ... und erst ab hier nicht mehr
    static constexpr int      kRoamGain    = 10;  ///< dB, um die ein anderer Sender stärker sein muss
    static constexpr uint32_t kWeakMs      = 3 * 60 * 1000;
    static constexpr uint32_t kRoamPauseMs = 15 * 60 * 1000; ///< zwischen zwei Suchen nach einem stärkeren Sender
    static constexpr uint32_t kSwitchMs    = 10 * 1000; ///< dauert ein Wechsel länger, gilt die Verbindung als getrennt

    explicit WifiFlow(WifiRadio & radio)
        : radio_(radio) {
    }

    /// Neue Zugangsdaten. Beide Texte müssen gültig bleiben, bis andere gesetzt werden. "known" = schon beim
    /// Einschalten gespeichert, der Zugangspunkt öffnet dann erst nach kOpenAfterMs statt sofort.
    void configure(const char * ssid, const char * password, bool known, uint32_t now);

    void requestScan() {
        scanWanted_ = true;
    }
    bool scanPending() const {
        return scanWanted_;
    }

    /// mayRoam: Gerade darf die Verbindung kurz weg sein, es läuft weder ein Schreibauftrag noch ein Update.
    void tick(uint32_t now, bool mayRoam = false);

    WifiPhase phase() const {
        return phase_;
    }
    /// Der Wechsel zu einem stärkeren Sender läuft. phase() bleibt so lange Connected, Anfragen müssen warten.
    bool switching() const {
        return switching_;
    }
    bool accessPoint() const {
        return accessPoint_;
    }

  private:
    void attempt(uint32_t now);
    void setAccessPoint(bool open);
    void roam(uint32_t now, bool mayRoam);

    WifiRadio &  radio_;
    const char * ssid_        = "";
    const char * password_    = "";
    WifiPhase    phase_       = WifiPhase::NotConfigured;
    bool         accessPoint_ = false;
    bool         attempting_  = false;
    bool         scanWanted_  = false;
    bool         switching_   = false;
    bool         weak_        = false;
    bool         roamScan_    = false; ///< die laufende Suche gilt einem stärkeren Sender
    uint32_t     weakSince_   = 0;
    uint32_t     roamPause_   = 0; ///< ab roamedAt_
    uint32_t     roamedAt_    = 0;
    uint32_t     since_       = 0; ///< Beginn des laufenden Versuchs oder der Pause
    uint32_t     pause_       = kFirstPauseMs;
    uint32_t     changedAt_   = 0; ///< seit wann verbunden oder getrennt
};

} // namespace app
