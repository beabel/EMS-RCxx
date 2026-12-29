#include "SafetyGuard.h"

#include <string_view>

namespace core {
namespace {

using std::string_view;

constexpr size_t kMaxPath     = 96;
constexpr size_t kMaxSegments = 4;

template <size_t N>
bool isOneOf(string_view value, const string_view (&list)[N]) {
    for (const auto entry : list) {
        if (value == entry) {
            return true;
        }
    }
    return false;
}

constexpr string_view kHeatingDevices[] = {"boiler", "thermostat", "mixer", "solar", "heatpump", "heatsource", "water", "ventilation", "pool"};
constexpr string_view kLists[]          = {"info", "values", "entities"};
constexpr string_view kReserved[]       = {"info", "values", "entities", "commands", "metrics"};

// Mit angehängtem Attribut sucht EMS-ESP nur nach einem Wert und führt keinen Befehl aus.
constexpr string_view kAttributes[] = {"value", "enum", "storage"};

// hc1..hc8 oder dhw, dhw1..dhw9
bool isCircuit(string_view s) {
    if (s.size() == 3 && s.substr(0, 2) == "hc") {
        return s[2] >= '1' && s[2] <= '8';
    }
    return s == "dhw" || (s.size() == 4 && s.substr(0, 3) == "dhw" && s[3] >= '1' && s[3] <= '9');
}

bool isEntity(string_view s) {
    return !isCircuit(s) && !isOneOf(s, kReserved);
}

// Zerlegt "/api/a/b/c". Zugelassen sind nur a-z, 0-9 und _. Damit scheiden Query-Parameter, Prozent-Kodierung,
// "..", doppelte Schrägstriche und Großschreibung von vornherein aus. Liefert 0 bei ungültigem Pfad.
size_t splitPath(const char * path, string_view (&segments)[kMaxSegments]) {
    constexpr string_view prefix = "/api/";
    if (path == nullptr) {
        return 0;
    }
    string_view rest(path);
    if (rest.size() > kMaxPath || rest.substr(0, prefix.size()) != prefix) {
        return 0;
    }
    rest.remove_prefix(prefix.size());

    size_t count = 0;
    while (true) {
        const size_t      slash   = rest.find('/');
        const string_view segment = rest.substr(0, slash);
        if (segment.empty() || count == kMaxSegments) {
            return 0;
        }
        for (const char c : segment) {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
                return 0;
            }
        }
        segments[count++] = segment;
        if (slash == string_view::npos) {
            return count;
        }
        rest.remove_prefix(slash + 1);
    }
}

bool isReadAllowed(const string_view (&s)[kMaxSegments], size_t n) {
    if (n == 2 && s[0] == "system") {
        return s[1] == "info";
    }
    const bool heating = isOneOf(s[0], kHeatingDevices);
    if (!heating && s[0] != "custom") {
        return false;
    }
    switch (n) {
    case 2: // /api/thermostat/values
        return isOneOf(s[1], kLists);
    case 3: // /api/thermostat/hc1/values oder /api/custom/test_x/value
        return isCircuit(s[1]) ? heating && isOneOf(s[2], kLists) : isEntity(s[1]) && isOneOf(s[2], kAttributes);
    case 4: // /api/thermostat/hc1/control/value
        return heating && isCircuit(s[1]) && isEntity(s[2]) && isOneOf(s[3], kAttributes);
    default:
        return false;
    }
}

bool isTestEntity(const string_view (&s)[kMaxSegments], size_t n) {
    constexpr string_view prefix = "test_";
    return n == 2 && s[0] == "custom" && s[1].size() > prefix.size() && s[1].substr(0, prefix.size()) == prefix;
}

bool isWriteAllowed(WritePolicy policy, const string_view (&s)[kMaxSegments], size_t n) {
    if (policy != WritePolicy::Production) {
        return isTestEntity(s, n);
    }
    const bool heating = isOneOf(s[0], kHeatingDevices);
    if (n == 2) {
        return (heating || s[0] == "custom") && isEntity(s[1]);
    }
    return n == 3 && heating && isCircuit(s[1]) && isEntity(s[2]);
}

} // namespace

bool isRequestAllowed(WritePolicy policy, HttpMethod method, const char * path) {
    string_view  segments[kMaxSegments];
    const size_t count = splitPath(path, segments);
    if (count == 0) {
        return false;
    }
    switch (method) {
    case HttpMethod::Get:
        return isReadAllowed(segments, count);
    case HttpMethod::Post:
        return isWriteAllowed(policy, segments, count);
    }
    return false;
}

bool isSystemWideHoliday(const char * path) {
    string_view  s[kMaxSegments];
    const size_t count = splitPath(path, s);
    return count == 2 && s[0] == "thermostat" && (s[1] == "absent" || s[1] == "vacations");
}

bool isInSingleCircuitScope(const char * path, uint8_t hc) {
    string_view  s[kMaxSegments];
    const size_t count = splitPath(path, s);
    if (hc == 0 || count < 2) { // noch keinem Heizkreis zugewiesen
        return false;
    }
    if (count >= 3 && isCircuit(s[1])) {
        return s[1][0] == 'd' || s[1][2] == '0' + hc; // dhw oder der eigene hc
    }
    return isSystemWideHoliday(path);
}

bool isTestStorage(const char * storage) {
    return storage != nullptr && (string_view(storage) == "ram" || string_view(storage) == "nvs");
}

} // namespace core
