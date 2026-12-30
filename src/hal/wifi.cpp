#include "hal/wifi.h"

#include <cstdio>
#include <cstring>

#include <Arduino.h>
#include <WiFi.h>
#include <esp_sntp.h>

namespace hal {
namespace {

using Lock = std::lock_guard<std::mutex>;

std::atomic<bool> timeReceived{false}; // meldet der Netzwerkstapel aus seinem eigenen Task

} // namespace

void Wifi::begin() {
    WiFi.persistent(false); // sonst legt das Funkmodul das Passwort ein zweites Mal ab
    WiFi.setHostname("ems-rcxx");
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false); // das übernimmt WifiFlow
    // Voreingestellt ist der erste gefundene Sender. Bei Mesh und Repeatern soll es der stärkste sein.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

    uint8_t mac[6] = {};
    WiFi.macAddress(mac);
    snprintf(apSsid_, sizeof(apSsid_), "EMS-RCxx-%02X%02X", mac[4], mac[5]);
}

void Wifi::readSettings(uint32_t now) {
    if (started_ && static_cast<int32_t>(now - checkAt_) < 0) {
        return;
    }
    checkAt_                      = now + kCheckMs;
    const app::Settings next      = store_.load();
    const bool          wifi      = strcmp(next.wifiSsid, settings_.wifiSsid) || strcmp(next.wifiPassword, settings_.wifiPassword);
    const bool          clock     = strcmp(next.timezone, settings_.timezone) || strcmp(next.timeServer, settings_.timeServer);
    const bool          known     = !started_;
    settings_                     = next;
    if (clock) {
        clockSet_ = false;
    }
    if (wifi || !started_) {
        started_ = true;
        flow_.configure(settings_.wifiSsid, settings_.wifiPassword, known, now);
    }
}

app::WifiPhase Wifi::tick(uint32_t now, bool idle) {
    readSettings(now);
    collectScan(); // vor flow_, der das Ergebnis braucht
    if (scanRequested_ && !scanning_ && !flow_.scanPending()) {
        flow_.requestScan();
    }
    flow_.tick(now, idle && roaming_);

    if (!clockSet_ && flow_.phase() == app::WifiPhase::Connected) {
        clockSet_ = true;
        startClock();
    }
    if (timeReceived.exchange(false)) {
        timeAnswered_ = true;
        timeServer_   = timeServers_.second[0] && !esp_sntp_getreachability(0) ? timeServers_.second : timeServers_.first;
    }
    publish();
    return flow_.phase();
}

void Wifi::useGatewayTimeServer(const char * name) {
    if (strcmp(name, gatewayTimeServer_)) {
        snprintf(gatewayTimeServer_, sizeof(gatewayTimeServer_), "%s", name);
        if (!settings_.timeServer[0]) {
            clockSet_ = false;
        }
    }
}

void Wifi::startClock() {
    esp_sntp_stop(); // vorher liest der Netzwerkstapel noch in timeServers_
    timeServers_  = app::chooseTimeServers(settings_.timeServer, gatewayTimeServer_);
    timeServer_   = timeServers_.first;
    timeAnswered_ = false;
    timeReceived  = false;
    esp_sntp_set_time_sync_notification_cb([](timeval *) { timeReceived = true; });
    configTzTime(settings_.timezone, timeServers_.first, timeServers_.second[0] ? timeServers_.second : nullptr);
}

void Wifi::publish() {
    app::NetworkState next;
    next.connected   = flow_.phase() == app::WifiPhase::Connected;
    next.accessPoint = flow_.accessPoint();
    strcpy(next.apSsid, apSsid_);
    if (next.connected || next.accessPoint) {
        const IPAddress ip = next.connected ? WiFi.localIP() : WiFi.softAPIP();
        snprintf(next.ip, sizeof(next.ip), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    }
    next.rssi = next.connected && !flow_.switching() ? WiFi.RSSI() : 0;
    strcpy(next.timeServer, timeServer_);
    next.timeAnswered = timeAnswered_;
    Lock lock(mutex_);
    state_ = next;
}

void Wifi::collectScan() {
    if (!scanning_ || radioScanning()) {
        return;
    }
    scanning_         = false;
    const int16_t all = WiFi.scanComplete(); // nach Signalstärke sortiert, negativ bei Fehler
    strongest_        = kNoSignal;
    {
        Lock lock(mutex_);
        foundCount_ = 0;
        for (int16_t i = 0; i < all && foundCount_ < kMaxFound; i++) {
            app::FoundNetwork network{};
            snprintf(network.ssid, sizeof(network.ssid), "%s", WiFi.SSID(i).c_str());
            network.rssi    = static_cast<int8_t>(WiFi.RSSI(i));
            if (!strcmp(network.ssid, settings_.wifiSsid) && network.rssi > strongest_) {
                strongest_ = network.rssi;
            }
            network.secured = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;

            bool skip = network.ssid[0] == '\0'; // verstecktes Netz
            for (size_t k = 0; k < foundCount_ && !skip; k++) {
                skip = !strcmp(found_[k].ssid, network.ssid); // mehrere Sender mit demselben Namen
            }
            if (!skip) {
                found_[foundCount_++] = network;
            }
        }
    }
    WiFi.scanDelete();
    scanRequested_ = false;
}

// --- aus jedem Task ---

app::NetworkState Wifi::state() {
    Lock lock(mutex_);
    return state_;
}

bool Wifi::startScan() {
    return !scanRequested_.exchange(true);
}

bool Wifi::scanning() {
    return scanRequested_;
}

size_t Wifi::networks(app::FoundNetwork * out, size_t max) {
    Lock         lock(mutex_);
    const size_t count = foundCount_ < max ? foundCount_ : max;
    memcpy(out, found_, count * sizeof(*out));
    return count;
}

// --- Funkmodul, nur im Netzwerk-Task ---

bool Wifi::connected() {
    return WiFi.status() == WL_CONNECTED;
}

void Wifi::connect(const char * ssid, const char * password) {
    WiFi.begin(ssid, password[0] ? password : nullptr);
}

void Wifi::disconnect() {
    WiFi.disconnect(false, false, 500); // abwarten, sonst gilt kurz noch die alte Verbindung
}

void Wifi::openAccessPoint() {
    WiFi.softAP(apSsid_, settings_.setupCode); // immer mit WPA2, sonst gingen WLAN-Passwort und API-Key offen durch die Luft
}

void Wifi::closeAccessPoint() {
    WiFi.softAPdisconnect(true);
}

bool Wifi::accessPointInUse() {
    return WiFi.softAPgetStationNum() > 0;
}

bool Wifi::scan() {
    scanning_ = true; // auch bei einem Fehler, collectScan() räumt dann auf
    return WiFi.scanNetworks(true) != WIFI_SCAN_FAILED;
}

bool Wifi::radioScanning() {
    return WiFi.scanComplete() == WIFI_SCAN_RUNNING;
}

int Wifi::signal() {
    return WiFi.RSSI();
}

int Wifi::strongest() {
    return strongest_;
}

} // namespace hal
