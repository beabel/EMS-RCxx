#include "app/time_server.h"

#include <cctype>
#include <cstdio>

namespace app {

bool validTimeServer(const char * name) {
    const size_t length = strlen(name);
    if (length == 0 || length >= sizeof(TimeServers::first)) {
        return false;
    }
    for (const char * c = name; *c; c++) {
        if (!isalnum(static_cast<unsigned char>(*c)) && !strchr(".-_", *c)) {
            return false;
        }
    }
    return true;
}

TimeServers chooseTimeServers(const char * own, const char * gateway) {
    TimeServers servers;
    if (validTimeServer(own)) {
        snprintf(servers.first, sizeof(servers.first), "%s", own);
        return servers;
    }
    if (validTimeServer(gateway) && strcmp(gateway, kDefaultTimeServer)) {
        snprintf(servers.first, sizeof(servers.first), "%s", gateway);
        snprintf(servers.second, sizeof(servers.second), "%s", kDefaultTimeServer);
        return servers;
    }
    snprintf(servers.first, sizeof(servers.first), "%s", kDefaultTimeServer);
    return servers;
}

} // namespace app
