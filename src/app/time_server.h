/**
 * @file time_server.h
 * Wählt, von welchem Zeitserver das Display die Uhrzeit holt. Ohne Arduino-Header, damit es am PC testbar ist.
 */
#pragma once

#include <cstring>

namespace app {

constexpr char kDefaultTimeServer[] = "pool.ntp.org";

struct TimeServers {
    char first[64]  = {};
    char second[64] = {}; ///< gefragt, wenn der erste nicht antwortet. Leer = keiner

    bool operator==(const TimeServers & other) const {
        return !strcmp(first, other.first) && !strcmp(second, other.second);
    }
};

/// Nur Rechnername oder IPv4-Adresse, ohne Port
bool validTimeServer(const char * name);

/// Ein eigener Server gilt allein. Sonst kommt der des Gateways dran und als Ersatz pool.ntp.org.
TimeServers chooseTimeServers(const char * own, const char * gateway);

} // namespace app
