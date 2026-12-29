#pragma once

#include <cmath>
#include <cstdint>

namespace core {

struct SensorReading {
    float temperature = NAN; ///< °C
    float humidity    = NAN; ///< %, bleibt NAN bei reinen Temperatursensoren wie DS18B20
};

/// Raumklimasensor. Jede Bauart (DHT, DS18B20, SHT3x, BME280) setzt nur diese Methode um.
class RoomSensor {
  public:
    virtual ~RoomSensor()                    = default;
    virtual bool read(SensorReading & reading) = 0; ///< false bei Lese- oder Prüfsummenfehler
};

/// Filtert unplausible Messwerte, rechnet den Abgleich ein und merkt sich den letzten gültigen Stand.
/// Zeiten in Millisekunden, ein Überlauf des Zählers nach 49 Tagen stört nicht.
class SensorManager {
  public:
    /// So lange gilt ein Messwert bei Ausfällen weiter. Danach gibt es keinen Wert mehr statt eines veralteten.
    static constexpr uint32_t kMaxAgeMs = 4 * 60 * 1000;

    explicit SensorManager(RoomSensor & sensor)
        : sensor_(sensor) {
    }

    void setOffsets(float temperature, float humidity) {
        temperatureOffset_ = temperature;
        humidityOffset_    = humidity;
    }

    void update(uint32_t now);

    bool hasTemperature(uint32_t now) const {
        return !std::isnan(temperature_) && now - temperatureAt_ < kMaxAgeMs;
    }
    bool hasHumidity(uint32_t now) const {
        return !std::isnan(humidity_) && now - humidityAt_ < kMaxAgeMs;
    }
    float temperature() const {
        return temperature_;
    }
    float humidity() const {
        return humidity_;
    }

  private:
    RoomSensor & sensor_;
    float        temperatureOffset_ = 0;
    float        humidityOffset_    = 0;
    float        temperature_       = NAN;
    float        humidity_          = NAN;
    uint32_t     temperatureAt_     = 0;
    uint32_t     humidityAt_        = 0;
};

} // namespace core
