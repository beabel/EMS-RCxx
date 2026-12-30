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

constexpr string_view kHeatingDevices[] = {"boiler", "thermostat", "mixer", "solar", "heatpump", "heatsource", "water", "ventilation", "pool",
                                           "controller", "connect", "gateway", "switch", "alert", "extension"};
constexpr string_view kLists[]          = {"info", "values", "entities"};
constexpr string_view kReserved[]       = {"info", "values", "entities", "commands", "metrics"};

constexpr string_view kRemoteEntities[] = {"control", "remotetemp", "remotehum"}; // schreibt der RemoteThermostatController

// Mit angehängtem Attribut sucht EMS-ESP nur nach einem Wert und führt keinen Befehl aus.
constexpr string_view kAttributes[] = {"value", "enum", "storage", "type", "fullname", "uom", "min", "max", "readable", "writeable"};

// Kreise, wie EMS-ESP sie benennt: Heizkreis, Warmwasser, Wärmeerzeuger einer Kaskade und Quellen
constexpr struct {
    string_view prefix;
    int         max;
} kCircuits[] = {{"hc", 8}, {"dhw", 10}, {"ahs", 1}, {"hs", 16}, {"src", 16}};

bool isCircuit(string_view s) {
    if (s == "dhw") {
        return true;
    }
    for (const auto & circuit : kCircuits) {
        const size_t length = circuit.prefix.size();
        if (s.size() <= length || s.size() > length + 2 || s.substr(0, length) != circuit.prefix || s[length] == '0') {
            continue;
        }
        int number = 0;
        for (const char c : s.substr(length)) {
            number = c >= '0' && c <= '9' ? number * 10 + (c - '0') : 1000;
        }
        if (number <= circuit.max) {
            return true;
        }
    }
    return false;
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

// Lesende Befehle: thermostat.cpp registriert sie mit Command::add_json, sie ändern nichts und senden nichts auf den Bus.
bool isSwitchProgram(const string_view (&s)[kMaxSegments]) {
    if (s[0] != "thermostat") {
        return false;
    }
    return s[1].substr(0, 2) == "hc" ? s[2] == "switchprogram" : s[1] == "dhw" && (s[2] == "switchprogram" || s[2] == "circswitchprogram");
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
        return isCircuit(s[1]) ? heating && (isOneOf(s[2], kLists) || isSwitchProgram(s)) : isEntity(s[1]) && isOneOf(s[2], kAttributes);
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
    if (policy == WritePolicy::RoomTargetOnly || policy == WritePolicy::RoomTargetAndRemote) {
        const bool circuit = n == 3 && s[0] == "thermostat" && s[1].substr(0, 2) == "hc" && isCircuit(s[1]);
        return circuit && (s[2] == "seltemp" || s[2] == "tempautotemp" || (policy == WritePolicy::RoomTargetAndRemote && isOneOf(s[2], kRemoteEntities)));
    }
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
        const bool heatingCircuit = s[1].substr(0, 2) == "hc";
        return heatingCircuit ? s[1][2] == '0' + hc : s[1].substr(0, 3) == "dhw";
    }
    return isSystemWideHoliday(path);
}

bool isTestStorage(const char * storage) {
    return storage != nullptr && (string_view(storage) == "ram" || string_view(storage) == "nvs");
}

} // namespace core
