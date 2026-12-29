/**
 * @file curve_store.h
 * Lernstand der Heizkurve im NVS.
 */
#pragma once

#include "app/heat_curve_job.h"

namespace hal {

class NvsCurveStore : public app::CurveStore {
  public:
    bool load(uint8_t hc, core::HeatCurveLearner::State & out) override;
    void save(uint8_t hc, const core::HeatCurveLearner::State & state) override;
};

} // namespace hal
