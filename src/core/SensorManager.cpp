#include "SensorManager.h"

namespace core {
namespace {

float limit(float value, float max) {
    return std::isnan(value) ? 0.0f : std::fmin(max, std::fmax(-max, value));
}

} // namespace

void SensorManager::setOffsets(float temperature, float humidity) {
    const std::lock_guard<std::mutex> lock(mutex_);
    temperature = limit(temperature, kMaxTemperatureOffset);
    humidity    = limit(humidity, kMaxHumidityOffset);
    // Gespeicherte Werte mitziehen, sonst sähe ein neuer Abgleich wie ein Sprung aus.
    temperature_ += temperature - temperatureOffset_;
    humidity_           = std::isnan(humidity_) ? NAN : std::fmin(100.0f, std::fmax(0.0f, humidity_ + humidity - humidityOffset_));
    jump_               = NAN;
    temperatureOffset_  = temperature;
    humidityOffset_     = humidity;
}

void SensorManager::reset() {
    const std::lock_guard<std::mutex> lock(mutex_);
    temperature_ = humidity_ = jump_ = NAN;
}

SensorManager::Update SensorManager::update(uint32_t now) {
    SensorReading reading;
    const bool    answered = sensor_.read(reading); // kann dauern, deshalb außerhalb der Sperre

    const std::lock_guard<std::mutex> lock(mutex_);

    // Abgelaufene Werte verwerfen, sonst gälten sie nach einem Überlauf des Zählers wieder als frisch.
    if (age(now, temperatureAt_) >= kMaxAgeMs) {
        temperature_ = NAN;
    }
    if (age(now, humidityAt_) >= kMaxAgeMs) {
        humidity_ = NAN;
    }
    if (!answered) {
        return Update::ReadFailed;
    }

    // Der Bereich für Innenräume sortiert auch die Fehlerwerte des DS18B20 aus (-127 und 85 °C).
    // Werte unter 0 dürfen nie ans Gateway: remotetemp < 0 schaltet dort das Fernthermostat ab.
    // Vergleiche mit NAN sind immer falsch, NAN fällt also ebenfalls heraus.
    const float temperature = reading.temperature + temperatureOffset_;
    if (!(temperature >= 0 && temperature <= 50)) {
        return Update::Implausible;
    }
    // Die Prüfsumme des DHT übersieht manche Störung. Ist die Temperatur verdächtig, zählt auch die Feuchte nicht.
    if (std::fabs(temperature - temperature_) > kMaxJump && !(std::fabs(temperature - jump_) <= kMaxJump)) {
        jump_ = temperature;
        return Update::Implausible;
    }
    jump_          = NAN;
    temperature_   = temperature;
    temperatureAt_ = now;

    if (reading.humidity > 0 && reading.humidity <= 100) {
        humidity_   = std::fmin(100.0f, std::fmax(0.0f, reading.humidity + humidityOffset_));
        humidityAt_ = now;
    }
    return Update::Ok;
}

SensorReading SensorManager::current(uint32_t now) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    SensorReading                     out;
    if (age(now, temperatureAt_) < kMaxAgeMs) {
        out.temperature = temperature_;
    }
    if (age(now, humidityAt_) < kMaxAgeMs) {
        out.humidity = humidity_;
    }
    return out;
}

uint32_t SensorManager::temperatureAge(uint32_t now) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return age(now, temperatureAt_);
}

float SensorManager::temperature() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return temperature_;
}

float SensorManager::humidity() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return humidity_;
}

} // namespace core
