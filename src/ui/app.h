/**
 * @file app.h
 * Einstieg in die Bedienoberfläche. Nur aus setup() und loop() aufrufen, LVGL muss gestartet sein.
 */
#pragma once

#include <cstdint>

#include "app/curve_service.h"
#include "app/device_values.h"
#include "app/heating_service.h"
#include "app/history.h"
#include "app/network.h"
#include "app/remote_service.h"
#include "app/room_sensor_service.h"
#include "app/settings.h"
#include "app/updater.h"

namespace ui {

struct Services {
    app::HeatingService & heating;
    app::SettingsStore &  settings;
    app::NetworkService & network;
    app::RemoteService *  remote = nullptr; ///< nullptr: kein Fernthermostat in diesem Build
    app::CurveService *   curve  = nullptr; ///< nullptr: keine lernende Heizkurve
    app::RoomSensorService * sensor = nullptr; ///< nullptr: kein eigener Raumsensor
    void (*brightness)(uint8_t percent) = nullptr; ///< 0 = aus
    const app::History *     history = nullptr; ///< nullptr: keine Verlaufskurven
    void (*flip)(bool flipped) = nullptr; ///< dreht Bild und Touch um 180°
    app::Updater * updater = nullptr; ///< nullptr: keine Updates am Display
    app::DeviceValues (*device)() = nullptr; ///< Werte für die Systemseite
};

/// Die Dienste müssen so lange leben wie die Oberfläche.
void begin(const Services & services);

/// Statt begin() im Update-Modus: nur ein Hinweis, keine Bedienung
void showUpdateNotice(const char * language);

/// In jedem Durchlauf von loop() vor lv_timer_handler() aufrufen. Wartet nie.
void update();

} // namespace ui
