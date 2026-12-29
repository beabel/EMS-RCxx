#include "EntityCatalog.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace core {
namespace {

EntityType parseType(const char * type) {
    if (!strcmp(type, "number")) {
        return EntityType::Number;
    }
    if (!strcmp(type, "boolean")) {
        return EntityType::Boolean;
    }
    if (!strcmp(type, "enum")) {
        return EntityType::Enum;
    }
    return !strcmp(type, "command") ? EntityType::Command : EntityType::Text;
}

void valueText(JsonVariantConst value, char (&out)[sizeof(EntityInfo::value)]) {
    out[0] = '\0';
    if (value.is<const char *>()) {
        snprintf(out, sizeof(out), "%s", value.as<const char *>());
    } else if (!value.isNull()) {
        serializeJson(value, out, sizeof(out));
    }
}

EntityInfo parseEntity(const char * name, JsonObjectConst json) {
    EntityInfo info{};
    snprintf(info.name, sizeof(info.name), "%s", name);
    snprintf(info.label, sizeof(info.label), "%s", json["fullname"] | name);
    snprintf(info.unit, sizeof(info.unit), "%s", json["uom"] | "");
    valueText(json["value"], info.value);
    info.type     = parseType(json["type"] | "");
    info.writable = json["writeable"] | false; // Schreibweise des Gateways
    info.readable = json["readable"] | false;
    info.hasRange = json["min"].is<float>() && json["max"].is<float>();
    info.min      = json["min"] | 0.0f;
    info.max      = json["max"] | 0.0f;
    info.options  = json["enum"].as<JsonArrayConst>();
    return info;
}

/// Ein Kreis eines Gerätetyps, oder alles ohne Kreis (circuit = "")
struct Scope {
    EmsEspRestClient & client;
    const char *       device;
    const char *       circuit;
    EntityHandler      handler;
    void *             context;
    EntityKnown        known;
    JsonDocument &     missing; ///< Namen mit Wert, die noch nicht gemeldet wurden
    JsonDocument *     circuits; ///< sammelt Kreise, zu denen es bisher gar keinen Wert gibt, sonst nullptr

    void fullName(char (&out)[sizeof(EntityInfo::name)], const char * name) const {
        snprintf(out, sizeof(out), "%s%s%s", circuit, *circuit ? "." : "", name);
    }
};

void onListed(const char * key, JsonObjectConst json, void * context) {
    const auto * scope = static_cast<const Scope *>(context);
    if (const char * dot = strchr(key, '.')) { // gehört zu einem Kreis, der eigens gelesen wird
        if (scope->circuits) {
            char circuit[8];
            snprintf(circuit, sizeof(circuit), "%.*s", static_cast<int>(dot - key), key);
            (*scope->circuits)[circuit] = true;
        }
        return;
    }
    char name[sizeof(EntityInfo::name)];
    scope->fullName(name, key);
    scope->handler(parseEntity(name, json), scope->context);
    scope->missing.remove(key);
}

// Setzt eine Entität aus einzelnen Attributen zusammen. Langsam, daher nur für das, was in der Liste fehlt.
ApiStatus readSingle(const Scope & scope, const char * key, JsonVariantConst value) {
    char name[sizeof(EntityInfo::name)];
    char base[72];
    char path[88];
    char text[80];
    scope.fullName(name, key);
    if (scope.known) {
        valueText(value, text);
        if (scope.known(name, text, scope.context)) {
            return ApiStatus::Ok;
        }
    }
    if (!entityPath(scope.device, name, base, sizeof(base))) {
        return ApiStatus::InvalidArgument;
    }
    JsonDocument json;
    json["value"]    = value; // steht schon in der Liste der Werte
    json["readable"] = true;
    for (const char * attribute : {"type", "fullname", "writeable", "uom", "min", "max"}) {
        const bool numeric = !strcmp(attribute, "uom") || !strcmp(attribute, "min") || !strcmp(attribute, "max");
        if (numeric && strcmp(json["type"] | "", "number") != 0) {
            continue;
        }
        snprintf(path, sizeof(path), "%s/%s", base, attribute);
        const ApiStatus status = scope.client.readText(path, text, sizeof(text));
        if (status == ApiStatus::TransportError || status == ApiStatus::Unauthorized) {
            return status;
        }
        if (status != ApiStatus::Ok) {
            continue; // Attribut gibt es hier nicht
        }
        if (!strcmp(text, "true") || !strcmp(text, "false")) {
            json[attribute] = text[0] == 't';
        } else if (!strcmp(attribute, "min") || !strcmp(attribute, "max")) {
            json[attribute] = strtof(text, nullptr);
        } else {
            json[attribute] = text; // wird kopiert
        }
    }
    if (!strcmp(json["type"] | "", "enum")) {
        JsonDocument all;
        JsonDocument options;
        all.set(true);
        snprintf(path, sizeof(path), "%s/enum", base);
        if (scope.client.readJson(path, all, options) == ApiStatus::Ok) {
            json["enum"] = options;
        }
    }
    scope.handler(parseEntity(name, json.as<JsonObjectConst>()), scope.context);
    return ApiStatus::Ok;
}

// Hat ein Gerät noch gar keine Werte, lehnt das Gateway die Abfrage ab. Seine Einstellungen gibt es trotzdem.
bool usable(ApiStatus status) {
    return status == ApiStatus::Ok || status == ApiStatus::NotFound || status == ApiStatus::Rejected;
}

ApiStatus readScope(const Scope & scope) {
    JsonDocument filter;
    for (const char * field : {"fullname", "uom", "value", "type", "writeable", "readable", "min", "max", "enum"}) {
        filter[field] = true;
    }
    char path[48];
    snprintf(path, sizeof(path), "/api/%s/%s%sentities", scope.device, scope.circuit, *scope.circuit ? "/" : "");
    const ApiStatus status = scope.client.readMembers(path, filter, onListed, const_cast<Scope *>(&scope));
    if (status != ApiStatus::Ok && (!usable(status) || scope.missing.size() == 0)) {
        return status;
    }
    for (JsonPairConst value : scope.missing.as<JsonObjectConst>()) {
        const ApiStatus single = readSingle(scope, value.key().c_str(), value.value());
        if (single != ApiStatus::Ok) {
            return single;
        }
    }
    return ApiStatus::Ok;
}

} // namespace

ApiStatus readCircuitEntities(EmsEspRestClient & client, const char * device, const char * circuit, EntityHandler handler, void * context, EntityKnown known) {
    char         path[48];
    JsonDocument all;
    JsonDocument values;
    all.set(true);
    snprintf(path, sizeof(path), "/api/%s/%s/values", device, circuit);
    const ApiStatus status = client.readJson(path, all, values);
    if (!usable(status)) {
        return status;
    }
    return readScope({client, device, circuit, handler, context, known, values, nullptr});
}

ApiStatus readEntities(EmsEspRestClient & client, const char * device, EntityHandler handler, void * context, EntityKnown known) {
    // Die Gesamtabfrage nennt die Kreise aller Geräte als Unterobjekte. Deren Inhalt filtert der Filter heraus,
    // übrig bleiben die Namen der Kreise und die Werte ohne Kreis.
    JsonDocument values;
    {
        JsonDocument filter;
        char         name[16];
        filter["*"] = true;
        const struct {
            const char * prefix;
            int          max;
        } circuits[] = {{"hc", 8}, {"dhw", 10}, {"ahs", 1}, {"hs", 16}, {"src", 16}};
        filter["dhw"]["-"] = true;
        for (const auto & circuit : circuits) {
            for (int i = 1; i <= circuit.max; i++) {
                snprintf(name, sizeof(name), "%s%d", circuit.prefix, i);
                filter[name]["-"] = true;
            }
        }
        char path[48];
        snprintf(path, sizeof(path), "/api/%s/values", device);
        const ApiStatus status = client.readJson(path, filter, values);
        if (!usable(status)) {
            return status;
        }
    }

    JsonDocument circuits;
    for (JsonPairConst entry : values.as<JsonObjectConst>()) {
        if (entry.value().is<JsonObjectConst>()) {
            circuits[entry.key()] = true;
        }
    }
    for (JsonPairConst circuit : circuits.as<JsonObjectConst>()) {
        values.remove(circuit.key());
    }

    ApiStatus status = readScope({client, device, "", handler, context, known, values, &circuits});
    for (JsonPairConst circuit : circuits.as<JsonObjectConst>()) {
        if (status != ApiStatus::Ok) {
            break;
        }
        const char * name = circuit.key().c_str();
        if (name[0] == 'h' && name[1] == 'c' && !client.managesCircuit(static_cast<uint8_t>(name[2] - '0'))) {
            continue; // zeigt dieses Display ohnehin nicht
        }
        status = readCircuitEntities(client, device, name, handler, context, known);
    }
    return status;
}

bool entityPath(const char * device, const char * name, char * out, size_t size) {
    const int length = snprintf(out, size, "/api/%s/%s", device, name);
    if (length < 0 || static_cast<size_t>(length) >= size) {
        return false;
    }
    // Das Gateway vergleicht ohne Groß- und Kleinschreibung, der Schreibschutz lässt nur Kleinbuchstaben zu.
    for (char * p = out; *p; p++) {
        if (*p == '.') {
            *p = '/';
        } else if (*p >= 'A' && *p <= 'Z') {
            *p = static_cast<char>(*p + ('a' - 'A'));
        }
    }
    return true;
}

// "on", "off", "ON" und "OFF" aus locale_translations.h von EMS-ESP, alle 14 Sprachen
bool isOn(const char * value) {
    for (const char * word : {"1",        "true", "on",   "ON",  "an",  "AN",  "aan", "AAN", "på", "PÅ",
                              "włączono", "wł.",  "açık", "AÇIK", "zap", "ZAP", "be",  "BE",  "开", "вкл.", "ВКЛ."}) {
        if (!strcmp(value, word)) {
            return true;
        }
    }
    return false;
}

bool isOff(const char * value) {
    for (const char * word : {"0",         "false", "off",    "OFF",    "aus", "AUS", "uit", "UIT", "av", "AV",
                              "wyłączono", "wył.",  "kapalı", "KAPALI", "vyp", "VYP", "ki",  "KI",  "关", "изкл.", "ИЗКЛ."}) {
        if (!strcmp(value, word)) {
            return true;
        }
    }
    return false;
}

} // namespace core
