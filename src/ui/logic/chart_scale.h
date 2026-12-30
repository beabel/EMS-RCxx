/**
 * @file chart_scale.h
 * Achsen der Verlaufskurven: runde Zahlen, die alle Werte einschließen. Ohne LVGL.
 */
#pragma once

#include <cstdint>

namespace ui {

struct Scale {
    static constexpr uint8_t kSteps = 4; ///< Abstände zwischen den Linien
    float low;
    float step;

    float high() const {
        return low + kSteps * step;
    }
};

Scale scaleFor(float low, float high);

} // namespace ui
