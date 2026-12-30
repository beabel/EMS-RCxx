/**
 * @file network_task.h
 * Startet WLAN und Gateway-Abfrage in einem eigenen Task, damit die Oberfläche nie auf das Netz wartet.
 */
#pragma once

#include "app/heating_service_impl.h"
#include "hal/wifi.h"

namespace hal {

/// Beide Objekte müssen dauerhaft bestehen. Alle Jobs vorher anmelden.
/// simulated: Hinter dem Dienst steckt die erfundene Anlage, er läuft auch ohne WLAN.
bool startNetworkTask(Wifi & wifi, app::HeatingServiceImpl & heating, bool simulated);

/// Kleinster bisher freier Rest des Stapels in Byte, 0 ohne Task
uint32_t networkStackReserve();

} // namespace hal
