/**
 * @file remote_job.h
 * Fernthermostat im Netzwerk-Task. Oberfläche und Weboberfläche geben Aufträge und holen das Ergebnis ab.
 *
 * Von selbst startet hier nichts. Nach einem Neustart wird nur fortgesetzt, was die Person gestartet hatte.
 * Ohne Arduino-Header, damit die Tests am PC bauen.
 */
#pragma once

#include <cstdio>
#include <mutex>
#include <optional>

#include "RemoteThermostatController.h"
#include "app/heating_service.h"
#include "app/remote_service.h"
#include "app/settings.h"

namespace app {

/// Dauerhafter Speicher, der die Sitzung nach einem Neustart auch wieder hergibt
class RemoteSessionStorage : public core::RemoteSessionStore {
  public:
    virtual core::RemoteSession load() = 0; ///< hc = 0, wenn nichts gespeichert ist

    /// Merkt sich, warum eine Sitzung von selbst endete, siehe RemoteService::lost()
    virtual void               saveLost(core::RemoteResult reason) = 0;
    virtual core::RemoteResult loadLost()                          = 0;
};

/// Sitzung ohne dauerhaften Speicher, für simulierte Anlagen
class RemoteSessionMemory final : public RemoteSessionStorage {
  public:
    bool save(const core::RemoteSession & session) override {
        value_ = session;
        return true;
    }
    void clear() override {
        value_ = {};
    }
    core::RemoteSession load() override {
        return value_;
    }
    void saveLost(core::RemoteResult reason) override {
        lost_ = reason;
    }
    core::RemoteResult loadLost() override {
        return lost_;
    }

  private:
    core::RemoteSession value_;
    core::RemoteResult  lost_ = core::RemoteResult::Ok;
};

class RemoteJob : public GatewayJob, public RemoteService {
  public:
    using State = core::RemoteThermostatController::State;

    /// Der Heizkreis kommt aus Settings::circuit.
    RemoteJob(core::SensorManager & sensors, SettingsStore & settings, RemoteSessionStorage & store)
        : sensors_(sensors)
        , settings_(settings)
        , store_(store) {
        lost_ = savedLost_              = store_.loadLost();
        const core::RemoteSession saved = store_.load();
        if (saved.hc != 0) { // gilt schon, bevor das Gateway erreichbar ist
            state_ = State::Active;
            snprintf(activeProfile_, sizeof(activeProfile_), "%s", saved.profile);
        }
    }

    // RemoteService: aus jedem Task, nichts davon wartet auf das Netz

    void requestOptions() override;
    bool options(core::RemoteOptions & out) override;

    /// Nur auf ausdrückliche Wahl der Person aufrufen. Bei ConfirmationRequired und bei
    /// RemoteOptions::otherSourceUnknown vorher nachfragen.
    bool               start(const char * profile, bool confirmed) override;
    void               stop() override; ///< geht vor und verwirft einen wartenden Start
    State              state() override;
    SensorUse          use() override;
    core::RemoteResult lost() override;
    void               acknowledge() override;
    void               profile(char * out, size_t size) override;
    core::RemoteResult result() override;

    bool busy() override; ///< true, solange ein Start oder Stopp aussteht. Danach gelten state() und result().

    // GatewayJob: nur aus dem Netzwerk-Task

    void run(core::EmsEspRestClient & client, uint32_t now) override;
    bool release(core::EmsEspRestClient & client, uint32_t now) override;

  private:
    void publish(); ///< nur mit gehaltener Sperre
    void attach(core::EmsEspRestClient & client, uint32_t now);

    core::SensorManager &  sensors_;
    SettingsStore &        settings_;
    RemoteSessionStorage & store_;

    // nur im Netzwerk-Task benutzt
    core::EmsEspRestClient *                         client_ = nullptr;
    std::optional<core::RemoteThermostatController> controller_;

    core::RemoteResult savedLost_ = core::RemoteResult::Ok; ///< steht so im Speicher

    std::mutex          mutex_; ///< schützt alles Folgende
    bool                wantOptions_ = false;
    bool                wantStart_   = false;
    bool                wantStop_    = false;
    char                profile_[16] = {};
    bool                confirmed_   = false;
    bool                hasOptions_  = false;
    core::RemoteOptions options_;
    core::RemoteResult  result_ = core::RemoteResult::Ok;
    core::RemoteResult  lost_   = core::RemoteResult::Ok;
    State               state_  = State::Off;
    bool                accepted_ = true;
    char                activeProfile_[sizeof(core::RemoteSession::profile)] = {};
};

} // namespace app
