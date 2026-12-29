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
};

enum class WifiPhase : uint8_t { NotConfigured, Connecting, Failed, Connected };

/// Verbindet immer wieder neu. Der Zugangspunkt ist offen, bis eine Verbindung mit neuen Zugangsdaten gelingt,
/// und wenn das WLAN länger fehlt. So sperrt weder ein Tippfehler noch ein neuer Router aus.
class WifiFlow {
  public:
    static constexpr uint32_t kAttemptMs    = 20 * 1000;
    static constexpr uint32_t kFirstPauseMs = 5 * 1000; ///< verdoppelt sich bis kMaxPauseMs
    static constexpr uint32_t kMaxPauseMs   = 60 * 1000;
    static constexpr uint32_t kOpenAfterMs  = 3 * 60 * 1000;
    static constexpr uint32_t kCloseAfterMs = 2 * 60 * 1000; ///< Zeit, in der die Einrichtungsseite die neue Adresse zeigt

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

    void tick(uint32_t now);

    WifiPhase phase() const {
        return phase_;
    }
    bool accessPoint() const {
        return accessPoint_;
    }

  private:
    void attempt(uint32_t now);
    void setAccessPoint(bool open);

    WifiRadio &  radio_;
    const char * ssid_        = "";
    const char * password_    = "";
    WifiPhase    phase_       = WifiPhase::NotConfigured;
    bool         accessPoint_ = false;
    bool         attempting_  = false;
    bool         scanWanted_  = false;
    uint32_t     since_       = 0; ///< Beginn des laufenden Versuchs oder der Pause
    uint32_t     pause_       = kFirstPauseMs;
    uint32_t     changedAt_   = 0; ///< seit wann verbunden oder getrennt
};

} // namespace app
