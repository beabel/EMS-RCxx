#include "ui/logic/view_rules.h"

#include <cstring>

namespace ui {

Part partOf(const char * device) {
    if (!strcmp(device, "boiler") || !strcmp(device, "heatpump") || !strcmp(device, "heatsource")) {
        return PartGenerator;
    }
    return !strcmp(device, "solar") ? PartSolar : PartSystem;
}

uint8_t availableParts(const core::SystemInfo & info, bool hotWater) {
    uint8_t parts = hotWater ? PartHotWater | PartCirculation : 0;
    if (info.hasDevice("thermostat")) {
        parts |= PartHoliday;
    }
    for (const char * device : {"boiler", "heatpump", "heatsource", "solar", "thermostat", "mixer", "water", "ventilation", "pool"}) {
        if (info.hasDevice(device)) {
            parts |= partOf(device);
        }
    }
    return parts;
}

uint8_t visibleParts(const core::SystemInfo & info, bool hotWater, const app::Settings & settings) {
    return static_cast<uint8_t>(availableParts(info, hotWater) & ~settings.hiddenParts);
}

uint8_t visibleCircuits(const core::SystemInfo & info, const app::Settings & settings) {
    return static_cast<uint8_t>(info.heatingCircuits & ~settings.hiddenCircuits);
}

uint8_t countBits(uint8_t bits) {
    uint8_t count = 0;
    for (; bits; bits = static_cast<uint8_t>(bits & (bits - 1))) {
        count++;
    }
    return count;
}

uint8_t circuitAt(uint8_t bits, size_t index) {
    for (uint8_t hc = 1; hc <= core::kMaxHeatingCircuits; hc++) {
        if ((bits >> (hc - 1) & 1) && index-- == 0) {
            return hc;
        }
    }
    return 0;
}

uint8_t circuitOf(const char * name) {
    return name[0] == 'h' && name[1] == 'c' && name[2] >= '1' && name[2] <= '8' && name[3] == '.' ? static_cast<uint8_t>(name[2] - '0') : 0;
}

const char * ownCircuitName(const app::Settings & settings, uint8_t hc) {
    return hc >= 1 && hc <= app::Settings::kNamedCircuits ? settings.circuitNames[hc - 1] : "";
}

} // namespace ui
