/**
 * @file connection.h
 * Zustand von WLAN und Gateway für die beiden Symbole, die immer zu sehen sind. Ohne LVGL.
 */
#pragma once

#include "app/heating_service.h"
#include "app/network.h"
#include "app/settings.h"

namespace ui {

constexpr int8_t kWeakRssi = -78; ///< dBm, ab hier gilt der Empfang als schwach

enum class Health : uint8_t {
    Off,  ///< nicht eingerichtet, nicht nötig oder nicht feststellbar
    Busy, ///< verbindet gerade
    Good,
    Weak, ///< verbunden, aber mit schwachem Empfang
    Bad,
};

struct Connection {
    Health wifi;
    Health gateway;

    bool operator==(const Connection & other) const {
        return wifi == other.wifi && gateway == other.gateway;
    }
};

/// Ohne WLAN ist über das Gateway nichts bekannt, dann meldet nur das WLAN den Fehler. In der Simulation fehlt nichts.
Connection connectionOf(const app::NetworkState & network, app::Link link, const app::Settings & settings);

} // namespace ui
