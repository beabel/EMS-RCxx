/**
 * @file heat_curve_job.h
 * Füttert die lernende Heizkurve mit Werten des gewählten Heizkreises. Sendet nur GET.
 */
#pragma once

#include <mutex>

#include "app/curve_service.h"
#include "app/heating_service.h"
#include "app/settings.h"

namespace app {

/// Dauerhafter Speicher für den Lernstand, auf dem ESP32 im NVS. Je Heizkreis ein Stand.
class CurveStore {
  public:
    virtual ~CurveStore()                                                       = default;
    virtual bool load(uint8_t hc, core::HeatCurveLearner::State & out)          = 0; ///< false = noch keiner
    virtual void save(uint8_t hc, const core::HeatCurveLearner::State & state) = 0;
};

class HeatCurveJob : public GatewayJob, public CurveService {
  public:
    /// Raumtemperatur des eigenen Sensors in °C, NAN = keiner. Dann zählt der Messwert des Reglers.
    using RoomSource = float (*)();

    HeatCurveJob(HeatingService & heating, SettingsStore & settings, CurveStore & store, RoomSource room)
        : heating_(heating)
        , settings_(settings)
        , store_(store)
        , room_(room) {
    }

    void run(core::EmsEspRestClient & client, uint32_t now) override;

    core::CurveAdvice advice() override;

  private:
    HeatingService & heating_;
    SettingsStore &  settings_;
    CurveStore &     store_;
    const RoomSource room_;

    // Nur im Netzwerk-Task
    core::HeatCurveLearner learner_;
    uint8_t                hc_      = 0; ///< Heizkreis, zu dem learner_ gehört
    uint32_t               lastRun_ = 0;

    std::mutex        mutex_; ///< schützt advice_
    core::CurveAdvice advice_;
};

} // namespace app
