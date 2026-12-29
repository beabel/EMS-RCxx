#pragma once

#include <cmath>
#include <cstdint>
#include <mutex>

namespace core {

struct SensorReading {
    float temperature = NAN; ///< °C
    float humidity    = NAN; ///< %, bleibt NAN bei reinen Temperatursensoren wie DS18B20
};

/// Raumklimasensor. RoomSensorDriver setzt das für alle unterstützten Bauarten um.
class RoomSensor {
  public:
    virtual ~RoomSensor()                    = default;
    virtual bool read(SensorReading & reading) = 0; ///< false bei Lese- oder Prüfsummenfehler
};

/// Filtert unplausible Messwerte, rechnet den Abgleich ein und merkt sich den letzten gültigen Stand.
/// Zeiten in Millisekunden, ein Überlauf des Zählers nach 49 Tagen stört nicht.
///
/// update() gehört in eine einzige Task. Alles andere ist aus jeder Task erlaubt und wartet nie auf eine Messung.
class SensorManager {
  public:
    /// So lange gilt ein Messwert bei Ausfällen weiter. Danach gibt es keinen Wert mehr statt eines veralteten.
    static constexpr uint32_t kMaxAgeMs = 4 * 60 * 1000;

    /// Ein größerer Sprung zwischen zwei Messungen gilt erst, wenn die nächste ihn bestätigt.
    static constexpr float kMaxJump = 3.0f;

    static constexpr float kMaxTemperatureOffset = 5.0f;
    static constexpr float kMaxHumidityOffset    = 20.0f;

    enum class Update : uint8_t { Ok, ReadFailed, Implausible };

    explicit SensorManager(RoomSensor & sensor)
        : sensor_(sensor) {
    }

    /// Größere Werte werden auf die Grenzen gekürzt, NAN zählt als 0.
    void setOffsets(float temperature, float humidity);

    /// Verwirft alle Messwerte, etwa nach einem Wechsel des Sensors.
    void reset();

    Update update(uint32_t now);

    /// Gültige Werte in einem Zug. NAN = kein oder veralteter Wert.
    SensorReading current(uint32_t now) const;

    /// Alter der Temperatur. Nur sinnvoll, solange hasTemperature() gilt.
    uint32_t temperatureAge(uint32_t now) const;

    bool hasTemperature(uint32_t now) const {
        return !std::isnan(current(now).temperature);
    }
    bool hasHumidity(uint32_t now) const {
        return !std::isnan(current(now).humidity);
    }
    float temperature() const;
    float humidity() const;

  private:
    /// now kann etwas älter als die Messung sein, wenn beide aus verschiedenen Tasks stammen. Das zählt als Alter 0.
    static uint32_t age(uint32_t now, uint32_t at) {
        const uint32_t passed = now - at;
        return passed > UINT32_MAX / 2 ? 0 : passed;
    }

    RoomSensor &       sensor_;
    mutable std::mutex mutex_; ///< schützt alles Folgende
    float              temperatureOffset_ = 0;
    float              humidityOffset_    = 0;
    float              temperature_       = NAN;
    float              humidity_          = NAN;
    float              jump_              = NAN; ///< unbestätigter Sprung
    uint32_t           temperatureAt_     = 0;
    uint32_t           humidityAt_        = 0;
};

} // namespace core
