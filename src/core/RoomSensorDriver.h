#pragma once

#include <cstddef>
#include <cstdint>

#include "SensorManager.h"
#include "app/settings.h"

namespace core {

/// Was tatsächlich gefunden wurde. Kann von der Einstellung abweichen, etwa DHT22 statt DHT11.
enum class SensorModel : uint8_t { None, Dht11, Dht22, Ds18b20, Sht3x, Bme280, Bmp280 };

const char * sensorModelName(SensorModel model); ///< zur Anzeige, leer bei None

constexpr bool sensorMeasuresHumidity(SensorModel model) {
    return model != SensorModel::None && model != SensorModel::Ds18b20 && model != SensorModel::Bmp280;
}

/// Rechnet eine Aufnahme der RMT-Einheit in Abstände der fallenden Flanken um. Jedes Symbol enthält zwei Abschnitte
/// zu 16 Bit, den ersten unten: Bit 15 = Pegel, darunter die Dauer in µs. Dauer 0 = Ende der Aufnahme.
uint8_t dhtIntervals(const uint32_t * symbols, size_t count, uint16_t * us, uint8_t max);

/// Einfache Leitungsbefehle: auf dem ESP32 in src/hal/room_sensor.cpp, in den Tests simuliert.
class SensorBus {
  public:
    virtual ~SensorBus() = default;

    /// Sendet das Startsignal und zeichnet die Abstände der fallenden Flanken in µs auf. Liefert ihre Anzahl.
    virtual uint8_t dhtPulses(int8_t pin, uint16_t * us, uint8_t max) = 0;

    virtual bool    oneWireReset(int8_t pin)                = 0; ///< true, wenn sich ein Baustein meldet
    virtual void    oneWireWrite(int8_t pin, uint8_t value) = 0;
    virtual uint8_t oneWireRead(int8_t pin)                 = 0;

    virtual bool i2cBegin(int8_t sda, int8_t scl)                               = 0;
    virtual void i2cEnd()                                                       = 0;
    virtual bool i2cWrite(uint8_t address, const uint8_t * data, size_t length) = 0;
    virtual bool i2cRead(uint8_t address, uint8_t * data, size_t length)        = 0;

    virtual void wait(uint32_t ms) = 0;
};

/// Sucht den Raumsensor und liest ihn aus. Fällt er länger aus, wird neu gesucht. Ein Tausch im Betrieb
/// braucht also keinen Neustart. read() blockiert bis zu einer Sekunde (DS18B20), beim Suchen bis zu drei.
class RoomSensorDriver : public RoomSensor {
  public:
    static constexpr uint8_t kSearchAfterFailures = 12; ///< rund eine Minute, siehe RoomSensorService::kRetryMs

    /// pinA und pinB sind die Sensorpins des Boards, -1 = nicht vorhanden. Andere Pins werden nie angesteuert.
    RoomSensorDriver(SensorBus & bus, int8_t pinA, int8_t pinB)
        : bus_(bus)
        , pinA_(pinA)
        , pinB_(pinB) {
    }

    /// Verwirft den gefundenen Sensor und sucht beim nächsten read() neu.
    /// dataPin -1 oder ein Pin, der nicht zum Sensorstecker gehört: beide Pins probieren.
    void configure(app::SensorType type, int8_t dataPin);

    bool read(SensorReading & reading) override;

    /// Zuletzt gefundener Sensor, bleibt bei einem Ausfall stehen.
    SensorModel model() const {
        return model_;
    }
    int8_t dataPin() const {
        return dataPin_;
    }

  private:
    using Type = app::SensorType;

    bool search(SensorReading & reading);
    bool readType(Type type, int8_t data, SensorReading & reading);
    bool readDht(int8_t pin, SensorReading & reading);
    bool readDs18b20(int8_t pin, SensorReading & reading);
    bool readSht3x(SensorReading & reading);
    bool readBme280(SensorReading & reading);

    SensorBus &  bus_;
    const int8_t pinA_;
    const int8_t pinB_;
    Type         wanted_    = Type::Auto;
    int8_t       wantedPin_ = -1;
    Type         found_     = Type::None; ///< None = noch suchen
    SensorModel  model_     = SensorModel::None;
    int8_t       dataPin_   = -1;
    uint8_t      failures_  = 0;
};

} // namespace core
