#include "EmsEspRestClient.h"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace core {
namespace {

ApiStatus fromHttp(int code) {
    if (code <= 0) {
        return ApiStatus::TransportError;
    }
    switch (code) {
    case 200:
        return ApiStatus::Ok;
    case 401:
    case 403:
        return ApiStatus::Unauthorized;
    case 404:
        return ApiStatus::NotFound;
    case 429:
        return ApiStatus::TooManyWrites;
    default: // auch 3xx: Weiterleitungen werden nie verfolgt
        return ApiStatus::Rejected;
    }
}

} // namespace

// Einzige Stelle, an der Anfragen das Gerät verlassen. Der Schreibschutz greift davor.
ApiStatus EmsEspRestClient::open(HttpMethod method, const char * path, const char * body) {
    if (!isRequestAllowed(policy_, method, path)) {
        return ApiStatus::BlockedBySafetyGuard;
    }
    const ApiStatus status = fromHttp(transport_.open({method, path, apiKey_, body}));
    if (status != ApiStatus::Ok) {
        transport_.close();
    }
    return status;
}

ApiStatus EmsEspRestClient::readText(const char * path, char * out, size_t size) {
    if (out == nullptr || size == 0) {
        return ApiStatus::InvalidArgument;
    }
    out[0]                 = '\0';
    const ApiStatus status = open(HttpMethod::Get, path, nullptr);
    if (status != ApiStatus::Ok) {
        return status;
    }
    size_t length = 0;
    int    c;
    while ((c = transport_.body().read()) >= 0 && length + 1 < size) {
        out[length++] = static_cast<char>(c);
    }
    transport_.close();
    if (c >= 0) { // passt nicht in den Puffer: lieber kein Wert als ein abgeschnittener
        out[0] = '\0';
        return ApiStatus::ParseError;
    }
    out[length] = '\0';
    return ApiStatus::Ok;
}

ApiStatus EmsEspRestClient::readJson(const char * path, const JsonDocument & filter, JsonDocument & out) {
    out.clear();
    const ApiStatus status = open(HttpMethod::Get, path, nullptr);
    if (status != ApiStatus::Ok) {
        return status;
    }
    LimitedReader              in(transport_.body(), kMaxResponse);
    const DeserializationError error = deserializeJson(out, in, DeserializationOption::Filter(filter));
    transport_.close();
    return error ? ApiStatus::ParseError : ApiStatus::Ok;
}

ApiStatus EmsEspRestClient::readMembers(const char * path, const JsonDocument & filter, MemberHandler handler, void * context) {
    const ApiStatus status = open(HttpMethod::Get, path, nullptr);
    if (status != ApiStatus::Ok) {
        return status;
    }
    // Nur die äußere Ebene wird hier zerlegt. Jeden Eintrag liest ArduinoJson, es hält genau nach dessen "}" an.
    LimitedReader in(transport_.body(), kMaxResponse);
    const auto    next = [&in]() {
        int c;
        do {
            c = in.read();
        } while (c == ' ' || c == '\n' || c == '\r' || c == '\t');
        return c;
    };

    JsonDocument doc;
    char         key[48];
    bool         ok = next() == '{';
    int          c  = ok ? next() : -1;
    while (ok && c != '}') {
        size_t length = 0;
        int    k      = -1;
        ok            = c == '"';
        while (ok && (k = in.read()) != '"') {
            ok = k >= 0 && k != '\\' && length + 1 < sizeof(key);
            if (ok) {
                key[length++] = static_cast<char>(k);
            }
        }
        key[length] = '\0';
        ok          = ok && next() == ':' && !deserializeJson(doc, in, DeserializationOption::Filter(filter)) && doc.is<JsonObject>();
        if (ok) {
            handler(key, doc.as<JsonObjectConst>(), context);
            c = next();
            if (c == ',') {
                c  = next();
                ok = c == '"';
            } else {
                ok = c == '}';
            }
        }
    }
    transport_.close();
    return ok ? ApiStatus::Ok : ApiStatus::ParseError;
}

ApiStatus EmsEspRestClient::writeNumber(const char * path, float value) {
    if (!std::isfinite(value) || std::fabs(value) > 100000.0f) {
        return ApiStatus::InvalidArgument;
    }
    char body[32];
    snprintf(body, sizeof(body), "{\"value\":%.2f}", static_cast<double>(value));
    return write(path, body);
}

ApiStatus EmsEspRestClient::writeText(const char * path, const char * value) {
    if (value == nullptr || value[0] == '\0') { // einen leeren Wert deutet EMS-ESP als Abfrage oder Befehlsaufruf
        return ApiStatus::InvalidArgument;
    }
    for (const char * p = value; *p; p++) {
        if (static_cast<unsigned char>(*p) < 0x20 || *p == '"' || *p == '\\') { // würde das JSON aufbrechen
            return ApiStatus::InvalidArgument;
        }
    }
    // "gerät/entität" ersetzt EMS-ESP durch den Wert jener Entität. Gerätenamen haben mindestens 3 Buchstaben,
    // ein Datumsformat wie "mm/dd/yyyy" bleibt damit erlaubt.
    size_t letters = 0;
    while (isalpha(static_cast<unsigned char>(value[letters]))) {
        letters++;
    }
    if (letters >= 3 && value[letters] == '/') {
        return ApiStatus::InvalidArgument;
    }
    char      body[96];
    const int length = snprintf(body, sizeof(body), "{\"value\":\"%s\"}", value);
    if (length < 0 || static_cast<size_t>(length) >= sizeof(body)) {
        return ApiStatus::InvalidArgument;
    }
    return write(path, body);
}

ApiStatus EmsEspRestClient::write(const char * path, const char * body) {
    if (!isRequestAllowed(policy_, HttpMethod::Post, path)) {
        return ApiStatus::BlockedBySafetyGuard;
    }
    // Im Testbetrieb sind ohnehin nur test_*-Entitäten möglich, die zu keinem Heizkreis gehören.
    if (singleCircuit_ && policy_ != WritePolicy::TestEntitiesOnly && !isInSingleCircuitScope(path, assignedCircuit_)) {
        return ApiStatus::OutsideCircuit;
    }
    if (policy_ == WritePolicy::TestEntitiesOnly) {
        // Der Name allein genügt nicht: Vor jedem Schreiben klären, dass die Entität nur im Gateway liegt.
        // Lässt sich das nicht feststellen, wird nicht geschrieben.
        char storagePath[112];
        char storage[8];
        snprintf(storagePath, sizeof(storagePath), "%s/storage", path);
        const ApiStatus status = readText(storagePath, storage, sizeof(storage));
        if (status == ApiStatus::TransportError || status == ApiStatus::Unauthorized || status == ApiStatus::NotFound) {
            return status;
        }
        if (status != ApiStatus::Ok || !isTestStorage(storage)) {
            return ApiStatus::BlockedBySafetyGuard;
        }
    }
    const ApiStatus status = open(HttpMethod::Post, path, body);
    if (status == ApiStatus::Ok) {
        transport_.close();
    }
    return status;
}

} // namespace core
