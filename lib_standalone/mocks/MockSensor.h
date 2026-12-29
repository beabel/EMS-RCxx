#pragma once

#include "SensorManager.h"

/// Raumsensor für Tests. connected = false entspricht einem Lese- oder Prüfsummenfehler.
class MockSensor : public core::RoomSensor {
  public:
    core::SensorReading reading;
    bool                connected = true;

    bool read(core::SensorReading & out) override {
        if (connected) {
            out = reading;
        }
        return connected;
    }
};
