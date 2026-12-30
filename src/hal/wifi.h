/**
 * @file wifi.h
 * WLAN, eigener Zugangspunkt für die Einrichtung, Netzwerksuche und Uhrzeit.
 * tick() läuft im Netzwerk-Task, alles aus app::NetworkService ist aus jedem Task erlaubt.
 */
#pragma once

#include <atomic>
#include <mutex>

#include "app/network.h"
#include "app/settings.h"
#include "app/time_server.h"
#include "app/wifi_flow.h"

namespace hal {

class Wifi final : public app::NetworkService, private app::WifiRadio {
  public:
    explicit Wifi(app::SettingsStore & store)
        : store_(store)
        , flow_(*this) {
    }

    void           begin();
    /// idle: Es wartet kein Schreibauftrag, die Verbindung darf für einen Senderwechsel kurz weg sein.
    app::WifiPhase tick(uint32_t now, bool idle = false);

    /// Der Wechsel zu einem stärkeren Sender läuft, Anfragen müssen warten. Nur im Netzwerk-Task.
    bool switching() const {
        return flow_.switching();
    }
    /// Erlaubt oder sperrt den Senderwechsel, etwa während eines Updates. Aus jedem Task, am Anfang gesperrt.
    void allowRoaming(bool allowed) {
        roaming_ = allowed;
    }

    /// Zeitserver, den das Gateway benutzt, leer = unbekannt. Nur im Netzwerk-Task.
    void useGatewayTimeServer(const char * name);

    app::NetworkState state() override;
    bool              startScan() override;
    bool              scanning() override;
    size_t            networks(app::FoundNetwork * out, size_t max) override;

  private:
    static constexpr uint32_t kCheckMs    = 1000;
    static constexpr size_t   kMaxFound   = 16;

    // app::WifiRadio
    bool connected() override;
    void connect(const char * ssid, const char * password) override;
    void disconnect() override;
    void openAccessPoint() override;
    void closeAccessPoint() override;
    bool accessPointInUse() override;
    bool scan() override;
    bool radioScanning() override;
    int  signal() override;
    int  strongest() override;

    void readSettings(uint32_t now);
    void collectScan();
    void startClock();
    void publish();

    app::SettingsStore & store_;
    app::WifiFlow        flow_;
    app::Settings        settings_;
    char                 apSsid_[33] = {};
    bool                 started_    = false;
    bool                 clockSet_   = false;
    char                 gatewayTimeServer_[64] = {};
    app::TimeServers     timeServers_; ///< SNTP merkt sich nur die Adressen dieser Texte
    const char *         timeServer_   = timeServers_.first; ///< der zuletzt geantwortet hat
    bool                 timeAnswered_ = false;
    bool                 scanning_   = false; ///< Suche läuft im Funkmodul
    int                  strongest_  = kNoSignal;
    uint32_t             checkAt_    = 0;

    std::atomic<bool> roaming_{false};
    std::atomic<bool> scanRequested_{false}; ///< von startScan() bis zum Ergebnis

    std::mutex        mutex_;
    app::NetworkState state_;
    app::FoundNetwork found_[kMaxFound];
    size_t            foundCount_ = 0;
};

} // namespace hal
