#include "room_sensor.h"

#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp32-hal-rmt.h>

#include "board.h"

namespace {

// ---- DHT: Die RMT-Einheit misst die Pulse in Hardware. Per Interrupt verfälscht das WLAN die Zeiten. ----

constexpr uint32_t kDhtTickHz   = 1000000; // 1 Takt = 1 µs
constexpr uint16_t kDhtIdleUs   = 1000;    // so lange Ruhe beendet die Aufnahme, die längste Pause im Signal hat rund 200 µs
constexpr uint8_t  kDhtGlitchUs = 2;       // kürzere Störungen überhört die Hardware
constexpr size_t   kDhtSymbols  = 48;      // eine Antwort braucht 43, der kleinste Speicherblock (ESP32-S3) fasst 48

constexpr uint32_t kReportMs = 60 * 1000;
uint8_t            lastDhtPulses = 0; // für die Diagnosezeile, nur im Sensor-Task benutzt

// ---- 1-Wire: Nur die wenigen µs eines Bits sind gegen Unterbrechung geschützt. ----

portMUX_TYPE oneWireLock = portMUX_INITIALIZER_UNLOCKED;

void writeBit(int8_t pin, bool one) {
    portENTER_CRITICAL(&oneWireLock);
    digitalWrite(pin, LOW);
    delayMicroseconds(one ? 6 : 60);
    digitalWrite(pin, HIGH);
    portEXIT_CRITICAL(&oneWireLock);
    delayMicroseconds(one ? 64 : 10);
}

bool readBit(int8_t pin) {
    portENTER_CRITICAL(&oneWireLock);
    digitalWrite(pin, LOW);
    delayMicroseconds(3);
    digitalWrite(pin, HIGH);
    delayMicroseconds(9);
    const bool one = digitalRead(pin) == HIGH;
    portEXIT_CRITICAL(&oneWireLock);
    delayMicroseconds(55);
    return one;
}

/// Alle Leitungen laufen als Open Drain: HIGH heißt loslassen, der Pull-up zieht hoch.
void openDrain(int8_t pin) {
    pinMode(pin, OUTPUT_OPEN_DRAIN | PULLUP); // zuerst: vorher ignoriert digitalWrite() den Pin
    digitalWrite(pin, HIGH);
}

class GpioSensorBus : public core::SensorBus {
  public:
    uint8_t dhtPulses(int8_t pin, uint16_t * us, uint8_t max) override {
        const gpio_num_t gpio = static_cast<gpio_num_t>(pin);
        rmt_data_t       symbols[kDhtSymbols];
        size_t           count = kDhtSymbols;
        lastDhtPulses          = 0;
        if (!rmtInit(pin, RMT_RX_MODE, RMT_MEM_NUM_BLOCKS_1, kDhtTickHz)) {
            return 0;
        }
        // Nicht über pinMode(): Das nähme der RMT-Einheit den Pin wieder weg.
        gpio_set_level(gpio, 1);
        gpio_set_pull_mode(gpio, GPIO_PULLUP_ONLY);
        gpio_set_direction(gpio, GPIO_MODE_INPUT_OUTPUT_OD);
        gpio_set_level(gpio, 0);
        delay(20); // der DHT11 braucht mindestens 18 ms
        const bool started = rmtSetRxMaxThreshold(pin, kDhtIdleUs) && rmtSetRxMinThreshold(pin, kDhtGlitchUs) && rmtReadAsync(pin, symbols, &count);
        gpio_set_level(gpio, 1);
        delay(12); // die Antwort dauert höchstens 6 ms, dazu die Ruhe am Ende
        const bool done = started && rmtReceiveCompleted(pin);
        rmtDeinit(pin); // immer: gibt den Kanal frei und beendet Schreibzugriffe auf symbols
        if (!done) {
            return 0;
        }
        uint32_t raw[kDhtSymbols];
        for (size_t i = 0; i < count; i++) {
            raw[i] = symbols[i].val;
        }
        lastDhtPulses = core::dhtIntervals(raw, count, us, max);
        return lastDhtPulses;
    }

    bool oneWireReset(int8_t pin) override {
        openDrain(pin);
        delayMicroseconds(50);
        if (digitalRead(pin) == LOW) { // Leitung hängt auf Masse
            return false;
        }
        digitalWrite(pin, LOW);
        delayMicroseconds(490);
        portENTER_CRITICAL(&oneWireLock);
        digitalWrite(pin, HIGH);
        delayMicroseconds(68);
        const bool present = digitalRead(pin) == LOW;
        portEXIT_CRITICAL(&oneWireLock);
        delayMicroseconds(420);
        return present;
    }
    void oneWireWrite(int8_t pin, uint8_t value) override {
        for (uint8_t bit = 0; bit < 8; bit++) {
            writeBit(pin, value >> bit & 1);
        }
    }
    uint8_t oneWireRead(int8_t pin) override {
        uint8_t value = 0;
        for (uint8_t bit = 0; bit < 8; bit++) {
            value |= readBit(pin) << bit;
        }
        return value;
    }

    // Wire ist I2C-Port 0. Der Touch des ESP32-8048S050C liegt auf Port 1.
    bool i2cBegin(int8_t sda, int8_t scl) override {
        if (!Wire.begin(sda, scl, 100000)) {
            return false;
        }
        Wire.setTimeOut(50);
        return true;
    }
    void i2cEnd() override {
        Wire.end();
    }
    bool i2cWrite(uint8_t address, const uint8_t * data, size_t length) override {
        Wire.beginTransmission(address);
        Wire.write(data, length);
        return Wire.endTransmission() == 0;
    }
    bool i2cRead(uint8_t address, uint8_t * data, size_t length) override {
        return Wire.requestFrom(address, length) == length && Wire.readBytes(data, length) == length;
    }

    void wait(uint32_t ms) override {
        delay(ms);
    }
};

/// Einmal je Minute, passend zur Zeile in diagnostics.cpp. Ein DHT liefert 41 bis 42 Pulse, 0 heißt: keine Antwort.
void report(const app::SensorState & state) {
    if (state.model != core::SensorModel::None) {
        Serial.printf("Raumsensor: %s an Pin %d, Messungen gut %u, gescheitert %u, letzter Wert vor %u s, Pulse zuletzt %u, Stapelreserve %u\n",
                      core::sensorModelName(state.model), state.dataPin, static_cast<unsigned>(state.good), static_cast<unsigned>(state.failed),
                      static_cast<unsigned>(state.ageMs / 1000), static_cast<unsigned>(lastDhtPulses),
                      static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    }
}

void sensorTask(void * parameter) {
    auto &   service  = *static_cast<app::RoomSensorService *>(parameter);
    uint32_t reportAt = millis();
    for (;;) {
        service.poll(millis());
        if (millis() - reportAt >= kReportMs) {
            reportAt = millis();
            report(service.state(reportAt));
        }
        delay(1000);
    }
}

} // namespace

namespace hal {

app::RoomSensorService & roomSensorBegin(app::SettingsStore & settings) {
    static GpioSensorBus          bus;
    static app::RoomSensorService service(bus, settings, BOARD.sensorDataPin, BOARD.sensorSclPin);
    static TaskHandle_t           task = nullptr;
    if (task == nullptr && xTaskCreate(sensorTask, "sensor", 4096, &service, 1, &task) != pdPASS) {
        log_e("Sensor-Task startet nicht, zu wenig Speicher");
    }
    return service;
}

} // namespace hal
