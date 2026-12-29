#include "SystemDiscovery.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace core {

bool SystemInfo::hasDevice(const char * type) const {
    for (uint8_t i = 0; i < deviceCount; i++) {
        if (!strcmp(devices[i].type, type)) {
            return true;
        }
    }
    return false;
}

bool SystemInfo::hasHeatingCircuit(uint8_t hc) const {
    return hc >= 1 && hc <= kMaxHeatingCircuits && (heatingCircuits & (1 << (hc - 1)));
}

bool SystemInfo::hasPhysicalRemote(uint8_t hc) const {
    return hc >= 1 && hc <= kMaxHeatingCircuits && (physicalRemotes & (1 << (hc - 1)));
}

namespace {

// Rang einer Thermostat-Adresse als Hauptregler, 0 = keiner. Üblich ist 0x10, ältere Anlagen haben
// einen RC10/RC20 auf 0x17, Anlagen ohne eigenen Regler ein einzelnes Gerät auf 0x18.
uint8_t masterRank(uint8_t deviceId) {
    return deviceId == 0x10 ? 3 : deviceId == 0x17 ? 2 : deviceId == 0x18 ? 1 : 0;
}

} // namespace

ApiStatus discoverSystem(EmsEspRestClient & client, SystemInfo & out) {
    out = SystemInfo{};

    JsonDocument doc;
    {
        JsonDocument filter;
        filter["system"]["version"]        = true;
        filter["settings"]["readonlyMode"] = true;
        filter["settings"]["fahrenheit"]   = true;
        JsonObject device                  = filter["devices"].add<JsonObject>();
        device["type"]                     = true;
        device["name"]                     = true;
        device["deviceID"]                 = true;
        device["productID"]                = true;

        const ApiStatus status = client.readJson("/api/system/info", filter, doc);
        if (status != ApiStatus::Ok) {
            return status;
        }
    }
    if (!doc["devices"].is<JsonArray>()) { // bis 3.6 hießen die Felder anders
        return ApiStatus::UnsupportedFirmware;
    }

    snprintf(out.version, sizeof(out.version), "%s", doc["system"]["version"] | "");
    out.writable   = !(doc["settings"]["readonlyMode"] | true); // fehlt die Angabe, gilt nur lesen
    out.fahrenheit = doc["settings"]["fahrenheit"] | false;

    bool thermostat = false;
    for (JsonObjectConst device : doc["devices"].as<JsonArrayConst>()) {
        DeviceInfo info{};
        snprintf(info.type, sizeof(info.type), "%s", device["type"] | "");
        snprintf(info.name, sizeof(info.name), "%s", device["name"] | "");
        info.deviceId  = static_cast<uint8_t>(strtoul(device["deviceID"] | "0", nullptr, 16));
        info.productId = device["productID"] | 0;

        if (!strcmp(info.type, "thermostat")) {
            thermostat = true;
            if (masterRank(info.deviceId) > masterRank(out.master.deviceId)) {
                out.master = info;
            }
            // Raumgeräte melden sich je Heizkreis unter 0x18+n (EMS, Junkers) oder 0x38+n (EMS2).
            // Auch ein gerade nicht erreichbares Gerät zählt, es könnte sich jederzeit zurückmelden.
            for (const uint8_t base : {0x18, 0x38}) {
                if (info.deviceId >= base && info.deviceId < base + kMaxHeatingCircuits) {
                    out.physicalRemotes |= static_cast<uint8_t>(1 << (info.deviceId - base));
                }
            }
        }

        if (out.deviceCount == kMaxDevices) {
            out.truncated = true;
        } else {
            out.devices[out.deviceCount++] = info;
        }
    }

    if (!thermostat) {
        return ApiStatus::Ok;
    }

    // Heizkreise stehen als Unterobjekte in den Thermostatwerten: {"hc1":{...},"hc2":{...},"dhw":{...}}
    JsonDocument filter;
    char         key[] = "hc1";
    for (uint8_t hc = 1; hc <= kMaxHeatingCircuits; hc++) {
        key[2]                 = static_cast<char>('0' + hc);
        filter[key]["seltemp"] = true;
    }
    const ApiStatus status = client.readJson("/api/thermostat/values", filter, doc);
    if (status != ApiStatus::Ok) {
        return status;
    }
    for (uint8_t hc = 1; hc <= kMaxHeatingCircuits; hc++) {
        key[2] = static_cast<char>('0' + hc);
        if (doc[key].is<JsonObject>()) {
            out.heatingCircuits |= static_cast<uint8_t>(1 << (hc - 1));
        }
    }
    return ApiStatus::Ok;
}

} // namespace core
