#include "room_sensor.h"

#include <Arduino.h>
#include <Wire.h>

#include "board.h"

namespace {

// ---- DHT: Flanken per Interrupt mitschreiben. Interrupts bleiben an, das RGB-Display läuft also ungestört weiter. ----

constexpr uint8_t kMaxEdges = 48;

volatile uint32_t edges[kMaxEdges];
volatile uint8_t  edgeCount = 0;

void ARDUINO_ISR_ATTR onFallingEdge() {
    const uint8_t count = edgeCount;
    if (count < kMaxEdges) {
        edges[count] = micros();
        edgeCount    = count + 1;
    }
}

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
        openDrain(pin);
        digitalWrite(pin, LOW);
        delay(20); // der DHT11 braucht mindestens 18 ms
        edgeCount = 0;
        digitalWrite(pin, HIGH);
        delayMicroseconds(5);
        attachInterrupt(pin, onFallingEdge, FALLING);
        delay(10); // die Antwort dauert höchstens 6 ms
        detachInterrupt(pin);

        const uint8_t count = edgeCount > 0 ? edgeCount - 1 : 0;
        const uint8_t used  = count < max ? count : max;
        for (uint8_t i = 0; i < used; i++) {
            const uint32_t gap = edges[i + 1] - edges[i];
            us[i]              = gap < UINT16_MAX ? gap : UINT16_MAX;
        }
        return used;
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

void sensorTask(void * service) {
    for (;;) {
        static_cast<app::RoomSensorService *>(service)->poll(millis());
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
