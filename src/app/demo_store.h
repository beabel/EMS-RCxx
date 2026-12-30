/**
 * @file demo_store.h
 * Trennt die Einstellungen der simulierten Anlage von den echten. Heizkreis, Ansicht und Namen aus der Simulation
 * gelten nur bis zum Neustart, sonst wäre danach an der echten Anlage womöglich der falsche Raum gewählt.
 */
#pragma once

#include <mutex>

#include "app/settings.h"

namespace app {

class DemoStore final : public SettingsStore {
  public:
    /// Steht statt einer Adresse in den Einstellungen, solange die Simulation läuft. Wer sie ändert, beendet sie.
    static constexpr const char * kHost = "simulation";

    explicit DemoStore(SettingsStore & real)
        : real_(real) {
    }

    /// Einmal nach dem Laden der echten Einstellungen aufrufen.
    /// circuit: Heizkreis, mit dem die Simulation beginnt, 0 = keiner gewählt
    void begin(uint8_t circuit = 0) {
        active_       = real_.load().demo != 0;
        view_.circuit = circuit;
    }
    /// Läuft seit dem Start die Simulation?
    bool active() const {
        return active_;
    }
    /// Die Simulation wurde ein- oder ausgeschaltet. Das wirkt erst nach einem Neustart.
    bool restartNeeded() {
        return (real_.load().demo != 0) != active_;
    }

    Settings load() override;
    bool     save(const Settings & value) override;

  private:
    static void copyView(const Settings & from, Settings & to);

    SettingsStore & real_;
    bool            active_ = false;
    std::mutex      mutex_;
    Settings        view_; ///< nur die Felder aus copyView()
};

} // namespace app
