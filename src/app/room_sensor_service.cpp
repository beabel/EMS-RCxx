#include "room_sensor_service.h"

namespace app {

void RoomSensorService::applySettings() {
    const Settings now = settings_.load();
    if (!configured_ || now.sensor != type_ || now.sensorDataPin != dataPin_) {
        configured_ = true;
        type_       = now.sensor;
        dataPin_    = now.sensorDataPin;
        measured_   = false; // gleich suchen statt erst in 10 s
        driver_.configure(type_, dataPin_);
        manager_.reset();
        const std::lock_guard<std::mutex> lock(mutex_);
        status_        = SensorState{};
        status_.health = type_ == SensorType::None ? SensorHealth::Off : SensorHealth::NotFound;
    }
    if (now.temperatureOffset != temperatureOffset_ || now.humidityOffset != humidityOffset_) {
        temperatureOffset_ = now.temperatureOffset;
        humidityOffset_    = now.humidityOffset;
        manager_.setOffsets(temperatureOffset_, humidityOffset_);
    }
}

void RoomSensorService::poll(uint32_t now) {
    applySettings();
    if (type_ == SensorType::None || (!measured_ && now < kPowerUpMs) || (measured_ && now - lastMeasureAt_ < kPollIntervalMs)) {
        return;
    }
    measured_      = true;
    lastMeasureAt_ = now;

    const core::SensorManager::Update result = manager_.update(now);
    const std::lock_guard<std::mutex> lock(mutex_);
    status_.model   = driver_.model();
    status_.dataPin = driver_.dataPin();
    switch (result) {
    case core::SensorManager::Update::Ok:
        status_.health = SensorHealth::Ok;
        break;
    case core::SensorManager::Update::Implausible:
        status_.health = SensorHealth::Implausible;
        break;
    case core::SensorManager::Update::ReadFailed:
        status_.health = status_.model == core::SensorModel::None ? SensorHealth::NotFound : SensorHealth::Failed;
        break;
    }
}

SensorState RoomSensorService::state(uint32_t now) const {
    SensorState out;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        out = status_;
    }
    if (out.health == SensorHealth::Off) {
        return out;
    }
    const core::SensorReading reading = manager_.current(now);
    out.temperature                   = reading.temperature;
    out.humidity                      = reading.humidity;
    out.ageMs                         = std::isnan(reading.temperature) ? 0 : manager_.temperatureAge(now);
    return out;
}

} // namespace app
