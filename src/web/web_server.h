/**
 * @file web_server.h
 * HTTP-Server des Displays: liefert die Seite aus, reicht /api/ an WebApi weiter und nimmt neue Firmware an.
 * Solange der eigene Zugangspunkt offen ist, führt er jede Adresse zur Einrichtungsseite.
 */
#pragma once

#include "app/curve_service.h"
#include "app/heating_service.h"
#include "app/network.h"
#include "app/settings.h"
#include "app/updater.h"
#include "web/web_api.h"

namespace web {

/// Einmal in setup() aufrufen, auch schon vor dem WLAN. Die Objekte müssen so lange leben wie das Programm.
/// @return false, wenn der Speicher nicht reicht
bool begin(app::SettingsStore & settings, app::HeatingService & heating, app::NetworkService & network, app::CurveService & curve, app::Updater & updater,
           app::FirmwareTarget & target, RoomSource room);

/// In loop() aufrufen. @return true, wenn über die Weboberfläche Einstellungen geändert wurden
bool loop();

} // namespace web
