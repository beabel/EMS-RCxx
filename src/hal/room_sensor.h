/**
 * @file room_sensor.h
 * Raumsensor am Sensorstecker des Boards, läuft in einem eigenen Task.
 */
#pragma once

#include "app/room_sensor_service.h"

namespace hal {

/// Einmal aus setup() aufrufen, nachdem die Einstellungen geladen sind. Danach läuft alles von selbst.
/// Der SettingsStore muss dauerhaft bestehen bleiben.
app::RoomSensorService & roomSensorBegin(app::SettingsStore & settings);

} // namespace hal
