#pragma once

#include <cstring>
#include <map>
#include <vector>

#include "RoomSensorDriver.h"

/// Simulierter Sensorstecker. Nachgebildet ist das Verhalten auf der Leitung, damit auch
/// Prüfsummen, Umrechnung und Suche getestet werden. Die Uhr läuft nur über wait().
class MockSensorBus : public core::SensorBus {
  public:
    enum class Part { None, Dht, Ds18b20, Sht3x, Bme280 };

    Part    part    = Part::None;
    int8_t  pin     = 27; ///< Daten oder SDA
    int8_t  scl     = 22;
    uint8_t address = 0x44;
    bool    shorted = false; ///< Leitung auf Masse: liest überall Nullen

    std::vector<uint8_t>                    frame; ///< DHT: 5 Byte, DS18B20: 9 Byte Speicher, SHT3x: 6 Byte
    std::vector<uint8_t>                    rom = {0x28, 0xFF, 0x64, 0x1E, 0x0F, 0x01, 0x16, 0xB0};
    std::map<uint8_t, std::vector<uint8_t>> registers; ///< BME280: Startadresse -> Inhalt
    uint32_t                                waited   = 0;
    int                                     accesses = 0;

    uint8_t dhtPulses(int8_t p, uint16_t * us, uint8_t max) override {
        accesses++;
        if (part != Part::Dht || p != pin || frame.size() != 5 || max < 41) {
            return 0;
        }
        us[0] = 160; // Antwort auf das Startsignal
        for (int i = 0; i < 40; i++) {
            us[i + 1] = (frame[i / 8] >> (7 - i % 8) & 1) ? 120 : 76;
        }
        return 41;
    }

    bool oneWireReset(int8_t p) override {
        accesses++;
        queue_.clear();
        return shorted || (part == Part::Ds18b20 && p == pin);
    }
    void oneWireWrite(int8_t, uint8_t value) override {
        if (value == 0x33) {
            queue_ = rom;
        } else if (value == 0xBE) {
            queue_ = frame;
        }
    }
    uint8_t oneWireRead(int8_t) override {
        if (shorted) {
            return 0;
        }
        if (queue_.empty()) {
            return 0xFF;
        }
        const uint8_t value = queue_.front();
        queue_.erase(queue_.begin());
        return value;
    }

    bool i2cBegin(int8_t sda, int8_t c) override {
        accesses++;
        wired_ = sda == pin && c == scl;
        return true;
    }
    void i2cEnd() override {
        wired_ = false;
    }
    bool i2cWrite(uint8_t a, const uint8_t * data, size_t) override {
        reg_ = data[0];
        return wired_ && a == address && (part == Part::Sht3x || part == Part::Bme280);
    }
    bool i2cRead(uint8_t a, uint8_t * data, size_t length) override {
        const std::vector<uint8_t> & source = part == Part::Sht3x ? frame : registers[reg_];
        if (!wired_ || a != address || source.size() < length) {
            return false;
        }
        memcpy(data, source.data(), length);
        return true;
    }

    void wait(uint32_t ms) override {
        waited += ms;
    }

  private:
    std::vector<uint8_t> queue_;
    uint8_t              reg_   = 0;
    bool                 wired_ = false;
};
