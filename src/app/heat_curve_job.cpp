#include "app/heat_curve_job.h"

namespace app {

namespace {

// Eigene Funktionen, damit die großen Kopien nicht auf dem Stapel liegen, während der Client liest.
__attribute__((noinline)) uint8_t selectedCircuit(SettingsStore & settings) {
    return settings.load().circuit;
}

/// @return false, solange die Anlage nicht ausgelesen ist
__attribute__((noinline)) bool readUnit(HeatingService & heating, bool & fahrenheit) {
    core::SystemInfo system;
    const bool       known = heating.system(system);
    fahrenheit             = known && system.fahrenheit;
    return known;
}

} // namespace

void HeatCurveJob::run(core::EmsEspRestClient & client, uint32_t now) {
    const uint8_t hc = selectedCircuit(settings_);
    if (hc == hc_ && now - lastRun_ < core::HeatCurveLearner::kIntervalSec * 1000) {
        return;
    }
    bool fahrenheit = false;
    if (hc == 0 || !readUnit(heating_, fahrenheit)) {
        return; // noch nicht eingerichtet, beim nächsten Aufruf erneut prüfen
    }
    lastRun_ = now;

    if (hc != hc_) {
        learner_ = core::HeatCurveLearner();
        core::HeatCurveLearner::State state;
        if (store_.load(hc, state)) {
            learner_.restore(state);
        }
        hc_ = hc;
    }

    core::HeatCurveReading reading;
    if (core::readHeatCurve(client, hc, fahrenheit, reading) == core::ApiStatus::Ok) {
        const float own = room_();
        learner_.update(heating_.localTime(), std::isnan(own) ? reading.room : own, reading);
        if (learner_.takeChanged()) {
            store_.save(hc, learner_.state());
        }
    }
    const core::CurveAdvice           advice = learner_.advice();
    const std::lock_guard<std::mutex> lock(mutex_);
    advice_ = advice;
}

core::CurveAdvice HeatCurveJob::advice() {
    const std::lock_guard<std::mutex> lock(mutex_);
    return advice_;
}

} // namespace app
