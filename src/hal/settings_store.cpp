#include "hal/settings_store.h"

#include <cmath>
#include <cstdio>

#include <bootloader_random.h>
#include <esp_random.h>

#include "hal/board.h"

namespace hal {
namespace {

using app::Settings;
using Lock = std::lock_guard<std::mutex>;

// NVS-Schlüssel dürfen höchstens 15 Zeichen haben.
constexpr struct {
    const char * key;
    size_t       size;
    char * (*field)(Settings &);
} kTexts[] = {
    {"wifiSsid", sizeof(Settings::wifiSsid), [](Settings & s) -> char * { return s.wifiSsid; }},
    {"wifiPassword", sizeof(Settings::wifiPassword), [](Settings & s) -> char * { return s.wifiPassword; }},
    {"gatewayHost", sizeof(Settings::gatewayHost), [](Settings & s) -> char * { return s.gatewayHost; }},
    {"gatewayKey", sizeof(Settings::gatewayKey), [](Settings & s) -> char * { return s.gatewayKey; }},
    {"setupCode", sizeof(Settings::setupCode), [](Settings & s) -> char * { return s.setupCode; }},
    {"webPassword", sizeof(Settings::webPassword), [](Settings & s) -> char * { return s.webPassword; }},
    {"webLogins", sizeof(Settings::webLogins), [](Settings & s) -> char * { return s.webLogins; }},
    {"timezone", sizeof(Settings::timezone), [](Settings & s) -> char * { return s.timezone; }},
    {"timeServer", sizeof(Settings::timeServer), [](Settings & s) -> char * { return s.timeServer; }},
    {"language", sizeof(Settings::language), [](Settings & s) -> char * { return s.language; }},
    {"pin", sizeof(Settings::pin), [](Settings & s) -> char * { return s.pin; }},
};

constexpr struct {
    const char * key;
    uint8_t Settings::*field;
} kNumbers[] = {
    {"circuit", &Settings::circuit},
    {"menuLevel", &Settings::menuLevel},
    {"brightness", &Settings::brightness},
    {"screenOff", &Settings::screenOffMinutes},
    {"standby", &Settings::standbyBrightness},
    {"flipped", &Settings::flipped},
    {"demo", &Settings::demo},
    {"hideCircuits", &Settings::hiddenCircuits},
    {"hideParts", &Settings::hiddenParts},
    {"viewChosen", &Settings::viewChosen},
};

constexpr struct {
    const char * key;
    float Settings::*field;
} kOffsets[] = {
    {"tempOffset", &Settings::temperatureOffset},
    {"humOffset", &Settings::humidityOffset},
};

/// Namen gibt es nur, wo mehrere Heizkreise zu sehen sind.
constexpr uint8_t kNames = BOARD.role == DeviceRole::System ? Settings::kNamedCircuits : 0;

void nameKey(uint8_t index, char (&out)[8]) {
    snprintf(out, sizeof(out), "name%u", index + 1u);
}

/// 8 Zeichen ohne die leicht verwechselbaren 0/O und 1/I/l, zugleich die Mindestlänge für WPA2
void makeSetupCode(char (&out)[sizeof(Settings::setupCode)]) {
    constexpr char alphabet[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
    constexpr int  letters    = sizeof(alphabet) - 1;
    for (size_t i = 0; i + 1 < sizeof(out); i++) {
        uint32_t value;
        do { // gleichmäßig verteilt
            value = esp_random() & 31;
        } while (value >= letters);
        out[i] = alphabet[value];
    }
    out[sizeof(out) - 1] = '\0';
}

} // namespace

bool NvsSettingsStore::begin() {
    Lock lock(mutex_);
    if (nvs_open("settings", NVS_READWRITE, &nvs_) != ESP_OK) {
        nvs_ = 0;
    }
    if (nvs_) {
        for (const auto & text : kTexts) { // fehlt ein Eintrag, bleibt die Vorgabe
            size_t size = text.size;
            nvs_get_str(nvs_, text.key, text.field(current_), &size);
        }
        for (uint8_t i = 0; i < kNames; i++) {
            char   key[8];
            size_t size = sizeof(current_.circuitNames[i]);
            nameKey(i, key);
            nvs_get_str(nvs_, key, current_.circuitNames[i], &size);
        }
        for (const auto & number : kNumbers) {
            nvs_get_u8(nvs_, number.key, &(current_.*number.field));
        }
        current_.hiddenParts &= static_cast<uint8_t>(~4); // früher Urlaub, sonst stünde dort noch "Auswahl"
        for (const auto & offset : kOffsets) {
            int32_t thousandths;
            if (nvs_get_i32(nvs_, offset.key, &thousandths) == ESP_OK) {
                current_.*offset.field = static_cast<float>(thousandths) / 1000.0f;
            }
        }
        uint8_t sensor;
        if (nvs_get_u8(nvs_, "sensor", &sensor) == ESP_OK && sensor <= static_cast<uint8_t>(app::SensorType::Auto)) {
            current_.sensor = static_cast<app::SensorType>(sensor);
        }
        nvs_get_i8(nvs_, "sensorPin", &current_.sensorDataPin);
    }
    if (current_.setupCode[0] == '\0') {
        // Ohne laufendes Funkmodul liefert esp_random() sonst vorhersagbare Zahlen.
        bootloader_random_enable();
        makeSetupCode(current_.setupCode);
        bootloader_random_disable();
        return write(current_);
    }
    return nvs_ != 0;
}

app::Settings NvsSettingsStore::load() {
    Lock lock(mutex_);
    return current_;
}

bool NvsSettingsStore::save(const app::Settings & value) {
    Lock lock(mutex_);
    auto next = value;
    for (const auto & text : kTexts) {
        text.field(next)[text.size - 1] = '\0';
    }
    for (auto & name : next.circuitNames) {
        name[sizeof(name) - 1] = '\0';
    }
    if (next.setupCode[0] == '\0') {
        makeSetupCode(next.setupCode); // hier läuft das WLAN schon
    }
    if (!write(next)) {
        return false;
    }
    current_ = next;
    return true;
}

/// Das NVS schreibt nur, was sich geändert hat.
bool NvsSettingsStore::write(app::Settings & value) {
    if (nvs_ == 0) {
        return false;
    }
    bool ok = true;
    for (const auto & text : kTexts) {
        ok = nvs_set_str(nvs_, text.key, text.field(value)) == ESP_OK && ok;
    }
    for (uint8_t i = 0; i < kNames; i++) {
        char key[8];
        nameKey(i, key);
        ok = nvs_set_str(nvs_, key, value.circuitNames[i]) == ESP_OK && ok;
    }
    for (const auto & number : kNumbers) {
        ok = nvs_set_u8(nvs_, number.key, value.*number.field) == ESP_OK && ok;
    }
    for (const auto & offset : kOffsets) {
        const float number = value.*offset.field;
        ok = std::isfinite(number) && nvs_set_i32(nvs_, offset.key, static_cast<int32_t>(lroundf(number * 1000.0f))) == ESP_OK && ok;
    }
    ok = nvs_set_u8(nvs_, "sensor", static_cast<uint8_t>(value.sensor)) == ESP_OK && ok;
    ok = nvs_set_i8(nvs_, "sensorPin", value.sensorDataPin) == ESP_OK && ok;
    return nvs_commit(nvs_) == ESP_OK && ok;
}

} // namespace hal
