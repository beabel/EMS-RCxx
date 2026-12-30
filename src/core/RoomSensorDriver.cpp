#include "RoomSensorDriver.h"

#include <cstring>
#include <initializer_list>

namespace core {
namespace {

using app::SensorType;

constexpr uint32_t kDs18b20ConversionMs = 800; // Datenblatt: höchstens 750 ms bei 12 Bit
constexpr uint32_t kSht3xMeasureMs      = 20;  // höchstens 15,5 ms
constexpr uint32_t kDhtPauseMs          = 2000;
constexpr uint32_t kBme280MeasureMs     = 15;  // Temperatur und Feuchte einfach abgetastet: höchstens 7 ms

/// Prüfsumme des DS18B20 (Dallas/Maxim)
uint8_t crcDallas(const uint8_t * data, size_t length) {
    uint8_t crc = 0;
    while (length-- > 0) {
        crc ^= *data++;
        for (uint8_t bit = 0; bit < 8; bit++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0x8C : crc >> 1;
        }
    }
    return crc;
}

/// Prüfsumme des SHT3x über einen 16-Bit-Wert
uint8_t crcSensirion(const uint8_t * data) {
    uint8_t crc = 0xFF;
    for (uint8_t i = 0; i < 2; i++) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
        }
    }
    return crc;
}

uint16_t u16le(const uint8_t * data) {
    return static_cast<uint16_t>(data[0] | data[1] << 8);
}
int16_t s16le(const uint8_t * data) {
    return static_cast<int16_t>(u16le(data));
}

} // namespace

const char * sensorModelName(SensorModel model) {
    switch (model) {
    case SensorModel::Dht11:
        return "DHT11";
    case SensorModel::Dht22:
        return "DHT22/AM2302";
    case SensorModel::Ds18b20:
        return "DS18B20";
    case SensorModel::Sht3x:
        return "SHT3x";
    case SensorModel::Bme280:
        return "BME280";
    case SensorModel::Bmp280:
        return "BMP280";
    case SensorModel::None:
        break;
    }
    return "";
}

uint8_t dhtIntervals(const uint32_t * symbols, size_t count, uint16_t * us, uint8_t max) {
    uint8_t  used = 0;
    uint16_t low  = 0;
    for (size_t i = 0; i < count * 2 && used < max; i++) {
        const uint16_t part     = static_cast<uint16_t>(symbols[i / 2] >> (i % 2 * 16));
        const uint16_t duration = part & 0x7FFF;
        if (duration == 0) {
            break;
        }
        if (!(part & 0x8000)) {
            low = duration;
        } else if (low > 0) { // vor der ersten fallenden Flanke liegt nur das Loslassen der Leitung
            us[used++] = low + duration;
        }
    }
    return used;
}

void RoomSensorDriver::configure(SensorType type, int8_t dataPin) {
    wanted_    = type;
    wantedPin_ = dataPin >= 0 && (dataPin == pinA_ || dataPin == pinB_) ? dataPin : -1;
    found_     = SensorType::None;
    model_     = SensorModel::None;
    dataPin_   = -1;
    failures_  = 0;
}

bool RoomSensorDriver::read(SensorReading & reading) {
    if (wanted_ == SensorType::None) {
        return false;
    }
    if (found_ == SensorType::None) {
        return search(reading);
    }
    if (readType(found_, dataPin_, reading)) {
        failures_ = 0;
        return true;
    }
    if (++failures_ >= kSearchAfterFailures) {
        found_ = SensorType::None;
    }
    return false;
}

bool RoomSensorDriver::search(SensorReading & reading) {
    // DHT zuletzt und nach einer Pause: Haben ihn die Suchpulse für die anderen doch geweckt, schweigt er 2 s lang.
    static constexpr SensorType kOrder[] = {SensorType::Sht3x, SensorType::Bme280, SensorType::Ds18b20, SensorType::Dht22};

    for (const SensorType type : kOrder) {
        const bool sameProtocol = type == SensorType::Dht22 && wanted_ == SensorType::Dht11;
        if (wanted_ != SensorType::Auto && wanted_ != type && !sameProtocol) {
            continue;
        }
        if (type == SensorType::Dht22 && wanted_ == SensorType::Auto) {
            bus_.wait(kDhtPauseMs);
        }
        for (const int8_t pin : {pinA_, pinB_}) {
            if (pin < 0 || (wantedPin_ >= 0 && pin != wantedPin_)) {
                continue;
            }
            if (readType(type, pin, reading)) {
                found_    = type;
                dataPin_  = pin;
                failures_ = 0;
                return true;
            }
        }
    }
    return false;
}

bool RoomSensorDriver::readType(SensorType type, int8_t data, SensorReading & reading) {
    if (type == SensorType::Dht22) {
        return readDht(data, reading);
    }
    if (type == SensorType::Ds18b20) {
        return readDs18b20(data, reading);
    }
    const int8_t scl = data == pinA_ ? pinB_ : pinA_;
    if (scl < 0 || !bus_.i2cBegin(data, scl)) {
        return false;
    }
    const bool ok = type == SensorType::Sht3x ? readSht3x(reading) : readBme280(reading);
    bus_.i2cEnd();
    return ok;
}

// Jedes Bit beginnt mit einer fallenden Flanke. Bis zur nächsten vergehen bei 0 rund 76 µs, bei 1 rund 120 µs.
bool RoomSensorDriver::readDht(int8_t pin, SensorReading & reading) {
    constexpr uint8_t kBits = 40;
    uint16_t          us[kBits + 4];
    const uint8_t     count = bus_.dhtPulses(pin, us, sizeof(us) / sizeof(us[0]));
    if (count < kBits) {
        return false;
    }
    uint8_t         data[5] = {};
    const uint16_t * bits   = us + count - kBits; // davor liegt nur die Antwort auf das Startsignal
    for (uint8_t i = 0; i < kBits; i++) {
        if (bits[i] < 50 || bits[i] > 200) {
            return false;
        }
        data[i / 8] = static_cast<uint8_t>(data[i / 8] << 1 | (bits[i] > 98 ? 1 : 0));
    }
    // Lauter Nullen haben eine gültige Prüfsumme, sind aber keine Messung.
    if (static_cast<uint8_t>(data[0] + data[1] + data[2] + data[3]) != data[4] || (data[0] | data[1] | data[2] | data[3]) == 0) {
        return false;
    }
    // Der DHT22 liefert Zehntel in 16 Bit, sein erstes Byte ist also höchstens 3 (100,0 % = 1000).
    // Beim DHT11 stehen dort ganze Prozent, und so trocken misst er nicht.
    if (data[0] > 3) {
        reading.humidity    = data[0] + data[1] * 0.1f;
        reading.temperature = data[2] + (data[3] & 0x7F) * 0.1f;
        model_              = SensorModel::Dht11;
    } else {
        reading.humidity    = (data[0] << 8 | data[1]) * 0.1f;
        reading.temperature = ((data[2] & 0x7F) << 8 | data[3]) * 0.1f;
        model_              = SensorModel::Dht22;
    }
    const uint8_t sign = model_ == SensorModel::Dht11 ? data[3] : data[2];
    if (sign & 0x80) {
        reading.temperature = -reading.temperature;
    }
    return true;
}

bool RoomSensorDriver::readDs18b20(int8_t pin, SensorReading & reading) {
    // Die Familie steckt im ersten Byte der Kennung. Antworten mehrere Bausteine zugleich, stimmt die Prüfsumme nicht.
    uint8_t rom[8];
    if (!bus_.oneWireReset(pin)) {
        return false;
    }
    bus_.oneWireWrite(pin, 0x33); // Kennung lesen
    for (uint8_t & byte : rom) {
        byte = bus_.oneWireRead(pin);
    }
    if (rom[0] != 0x28 || crcDallas(rom, 7) != rom[7]) {
        return false;
    }
    bus_.oneWireWrite(pin, 0x44); // Messung starten
    bus_.wait(kDs18b20ConversionMs);

    uint8_t data[9];
    if (!bus_.oneWireReset(pin)) {
        return false;
    }
    bus_.oneWireWrite(pin, 0xCC); // an alle
    bus_.oneWireWrite(pin, 0xBE); // Speicher lesen
    for (uint8_t & byte : data) {
        byte = bus_.oneWireRead(pin);
    }
    // Eine Leitung nach Masse liest lauter Nullen mit gültiger Prüfsumme, deshalb auch die festen Bits prüfen.
    if (crcDallas(data, 8) != data[8] || (data[4] & 0x9F) != 0x1F) {
        return false;
    }
    reading.temperature = s16le(data) / 16.0f;
    reading.humidity    = NAN;
    model_              = SensorModel::Ds18b20;
    return true;
}

bool RoomSensorDriver::readSht3x(SensorReading & reading) {
    static constexpr uint8_t kMeasure[] = {0x24, 0x00}; // einmal messen, hohe Genauigkeit
    for (const uint8_t address : {0x44, 0x45}) {
        uint8_t data[6];
        if (!bus_.i2cWrite(address, kMeasure, sizeof(kMeasure))) {
            continue;
        }
        bus_.wait(kSht3xMeasureMs);
        if (!bus_.i2cRead(address, data, sizeof(data)) || crcSensirion(data) != data[2] || crcSensirion(data + 3) != data[5]) {
            continue;
        }
        reading.temperature = -45.0f + 175.0f * (data[0] << 8 | data[1]) / 65535.0f;
        reading.humidity    = 100.0f * (data[3] << 8 | data[4]) / 65535.0f;
        model_              = SensorModel::Sht3x;
        return true;
    }
    return false;
}

// Umrechnung nach Datenblatt BME280, Abschnitt 8.1 (Gleitkomma). Die Abgleichwerte werden jedes Mal
// mitgelesen. Das kostet wenige Millisekunden und verträgt den Tausch des Sensors im Betrieb.
bool RoomSensorDriver::readBme280(SensorReading & reading) {
    for (const uint8_t address : {0x76, 0x77}) {
        const auto readRegister = [&](uint8_t reg, uint8_t * data, size_t length) {
            return bus_.i2cWrite(address, &reg, 1) && bus_.i2cRead(address, data, length);
        };
        uint8_t id = 0;
        if (!readRegister(0xD0, &id, 1) || (id != 0x60 && id != 0x58)) {
            continue;
        }
        const bool               hasHumidity     = id == 0x60;
        static constexpr uint8_t kHumidityOnce[] = {0xF2, 0x01};
        static constexpr uint8_t kMeasureOnce[]  = {0xF4, 0x21}; // Temperatur einmal, Druck aus, danach Ruhezustand

        uint8_t t[6];
        uint8_t h1 = 0;
        uint8_t h[7] = {};
        uint8_t raw[5] = {};
        if (!readRegister(0x88, t, sizeof(t)) || (hasHumidity && (!readRegister(0xA1, &h1, 1) || !readRegister(0xE1, h, sizeof(h))))
            || (hasHumidity && !bus_.i2cWrite(address, kHumidityOnce, 2)) || !bus_.i2cWrite(address, kMeasureOnce, 2)) {
            return false;
        }
        bus_.wait(kBme280MeasureMs);
        if (!readRegister(0xFA, raw, hasHumidity ? 5 : 3)) {
            return false;
        }

        const int32_t rawTemperature = raw[0] << 12 | raw[1] << 4 | raw[2] >> 4;
        if (rawTemperature == 0x80000 || rawTemperature == 0 || u16le(t) == 0) { // nicht gemessen oder Leitung gestört
            return false;
        }
        const float t1   = u16le(t);
        const float a    = (rawTemperature / 16384.0f - t1 / 1024.0f) * s16le(t + 2);
        const float b    = rawTemperature / 131072.0f - t1 / 8192.0f;
        const float fine = a + b * b * s16le(t + 4);

        reading.temperature = fine / 5120.0f;
        reading.humidity    = NAN;
        model_              = hasHumidity ? SensorModel::Bme280 : SensorModel::Bmp280;

        const int32_t rawHumidity = raw[3] << 8 | raw[4];
        if (hasHumidity && rawHumidity != 0x8000) {
            const float h2 = s16le(h);
            const float h3 = h[2];
            const float h4 = static_cast<int8_t>(h[3]) * 16 + (h[4] & 0x0F); // 12 Bit mit Vorzeichen
            const float h5 = static_cast<int8_t>(h[5]) * 16 + (h[4] >> 4);
            const float h6 = static_cast<int8_t>(h[6]);
            const float x  = fine - 76800.0f;
            float       y  = (rawHumidity - (h4 * 64.0f + h5 / 16384.0f * x))
                      * (h2 / 65536.0f * (1.0f + h6 / 67108864.0f * x * (1.0f + h3 / 67108864.0f * x)));
            y *= 1.0f - h1 * y / 524288.0f;
            reading.humidity = std::fmin(100.0f, std::fmax(0.0f, y));
        }
        return true;
    }
    return false;
}

} // namespace core
