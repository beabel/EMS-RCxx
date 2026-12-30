#include "ui/logic/connection.h"

namespace ui {

namespace {

constexpr int8_t kWeakRssi = -78; // dBm, wie in der Liste der gefundenen WLANs

Health wifiHealth(const app::NetworkState & network, app::Link link, const app::Settings & settings) {
    if (network.connected) {
        return network.rssi <= kWeakRssi ? Health::Weak : Health::Good;
    }
    if (!settings.wifiSsid[0] || settings.demo) {
        return Health::Off;
    }
    return link == app::Link::WifiFailed ? Health::Bad : Health::Busy;
}

Health gatewayHealth(app::Link link, const app::Settings & settings) {
    if (settings.demo) {
        return Health::Off;
    }
    switch (link) {
    case app::Link::Online:
        return Health::Good;
    case app::Link::WifiConnecting:
        return Health::Busy;
    case app::Link::NotConfigured:
    case app::Link::WifiFailed:
        return Health::Off;
    case app::Link::GatewayUnreachable:
    case app::Link::Unauthorized:
    case app::Link::UnsupportedFirmware:
        break;
    }
    return Health::Bad;
}

} // namespace

Connection connectionOf(const app::NetworkState & network, app::Link link, const app::Settings & settings) {
    Connection result{wifiHealth(network, link, settings), gatewayHealth(link, settings)};
    if (!network.connected) {
        result.gateway = Health::Off;
    }
    return result;
}

} // namespace ui
