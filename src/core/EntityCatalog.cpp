#include "EntityCatalog.h"

#include <cstdio>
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

struct Forward {
    EntityHandler handler;
    void *        context;
};

void onMember(const char * key, JsonObjectConst json, void * context) {
    EntityInfo info{};
    snprintf(info.name, sizeof(info.name), "%s", key);
    snprintf(info.label, sizeof(info.label), "%s", json["fullname"] | key);
    snprintf(info.unit, sizeof(info.unit), "%s", json["uom"] | "");
    const JsonVariantConst value = json["value"];
    if (value.is<const char *>()) {
        snprintf(info.value, sizeof(info.value), "%s", value.as<const char *>());
    } else if (!value.isNull()) {
        serializeJson(value, info.value, sizeof(info.value));
    }
    info.type     = parseType(json["type"] | "");
    info.writable = json["writeable"] | false; // Schreibweise des Gateways
    info.readable = json["readable"] | false;
    info.hasRange = json["min"].is<float>() && json["max"].is<float>();
    info.min      = json["min"] | 0.0f;
    info.max      = json["max"] | 0.0f;
    info.options  = json["enum"].as<JsonArrayConst>();

    const auto * forward = static_cast<const Forward *>(context);
    forward->handler(info, forward->context);
}

} // namespace

ApiStatus readEntities(EmsEspRestClient & client, const char * path, EntityHandler handler, void * context) {
    JsonDocument filter;
    for (const char * field : {"fullname", "uom", "value", "type", "writeable", "readable", "min", "max", "enum"}) {
        filter[field] = true;
    }
    Forward forward{handler, context};
    return client.readMembers(path, filter, onMember, &forward);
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

} // namespace core
