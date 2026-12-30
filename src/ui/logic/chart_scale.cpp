#include "ui/logic/chart_scale.h"

#include <cmath>
#include <initializer_list>

namespace ui {

Scale scaleFor(float low, float high) {
    for (const float step : {0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f, 50.0f}) {
        const Scale scale{floorf(low / step) * step, step};
        if (scale.high() >= high) {
            return scale;
        }
    }
    return {floorf(low / 100) * 100, 100};
}

} // namespace ui
