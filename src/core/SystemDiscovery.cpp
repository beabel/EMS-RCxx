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

bool SystemInfo::hasCertainRemote(uint8_t hc) const {
    return hc >= 1 && hc <= kMaxHeatingCircuits && (certainRemotes & (1 << (hc - 1)));
}

namespace {

// Womit sich EMS-ESP meldet, wenn es ein Raumgerät simuliert: Roomctrl::version() in roomcontrol.cpp.
// Auch ein echtes Gerät kann genau diesen Stand haben. Fehlt etwas oder passt es nicht, gilt es als echt.
bool mayBeSimulated(uint8_t deviceId, uint16_t productId, const char * version) {
    constexpr struct {
        uint8_t      base; ///< Adresse für hc1
        uint16_t     product;
        const char * version;
    } remotes[] = {{0x38, 157, "32.02"}, // RC200
                   {0x38, 165, "40.03"}, // RC100
                   {0x38, 200, "40.04"}, // RC100H
                   {0x38, 249, "16.02"}, // RC120RF
                   {0x38, 3, "21.03"},   // RT800
                   {0x18, 113, "02.01"}, // RC20
                   {0x18, 109, "16.05"}}; // FB10
    for (const auto & remote : remotes) {
        if (deviceId >= remote.base && deviceId < remote.base + 4 && productId == remote.product && !strcmp(version, remote.version)) {
            return true;
        }
    }
    return false;
}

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
        filter["ntp"]["NTPStatus"]         = true;
        filter["ntp"]["timestamp"]         = true;
        filter["ntp"]["enabled"]           = true;
        filter["ntp"]["server"]            = true;
        JsonObject device                  = filter["devices"].add<JsonObject>();
        device["type"]                     = true;
        device["name"]                     = true;
        device["deviceID"]                 = true;
        device["productID"]                = true;
        device["version"]                  = true;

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
    if (!strcmp(doc["ntp"]["NTPStatus"] | "", "connected")) {
        out.clock = doc["ntp"]["timestamp"] | 0U;
    }
    if (doc["ntp"]["enabled"] | false) {
        snprintf(out.timeServer, sizeof(out.timeServer), "%s", doc["ntp"]["server"] | "");
    }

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
                    const auto bit = static_cast<uint8_t>(1 << (info.deviceId - base));
                    out.physicalRemotes |= bit;
                    if (!mayBeSimulated(info.deviceId, info.productId, device["version"] | "")) {
                        out.certainRemotes |= bit;
                    }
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

ApiStatus readAssignment(EmsEspRestClient & client, const SystemInfo & system, uint8_t hc, CircuitAssignment & out) {
    out = CircuitAssignment::Unknown;
    if (system.hasPhysicalRemote(hc)) {
        out = CircuitAssignment::RoomDevice;
        return ApiStatus::Ok;
    }

    char       path[56];
    char       control[32];
    char       number[16];
    const auto read = [&](const char * entity, char * text, size_t size) {
        snprintf(path, sizeof(path), "/api/thermostat/hc%u/%s/value", static_cast<unsigned>(hc), entity);
        const ApiStatus status = client.readText(path, text, size);
        return status == ApiStatus::TransportError || status == ApiStatus::Unauthorized ? status : ApiStatus::Ok; // sonst: kein Wert
    };

    ApiStatus status = read("control", control, sizeof(control));
    if (status != ApiStatus::Ok) {
        return status;
    }

    // Der erste Eintrag der Auswahl bedeutet "kein Raumgerät", sein Text ist übersetzt ("off", "aus").
    // Nur beim RC300/RC310 steht dort der Regler selbst. RC30 und einfache Regler haben "control" gar nicht.
    JsonDocument all;
    JsonDocument options;
    all.set(true);
    snprintf(path, sizeof(path), "/api/thermostat/hc%u/control/enum", static_cast<unsigned>(hc));
    status = client.readJson(path, all, options);
    if (status == ApiStatus::TransportError || status == ApiStatus::Unauthorized) {
        return status;
    }
    if (status == ApiStatus::Ok) {
        const char * name = control;
        if (control[0] >= '0' && control[0] <= '9') { // Gateway ist auf Zahlen statt Texte eingestellt
            name = options[atoi(control)] | "";
        }
        bool known = false;
        for (JsonVariantConst option : options.as<JsonArrayConst>()) {
            known = known || !strcmp(option | "", name);
        }
        if (!known || name[0] == '\0' || !strcmp(name, "-")) {
            return ApiStatus::Ok; // Unknown
        }
        if (strcmp(name, "RC310") && strcmp(name, "RC3x") && strcmp(name, options[0] | "")) {
            out = CircuitAssignment::RoomDevice;
            return ApiStatus::Ok;
        }
    }

    // Kein Raumgerät im Spiel. Eine Raumtemperatur kann dann nur der Hauptregler messen. Sitzt er am Kessel oder in
    // einem anderen Heizkreis, meldet er hier keine. Die Solltemperatur kommt im selben Telegramm. Fehlt sie auch,
    // hat das Gateway noch nichts empfangen.
    status = read("currtemp", number, sizeof(number));
    if (status == ApiStatus::Ok && strtof(number, nullptr) > 0) {
        out = CircuitAssignment::Master;
        return ApiStatus::Ok;
    }
    if (status == ApiStatus::Ok) {
        status = read("seltemp", number, sizeof(number));
        if (status == ApiStatus::Ok && number[0] != '\0') {
            out = CircuitAssignment::Free;
        }
    }
    return status;
}

} // namespace core
