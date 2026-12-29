#include "hal/curve_store.h"

#include <Preferences.h>

namespace hal {

namespace {
constexpr char kNamespace[] = "curve";

struct Key {
    char text[4];
    explicit Key(uint8_t hc) {
        snprintf(text, sizeof(text), "hc%u", hc % 10U);
    }
};
} // namespace

bool NvsCurveStore::load(uint8_t hc, core::HeatCurveLearner::State & out) {
    Preferences nvs;
    // Die Länge prüft einen Stand aus einer Firmware mit anderem Aufbau, den Rest prüft restore().
    return nvs.begin(kNamespace, true) && nvs.getBytesLength(Key(hc).text) == sizeof(out) && nvs.getBytes(Key(hc).text, &out, sizeof(out)) == sizeof(out);
}

void NvsCurveStore::save(uint8_t hc, const core::HeatCurveLearner::State & state) {
    Preferences nvs;
    if (nvs.begin(kNamespace, false)) {
        nvs.putBytes(Key(hc).text, &state, sizeof(state));
    }
}

} // namespace hal
