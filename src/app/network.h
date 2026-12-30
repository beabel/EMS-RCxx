/**
 * @file network.h
 * WLAN-Zustand und Netzwerksuche. Aus jedem Task erlaubt, keine Methode wartet.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace app {

struct NetworkState {
    bool   connected   = false;
    bool   accessPoint = false; ///< eigener Zugangspunkt für die Einrichtung ist offen
    char   apSsid[33]  = {};
    char   ip[16]      = {}; ///< Adresse, unter der die Weboberfläche erreichbar ist
    int8_t rssi        = 0;  ///< dBm
    char   timeServer[64] = {}; ///< Zeitserver, der die Uhr stellt oder gerade gefragt wird
    bool   timeAnswered   = false; ///< Er hat geantwortet, seit er eingestellt ist
};

struct FoundNetwork {
    char   ssid[33];
    int8_t rssi; ///< dBm
    bool   secured;
};

/// Nicht "Network", so heißt schon ein globales Objekt von Arduino.
class NetworkService {
  public:
    virtual ~NetworkService() = default;

    virtual NetworkState state()                                  = 0;
    virtual bool         startScan()                              = 0; ///< auch ohne eingerichtetes WLAN
    virtual bool         scanning()                               = 0;
    virtual size_t       networks(FoundNetwork * out, size_t max) = 0; ///< Ergebnis der letzten Suche, stärkstes zuerst
};

} // namespace app
