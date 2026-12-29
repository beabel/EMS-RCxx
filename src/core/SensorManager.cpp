#include "SensorManager.h"

namespace core {

void SensorManager::update(uint32_t now) {
    // Abgelaufene Werte verwerfen, sonst gälten sie nach einem Überlauf des Zählers wieder als frisch.
    if (!hasTemperature(now)) {
        temperature_ = NAN;
    }
    if (!hasHumidity(now)) {
        humidity_ = NAN;
    }

    SensorReading reading;
    if (!sensor_.read(reading)) {
        return;
    }

    // Der Bereich für Innenräume sortiert auch die Fehlerwerte des DS18B20 aus (-127 und 85 °C).
    // Werte unter 0 dürfen nie ans Gateway: remotetemp < 0 schaltet dort das Fernthermostat ab.
    // Vergleiche mit NAN sind immer falsch, NAN fällt also ebenfalls heraus.
    const float temperature = reading.temperature + temperatureOffset_;
    if (temperature >= 0 && temperature <= 50) {
        temperature_   = temperature;
        temperatureAt_ = now;
    }
    if (reading.humidity > 0 && reading.humidity <= 100) {
        humidity_   = std::fmin(100.0f, std::fmax(0.0f, reading.humidity + humidityOffset_));
        humidityAt_ = now;
    }
}

} // namespace core
