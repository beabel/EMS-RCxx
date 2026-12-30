#include "app/history.h"

#include <cmath>

namespace app {

void History::tick(uint32_t now, HeatingService & heating) {
    if (!started_) {
        started_  = true;
        stepAt_   = now;
        sampleAt_ = now;
    }
    while (now - stepAt_ >= kStepMs) {
        closeStep();
        stepAt_ += kStepMs;
    }
    if (static_cast<int32_t>(now - sampleAt_) >= 0) {
        sampleAt_ = now + kSampleMs;
        sample(heating);
    }
}

void History::sample(HeatingService & heating) {
    core::SystemInfo system;
    if (heating.link() != Link::Online || !heating.system(system)) {
        return;
    }
    const auto add = [this](uint8_t series, float value) {
        if (!std::isnan(value)) {
            sums_[series] += value;
            samples_[series]++;
        }
    };
    const HomeValues  common = heating.home();
    const PlantValues plant  = heating.plant();
    add(Outdoor, common.outdoor);
    add(HotWater, common.hotWater);
    add(Flow, plant.flow);
    add(Collector, plant.collector);
    for (uint8_t i = 0; i < core::kMaxHeatingCircuits; i++) {
        if (system.heatingCircuits >> i & 1) {
            const HomeValues values = heating.circuit(static_cast<uint8_t>(i + 1));
            add(static_cast<uint8_t>(Room + i), values.room);
            add(static_cast<uint8_t>(Target + i), values.roomTarget);
        }
    }
}

void History::closeStep() {
    float values[kSeries];
    for (uint8_t i = 0; i < kSeries; i++) {
        values[i]   = samples_[i] ? sums_[i] / samples_[i] : NAN;
        sums_[i]    = 0;
        samples_[i] = 0;
    }
    push(values);
}

void History::push(const float (&values)[kSeries]) {
    for (uint8_t i = 0; i < kSeries; i++) {
        const bool valid  = std::isfinite(values[i]) && fabsf(values[i]) < 3000;
        values_[next_][i] = valid ? static_cast<int16_t>(lroundf(values[i] * 10)) : kGap;
    }
    next_  = (next_ + 1) % kPoints;
    count_ = count_ < kPoints ? count_ + 1 : kPoints;
    revision_++;
}

float History::at(uint8_t series, size_t age) const {
    if (series >= kSeries || age >= count_) {
        return NAN;
    }
    const int16_t value = values_[(next_ + kPoints - 1 - age) % kPoints][series];
    return value == kGap ? NAN : value / 10.0f;
}

} // namespace app
