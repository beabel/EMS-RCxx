#include "app/demo_gateway.h"

#include <ArduinoJson.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "app/time_server.h"

namespace app {
namespace {

constexpr time_t kFirstClock = 1798560600; // Dienstag, 29.12.2026, 17:10 Uhr in Mitteleuropa

constexpr const char * kDays[] = {"mo", "tu", "we", "th", "fr", "sa", "su"};

// Kreise wie im JSON von EMS-ESP
constexpr int8_t kAll     = -1;
constexpr int8_t kNoGroup = 0;
constexpr int8_t kDhw     = 9;
constexpr int8_t kParts[] = {kNoGroup, 1, 2, 3, kDhw};
constexpr size_t kPartCount = sizeof(kParts) / sizeof(kParts[0]);

enum class Kind : uint8_t { Number, Boolean, Choice, Text };

struct Entity {
    const char * device;
    const char * name; ///< "hc.seltemp" gilt für jeden Heizkreis
    const char * german;
    const char * english;
    Kind         kind;
    bool         writable;
    const char * value;   ///< bei einer Auswahl die Nummer
    const char * unit;
    int16_t      min;
    int16_t      max;
    const char * options;        ///< deutsch, getrennt durch "|"
    const char * englishOptions; ///< nullptr = wie deutsch
};

constexpr Entity reading(const char * device, const char * name, const char * german, const char * english, const char * value, const char * unit) {
    return {device, name, german, english, Kind::Number, false, value, unit, 0, 0, nullptr, nullptr};
}
constexpr Entity number(const char * device, const char * name, const char * german, const char * english, const char * value, const char * unit, int16_t min, int16_t max) {
    return {device, name, german, english, Kind::Number, true, value, unit, min, max, nullptr, nullptr};
}
constexpr Entity toggle(const char * device, const char * name, const char * german, const char * english, bool writable = true) {
    return {device, name, german, english, Kind::Boolean, writable, "false", "", 0, 0, nullptr, nullptr};
}
constexpr Entity choice(const char * device, const char * name, const char * german, const char * english, const char * value, const char * options, const char * englishOptions = nullptr, bool writable = true) {
    return {device, name, german, english, Kind::Choice, writable, value, "", 0, 0, options, englishOptions};
}
constexpr Entity text(const char * device, const char * name, const char * german, const char * english, bool writable) {
    return {device, name, german, english, Kind::Text, writable, "", "", 0, 0, nullptr, nullptr};
}

// Namen, Grenzen und Auswahl folgen dem Quellcode von EMS-ESP, die Werte sind erfunden.
constexpr Entity kEntities[] = {
    reading("boiler", "outdoortemp", "Außentemperatur", "outside temperature", "4.6", "°C"),
    reading("boiler", "curflowtemp", "Aktuelle Vorlauftemperatur", "current flow temperature", "28", "°C"),
    reading("boiler", "rettemp", "Rücklauftemperatur", "return temperature", "25", "°C"),
    reading("boiler", "syspress", "Systemdruck", "system pressure", "1.6", "bar"),
    reading("boiler", "curburnpow", "Aktuelle Brennerleistung", "burner current power", "0", "%"),
    reading("boiler", "burnstarts", "Brennerstarts", "burner starts", "4321", ""),
    toggle("boiler", "heatingactive", "Heizen aktiv", "heating active", false),
    number("boiler", "burnmaxpower", "Maximale Brennerleistung", "burner max power", "70", "%", 20, 100),
    number("boiler", "dhw.seltemp", "WW gewählte Temperatur", "dhw selected temperature", "52", "°C", 0, 80),
    reading("boiler", "dhw.curtemp", "WW aktuelle Temperatur", "dhw current temperature", "50", "°C"),
    toggle("boiler", "dhw.onetime", "WW Einmalladung", "dhw one time charging"),
    toggle("boiler", "dhw.charging", "WW Laden", "dhw charging", false),
    number("boiler", "dhw.seltemplow", "WW untere Temperatur", "dhw selected lower temperature", "44", "°C", 0, 80),
    number("boiler", "dhw.seltempsingle", "WW Einmalladungstemperatur", "dhw single charge temperature", "58", "°C", 0, 80),
    choice("boiler", "dhw.circmode", "WW Zirkulationspumpenmodus", "dhw circulation pump mode", "2", "aus|1x3min|2x3min|3x3min|4x3min|5x3min|6x3min|kontinuierlich", "off|1x3min|2x3min|3x3min|4x3min|5x3min|6x3min|continuous"),
    number("boiler", "dhw.disinfectiontemp", "WW Desinfektionstemperatur", "dhw disinfection temperature", "70", "°C", 60, 80),

    text("thermostat", "errorcode", "Fehlercode", "error code", false),
    reading("thermostat", "dampedoutdoortemp", "Gedämpfte Außentemperatur", "damped outdoor temperature", "5.2", "°C"),
    toggle("thermostat", "absent", "Abwesend", "absent"),
    number("thermostat", "hc.seltemp", "gewählte Raumtemperatur", "selected room temperature", "21", "°C", 5, 30),
    reading("thermostat", "hc.currtemp", "aktuelle Raumtemperatur", "current room temperature", "20", "°C"),
    reading("thermostat", "hc.airhumidity", "Luftfeuchte", "relative air humidity", "0", "%"),
    choice("thermostat", "hc.mode", "Betriebsart", "operating mode", "1", "Manuell|auto", "manual|auto"),
    choice("thermostat", "hc.modetype", "Modustyp", "mode type", "1", "eco|Komfort", "eco|comfort", false),
    number("thermostat", "hc.comforttemp", "Komforttemperatur", "comfort temperature", "21", "°C", 5, 30),
    number("thermostat", "hc.ecotemp", "eco Temperatur", "eco temperature", "18", "°C", 5, 30),
    number("thermostat", "hc.manualtemp", "manuelle Temperatur", "manual temperature", "20", "°C", 5, 30),
    number("thermostat", "hc.tempautotemp", "temporäre Solltemperatur Automatikmodus", "temporary set temperature automode", "-1", "°C", -1, 30),
    number("thermostat", "hc.summertemp", "Sommertemperatur", "summer temperature", "17", "°C", 10, 30),
    choice("thermostat", "hc.summersetmode", "Einstellung Sommerbetrieb", "set summer mode", "1", "Sommer|auto|Winter", "summer|auto|winter"),
    number("thermostat", "hc.designtemp", "Auslegungstemperatur", "design temperature", "50", "°C", 20, 90),
    number("thermostat", "hc.offsettemp", "Temperaturanhebung", "offset temperature", "0", "°C", -10, 10),
    number("thermostat", "hc.maxflowtemp", "max. Vorlauftemperatur", "max flow temperature", "60", "°C", 20, 90),
    choice("thermostat", "hc.heatingtype", "Heizungstyp", "heating type", "1", "aus|Heizkörper|Konvektor|Fussboden", "off|radiator|convector|floor"),
    choice("thermostat", "hc.controlmode", "Steuermodus", "control mode", "0", "Wetter kompensiert|Basispunkt Außentemp.|n/a|Raum|Leistung|konstant", "weather compensated|outside basepoint|n/a|room|power|constant"),
    choice("thermostat", "hc.program", "Programm", "program", "0", "prog 1|prog 2"),
    toggle("thermostat", "hc.switchonoptimization", "Einschaltoptimierung", "switch-on optimization"),
    text("thermostat", "hc.switchtime", "Programmschaltzeit", "program switchtime", true),
    choice("thermostat", "hc.control", "Fernsteuerung", "control device", "0", "RC310|RC200|RC100|RC100H|TC100"),
    number("thermostat", "hc.remotetemp", "Raumtemperatur Remote", "room temperature from remote", "-1", "°C", -1, 101),
    number("thermostat", "hc.remotehum", "Luftfeuchte Remote", "room humidity from remote", "-1", "%", -1, 100),
    reading("thermostat", "hc.targetflowtemp", "berechnete Vorlauftemperatur", "target flow temperature", "41", "°C"),
    choice("thermostat", "dhw.mode", "WW Betriebsart", "dhw operating mode", "3", "aus|normal|Komfort|auto|Eigenprog.|Eco+", "off|normal|comfort|auto|own prog|eco+"),
    toggle("thermostat", "dhw.charge", "WW Laden", "dhw charge"),
    number("thermostat", "dhw.chargeduration", "WW Ladedauer", "dhw charge duration", "60", "min", 15, 2880),
    text("thermostat", "dhw.switchtime", "WW Programmschaltzeit", "dhw program switchtime", true),
    text("thermostat", "dhw.circswitchtime", "WW Zirkulationsprogramm Schaltzeit", "dhw circulation program switchtime", true),
    choice("thermostat", "dhw.disinfectday", "WW Desinfektionstag", "dhw disinfection day", "1", "Mo|Di|Mi|Do|Fr|Sa|So|Alle", "mo|tu|we|th|fr|sa|su|all"),
    number("thermostat", "dhw.disinfecttime", "WW Desinfektionszeit", "dhw disinfection time", "120", "min", 0, 1431),

    reading("mixer", "hc.flowtemphc", "Vorlauftemperatur (TC1)", "flow temperature (TC1)", "28", "°C"),
    reading("mixer", "hc.valvestatus", "Mischerventilposition (VC1)", "mixing valve actuator (VC1)", "40", "%"),
    toggle("mixer", "hc.pumpstatus", "Pumpenstatus (PC1)", "pump status (PC1)", false),

    reading("solar", "collectortemp", "Kollektortemperatur (TS1)", "collector temperature (TS1)", "58.4", "°C"),
    reading("solar", "cylbottomtemp", "Speicherbodentemperatur (TS2)", "cylinder bottom temperature (TS2)", "39.5", "°C"),
    toggle("solar", "solarpump", "Pumpe (PS1)", "pump (PS1)", false),
    reading("solar", "energylasthour", "Energie letzte Std", "energy last hour", "640", "Wh"),
    reading("solar", "energytoday", "Energie heute", "energy today", "3150", "Wh"),
    reading("solar", "energytotal", "Gesamtenergie", "energy total", "1875.5", "kWh"),
    number("solar", "cylmaxtemp", "maximale Speichertemperatur", "maximum cylinder temperature", "60", "°C", 0, 90),
    number("solar", "turnondiff", "Einschaltdifferenz Pumpe", "pump turn on difference", "8", "°C", 0, 40),
};
constexpr size_t kEntityCount = sizeof(kEntities) / sizeof(kEntities[0]);

/// Kreis einer Entität: "hc.mode" -> 1 (steht für alle Heizkreise), "dhw.mode" -> kDhw
int8_t groupOf(const Entity & entity) {
    return !strncmp(entity.name, "hc.", 3) ? 1 : !strncmp(entity.name, "dhw.", 4) ? kDhw : kNoGroup;
}
bool inGroup(const Entity & entity, int8_t group) {
    const int8_t own = groupOf(entity);
    return own == group || (own == 1 && group >= 1 && group <= DemoGateway::kCircuits);
}
const char * keyOf(const Entity & entity) {
    const char * dot = strchr(entity.name, '.');
    return dot ? dot + 1 : entity.name;
}

/// Eintrag "number" aus "a|b|c", false hinter dem letzten
bool option(const char * all, int number, std::string & out) {
    while (all && number-- > 0) {
        all = strchr(all, '|');
        all = all ? all + 1 : nullptr;
    }
    if (!all) {
        return false;
    }
    out.assign(all, strcspn(all, "|"));
    return true;
}

/// Wochentag (0 = Montag) und Minute, false bei nicht gestellter Uhr
bool localClock(uint8_t & day, int16_t & minutes) {
    const time_t now = time(nullptr);
    if (now < kClockValid) {
        return false;
    }
    struct tm local;
    localtime_r(&now, &local);
    day     = static_cast<uint8_t>((local.tm_wday + 6) % 7);
    minutes = static_cast<int16_t>(local.tm_hour * 60 + local.tm_min);
    return true;
}

} // namespace

DemoGateway::DemoGateway(SettingsStore & store, bool wholePlant, uint32_t (*clock)())
    : store_(store)
    , wholePlant_(wholePlant)
    , clock_(clock)
    , room_{20.6f, 20.9f, 19.4f} {
    body_.owner = this;
    for (auto & program : week_) {
        for (uint8_t day = 0; day < 7; day++) {
            if (day < 5) {
                program[day][0] = {5 * 60 + 30, true};
                program[day][1] = {8 * 60, false};
                program[day][2] = {15 * 60 + 30, true};
                program[day][3] = {22 * 60, false};
            } else {
                program[day][0] = {7 * 60, true};
                program[day][1] = {22 * 60 + 30, false};
            }
        }
    }
    for (uint8_t hc = 1; hc <= kCircuits; hc++) {
        lastPoint_[hc - 1] = -1;
        set("thermostat", "hc.comforttemp", hc, hc == 1 ? "21.5" : hc == 2 ? "21" : "20");
        set("thermostat", "hc.control", hc, hc == 2 ? "1" : "0");
        set("mixer", "hc.valvestatus", hc, 30.0f + 10 * hc, 0);
    }
    set("thermostat", "hc.heatingtype", 3, "3");
    set("thermostat", "hc.designtemp", 3, "38");
    water_    = 50;
    lastStep_ = clock_();
}

// --- Anfragen ---

int DemoGateway::open(const core::HttpRequest & request) {
    simulate();
    body_.text.clear();
    body_.pos = 0;
    listing_  = Listing::None;
    if (strncmp(request.path, "/api/", 5) != 0) {
        return 404;
    }
    const std::string path = request.path + 5;
    if (path == "system/info") {
        german_ = store_.load().language[0] == '\0' || !strcmp(store_.load().language, "de");
        return reply(systemInfo());
    }

    size_t  index;
    uint8_t hc;
    if (request.method == core::HttpMethod::Post) {
        JsonDocument body;
        if (!find(path.c_str(), index, hc)) {
            return 404;
        }
        if (!request.body || deserializeJson(body, request.body) || body["value"].isNull()) {
            return 400;
        }
        const int status = kEntities[index].writable ? change(index, hc, body["value"].as<std::string>()) : 400;
        simulate(); // ein neuer Wunsch gilt sofort
        return status;
    }

    const size_t      last   = path.rfind('/');
    const size_t      first  = path.find('/');
    const std::string device = path.substr(0, first);
    const std::string group  = last != std::string::npos && last > first ? path.substr(first + 1, last - first - 1) : "";
    const std::string what   = last != std::string::npos ? path.substr(last + 1) : "";
    if (what == "entities" || what == "values") {
        return list(device.c_str(), group.c_str(), what == "values" ? Listing::Values : Listing::Entities);
    }
    if (device == "thermostat" && what == "switchprogram" && group.size() == 3 && group[2] >= '1' && group[2] <= '0' + kCircuits) {
        return group == "dhw" ? 404 : switchProgram(static_cast<uint8_t>(group[2] - '1'));
    }
    if (device == "thermostat" && group == "dhw" && (what == "switchprogram" || what == "circswitchprogram")) {
        return switchProgram(what[0] == 's' ? kCircuits : kCircuits + 1);
    }
    return find(path.substr(0, last).c_str(), index, hc) ? attribute(index, hc, what.c_str()) : 404;
}

void DemoGateway::close() {
    listing_ = Listing::None;
    body_.text.clear();
    body_.pos = 0;
}

int DemoGateway::reply(const std::string & text) {
    body_.text = text;
    return 200;
}

/// Im freien Heizkreis misst niemand, bis das Display selbst als Raumgerät einspringt. Wie beim Gateway fehlt der Wert dann ganz.
bool DemoGateway::present(size_t index, uint8_t hc) const {
    const char * name = kEntities[index].name;
    if (!strcmp(name, "hc.currtemp") && hc == kFreeCircuit && !remoteActive(hc)) {
        return false;
    }
    if (!strcmp(name, "hc.airhumidity") && (!remoteActive(hc) || number("thermostat", "hc.remotehum", hc) < 0)) {
        return false;
    }
    return wholePlant_ || (strcmp(kEntities[index].device, "mixer") != 0 && strcmp(kEntities[index].device, "solar") != 0);
}

/// Meldet das Display gerade die Raumtemperatur dieses Heizkreises?
bool DemoGateway::remoteActive(uint8_t hc) const {
    return number("thermostat", "hc.remotetemp", hc) >= 0;
}

/// "thermostat/hc1/mode" -> Eintrag und Heizkreis (0 = gehört zu keinem)
bool DemoGateway::find(const char * path, size_t & index, uint8_t & hc) const {
    const char * slash = strchr(path, '/');
    if (!slash) {
        return false;
    }
    const std::string device(path, slash);
    std::string       name = slash + 1;
    hc                     = 0;
    if (name.size() > 4 && name.compare(0, 2, "hc") == 0 && name[3] == '/') {
        if (name[2] < '1' || name[2] > '0' + kCircuits) {
            return false;
        }
        hc = static_cast<uint8_t>(name[2] - '0');
        name.replace(0, 4, "hc.");
    } else if (name.compare(0, 4, "dhw/") == 0) {
        name[3] = '.';
    }
    for (index = 0; index < kEntityCount; index++) {
        if (present(index, hc) && device == kEntities[index].device && name == kEntities[index].name) {
            return true;
        }
    }
    return false;
}

std::string DemoGateway::systemInfo() const {
    const time_t now = time(nullptr);
    char         text[160];
    snprintf(text, sizeof(text), R"({"system":{"version":"3.10.0"},"ntp":{"NTPStatus":"connected","timestamp":%lu},"settings":{"readonlyMode":false,"fahrenheit":false},"devices":[)",
             static_cast<unsigned long>(now < kClockValid ? kFirstClock : now));
    std::string out = text;
    out += R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123},{"type":"thermostat","name":"RC310","deviceID":"0x10","productID":158},)"
           R"({"type":"thermostat","name":"RC200","deviceID":"0x39","productID":157})";
    if (wholePlant_) {
        out += R"(,{"type":"mixer","name":"MM100","deviceID":"0x20","productID":160},{"type":"solar","name":"SM100","deviceID":"0x30","productID":163})";
    }
    return out + "]}";
}

int DemoGateway::list(const char * device, const char * group, Listing listing) {
    device_ = nullptr;
    group_  = !*group ? kAll : !strcmp(group, "dhw") ? kDhw : !strncmp(group, "hc", 2) && group[2] >= '1' && group[2] <= '0' + kCircuits && !group[3] ? static_cast<int8_t>(group[2] - '0') : INT8_MAX;
    for (size_t i = 0; i < kEntityCount; i++) {
        if (present(i, 0) && !strcmp(device, kEntities[i].device) && (group_ == kAll || inGroup(kEntities[i], group_))) {
            device_ = kEntities[i].device;
        }
    }
    if (!device_) {
        return 400;
    }
    listing_ = listing;
    part_    = 0;
    next_    = 0;
    first_   = true;
    return reply("{");
}

/// Nächstes Stück einer Liste: eine Entität mit allen Angaben oder alle Werte eines Kreises
bool DemoGateway::nextPart(std::string & out) {
    out.clear();
    for (; listing_ != Listing::None && part_ < static_cast<int8_t>(kPartCount); part_++, next_ = 0) {
        const int8_t group = kParts[part_];
        if (group_ != kAll && group_ != group) {
            continue;
        }
        const uint8_t hc     = group >= 1 && group <= kCircuits ? static_cast<uint8_t>(group) : 0;
        const bool    nested = group_ == kAll && group != kNoGroup;
        const char    circuit[] = {'h', 'c', static_cast<char>('0' + hc), '\0'};
        const char *  name   = group == kDhw ? "dhw" : circuit;
        std::string   values;
        while (next_ < kEntityCount) {
            const size_t   index  = next_++;
            const Entity & entity = kEntities[index];
            if (!present(index, hc) || strcmp(entity.device, device_) != 0 || !inGroup(entity, group)) {
                continue;
            }
            if (listing_ == Listing::Entities) {
                out = first_ ? "\"" : ",\"";
                if (nested) {
                    out = out + name + ".";
                }
                out += keyOf(entity);
                out += "\":" + entityJson(index, hc);
                first_ = false;
                return true;
            }
            values += (values.empty() ? "\"" : ",\"") + std::string(keyOf(entity)) + "\":" + valueJson(index, hc);
        }
        if (!values.empty()) {
            out    = first_ ? "" : ",";
            first_ = false;
            out += nested ? std::string("\"") + name + "\":{" + values + "}" : values;
            part_++;
            next_ = 0;
            return true;
        }
    }
    if (listing_ == Listing::None) {
        return false;
    }
    listing_ = Listing::None;
    out      = "}";
    return true;
}

int DemoGateway::attribute(size_t index, uint8_t hc, const char * name) {
    if (!strcmp(name, "value")) {
        return reply(value(index, hc));
    }
    JsonDocument all;
    deserializeJson(all, entityJson(index, hc));
    return all[name].isNull() ? 400 : reply(all[name].as<std::string>());
}

// --- Werte ---

std::string DemoGateway::value(size_t index, uint8_t hc) const {
    const Entity & entity = kEntities[index];
    if (strstr(entity.name, "switchtime")) {
        return dayText(hc ? static_cast<uint8_t>(hc - 1) : !strcmp(entity.name, "dhw.switchtime") ? kCircuits : kCircuits + 1);
    }
    const auto  own = values_.find(static_cast<uint16_t>(index * 4 + hc));
    std::string raw = own != values_.end() ? own->second : entity.value;
    if (entity.kind == Kind::Choice) {
        std::string text;
        option(german_ || !entity.englishOptions ? entity.options : entity.englishOptions, atoi(raw.c_str()), text);
        return text;
    }
    return raw;
}

std::string DemoGateway::valueJson(size_t index, uint8_t hc) const {
    const Kind kind = kEntities[index].kind;
    return kind == Kind::Number || kind == Kind::Boolean ? value(index, hc) : "\"" + value(index, hc) + "\"";
}

std::string DemoGateway::entityJson(size_t index, uint8_t hc) const {
    static constexpr const char * kKinds[] = {"number", "boolean", "enum", "string"}; // Reihenfolge von Kind
    const Entity &                entity   = kEntities[index];
    std::string                   out      = "{\"fullname\":\"";
    if (hc) {
        out += (german_ ? "HK" : "hc") + std::to_string(hc) + " ";
    }
    out += german_ ? entity.german : entity.english;
    out += std::string("\",\"type\":\"") + kKinds[static_cast<uint8_t>(entity.kind)] + "\",\"value\":" + valueJson(index, hc);
    if (*entity.unit) {
        out += std::string(",\"uom\":\"") + entity.unit + "\"";
    }
    if (entity.kind == Kind::Number && entity.writable) {
        out += ",\"min\":" + std::to_string(entity.min) + ",\"max\":" + std::to_string(entity.max);
    }
    if (entity.kind == Kind::Choice) {
        out += ",\"enum\":[";
        std::string text;
        for (int i = 0; option(german_ || !entity.englishOptions ? entity.options : entity.englishOptions, i, text); i++) {
            out += (i ? ",\"" : "\"") + text + "\"";
        }
        out += "]";
    }
    return out + ",\"readable\":true,\"writeable\":" + (entity.writable ? "true}" : "false}");
}

float DemoGateway::number(const char * device, const char * name, uint8_t hc) const {
    for (size_t i = 0; i < kEntityCount; i++) {
        if (!strcmp(kEntities[i].device, device) && !strcmp(kEntities[i].name, name)) {
            const auto own = values_.find(static_cast<uint16_t>(i * 4 + hc));
            return strtof(own != values_.end() ? own->second.c_str() : kEntities[i].value, nullptr);
        }
    }
    return 0;
}

void DemoGateway::set(const char * device, const char * name, uint8_t hc, const std::string & value) {
    for (size_t i = 0; i < kEntityCount; i++) {
        if (!strcmp(kEntities[i].device, device) && !strcmp(kEntities[i].name, name)) {
            values_[static_cast<uint16_t>(i * 4 + hc)] = value;
        }
    }
}

void DemoGateway::set(const char * device, const char * name, uint8_t hc, float value, int digits) {
    char text[16];
    snprintf(text, sizeof(text), "%.*f", digits, static_cast<double>(value));
    set(device, name, hc, std::string(text));
}

int DemoGateway::change(size_t index, uint8_t hc, const std::string & input) {
    const Entity & entity = kEntities[index];
    if (strstr(entity.name, "switchtime")) {
        return changeProgram(hc ? static_cast<uint8_t>(hc - 1) : !strcmp(entity.name, "dhw.switchtime") ? kCircuits : kCircuits + 1, input) ? 200 : 400;
    }
    std::string next;
    switch (entity.kind) {
    case Kind::Number: {
        char *      end;
        const float wanted = strtof(input.c_str(), &end);
        if (end == input.c_str() || !(wanted >= entity.min) || !(wanted <= entity.max)) {
            return 400;
        }
        char text[16];
        snprintf(text, sizeof(text), "%g", static_cast<double>(roundf(wanted * 10) / 10));
        next = text;
        break;
    }
    case Kind::Boolean:
        next = input == "true" || input == "1" || input == "on" || input == "an" ? "true" : "false";
        break;
    case Kind::Choice: {
        std::string german;
        std::string english;
        for (int i = 0; option(entity.options, i, german) && next.empty(); i++) {
            option(entity.englishOptions ? entity.englishOptions : entity.options, i, english);
            if (input == german || input == english || input == std::to_string(i)) {
                next = std::to_string(i);
            }
        }
        if (next.empty()) {
            return 400;
        }
        break;
    }
    case Kind::Text:
        next = input;
    }
    if (!strcmp(entity.name, "hc.seltemp")) { // je nach Betriebsart dauerhaft oder bis zum nächsten Schaltpunkt
        set("thermostat", number("thermostat", "hc.mode", hc) > 0 ? "hc.tempautotemp" : "hc.manualtemp", hc, next);
    }
    values_[static_cast<uint16_t>(index * 4 + hc)] = next;
    return 200;
}

// --- Zeitprogramm ---

namespace {
const char * modeName(uint8_t program, bool warm) {
    if (program == DemoGateway::kPrograms - 1) { // Zirkulation
        return warm ? "on" : "off";
    }
    return warm ? "comfort" : program < DemoGateway::kCircuits ? "eco" : "off";
}
} // namespace

std::string DemoGateway::dayText(uint8_t program) const {
    const uint8_t day = shownDay_[program];
    std::string   out = kDays[day];
    for (const Point & point : week_[program][day]) {
        if (point.minutes >= 0) {
            char text[24];
            snprintf(text, sizeof(text), "%s %02d:%02d %s", out.size() > 2 ? "," : "", point.minutes / 60, point.minutes % 60, modeName(program, point.warm));
            out += text;
        }
    }
    return out.size() > 2 ? out : out + " not_set";
}

int DemoGateway::switchProgram(uint8_t program) {
    std::string out = R"({"rc300":true,"times_only":false,"absolute":false,"complete":true,"days":[)";
    for (uint8_t day = 0; day < 7; day++) {
        out += std::string(day ? "," : "") + "{\"day\":\"" + kDays[day] + "\",\"points\":[";
        bool first = true;
        for (uint8_t slot = 0; slot < kSlots; slot++) {
            const Point & point = week_[program][day][slot];
            if (point.minutes >= 0) {
                char text[64];
                snprintf(text, sizeof(text), R"(%s{"no":%u,"minutes":%d,"mode":"%s"})", first ? "" : ",", slot, point.minutes, modeName(program, point.warm));
                out += text;
                first = false;
            }
        }
        out += "]}";
    }
    return reply(out + "]}");
}

/// "tu" zeigt nur den Tag, "tu 0 05:30 comfort" setzt einen Platz, "tu 0 not_set" leert ihn.
bool DemoGateway::changeProgram(uint8_t program, const std::string & command) {
    for (uint8_t day = 0; day < 7; day++) {
        if (command.compare(0, 2, kDays[day]) != 0) {
            continue;
        }
        if (command.size() > 5) {
            const int slot = command[3] - '0';
            if (slot < 0 || slot >= kSlots) {
                return false;
            }
            if (command.compare(5, std::string::npos, "not_set") == 0) {
                week_[program][day][slot] = {};
            } else { // ohne sscanf, das allein kostet rund 9 KB Flash
                char *              end;
                const unsigned long hour   = strtoul(command.c_str() + 5, &end, 10);
                const unsigned long minute = *end == ':' ? strtoul(end + 1, &end, 10) : 60;
                if (hour > 23 || minute > 59 || end[0] != ' ' || end[1] == '\0') {
                    return false;
                }
                week_[program][day][slot] = {static_cast<int16_t>(hour * 60 + minute), !strcmp(end + 1, "comfort") || !strcmp(end + 1, "on")};
            }
        }
        shownDay_[program] = day;
        return true;
    }
    return false;
}

// --- Verhalten der Anlage ---

/// Bestimmt die Wunschtemperatur aus Betriebsart, Zeitprogramm und vorübergehender Temperatur.
void DemoGateway::followProgram(uint8_t hc) {
    if (number("thermostat", "hc.mode", hc) == 0) {
        set("thermostat", "hc.seltemp", hc, number("thermostat", "hc.manualtemp", hc));
        return;
    }
    uint8_t today   = 0;
    int16_t minutes = 0;
    bool    warm    = true;
    if (localClock(today, minutes)) {
        int32_t reached = -1;
        for (uint8_t back = 0; back <= 7 && reached < 0; back++) {
            const uint8_t day  = static_cast<uint8_t>((today + 14 - back) % 7);
            int16_t       best = -1;
            for (const Point & point : week_[hc - 1][day]) {
                if (point.minutes > best && (back > 0 || point.minutes <= minutes)) {
                    best    = point.minutes;
                    warm    = point.warm;
                    reached = day * 1440 + best;
                }
            }
        }
        if (reached != lastPoint_[hc - 1]) {
            if (lastPoint_[hc - 1] >= 0) {
                set("thermostat", "hc.tempautotemp", hc, "-1");
            }
            lastPoint_[hc - 1] = reached;
        }
    }
    const float temporary = number("thermostat", "hc.tempautotemp", hc);
    set("thermostat", "hc.modetype", hc, warm ? "1" : "0");
    set("thermostat", "hc.seltemp", hc, temporary >= 5 ? temporary : number("thermostat", warm ? "hc.comforttemp" : "hc.ecotemp", hc));
}

void DemoGateway::simulate() {
    const uint32_t now     = clock_();
    const float    seconds = static_cast<float>(now - lastStep_) / 1000.0f;
    lastStep_              = now;
    heating_               = false;
    for (uint8_t hc = 1; hc <= kCircuits; hc++) {
        followProgram(hc);
        float &     room   = room_[hc - 1];
        const float target = number("thermostat", "hc.seltemp", hc);
        const bool  warmer = room < target - 0.05f;
        if (remoteActive(hc)) {
            room = number("thermostat", "hc.remotetemp", hc);
            set("thermostat", "hc.airhumidity", hc, number("thermostat", "hc.remotehum", hc), 0);
        } else {
            room = warmer ? fminf(target, room + seconds * 0.005f) : fmaxf(target, room - seconds * 0.001f); // 0,3 K je Minute, damit man etwas sieht
        }
        heating_ = heating_ || warmer;
        set("thermostat", "hc.currtemp", hc, room);
        set("thermostat", "hc.targetflowtemp", hc, warmer ? 41.0f : 0.0f, 0);
        set("mixer", "hc.pumpstatus", hc, warmer ? "true" : "false");
        set("mixer", "hc.flowtemphc", hc, warmer ? 41.0f : 27.0f);
    }

    const float wanted   = number("boiler", "dhw.seltemp");
    const auto  isSet    = [this](const char * device, const char * name) {
        size_t  index;
        uint8_t hc;
        return find((std::string(device) + "/dhw/" + name).c_str(), index, hc) && value(index, 0) == "true";
    };
    const bool ordered = isSet("boiler", "onetime") || isSet("thermostat", "charge");
    const bool charge  = water_ < wanted - 0.05f && (ordered || water_ < wanted - 5 || isSet("boiler", "charging"));
    water_             = charge ? fminf(wanted, water_ + seconds * 0.05f) : fmaxf(15, water_ - seconds * 0.0003f);
    if (ordered && !charge) {
        set("boiler", "dhw.onetime", 0, "false");
        set("thermostat", "dhw.charge", 0, "false");
    }
    set("boiler", "dhw.charging", 0, charge ? "true" : "false");
    set("boiler", "dhw.curtemp", 0, water_);
    set("boiler", "heatingactive", 0, heating_ ? "true" : "false");
    set("boiler", "curflowtemp", 0, charge ? 62.0f : heating_ ? 43.5f : 27.0f);
    set("boiler", "rettemp", 0, charge ? 51.0f : heating_ ? 35.0f : 25.5f);
    set("boiler", "curburnpow", 0, charge ? 80.0f : heating_ ? 35.0f : 0.0f, 0);
}

// --- Antwort lesen ---

bool DemoGateway::Body::fill() {
    if (pos < text.size()) {
        return true;
    }
    pos = 0;
    return owner->nextPart(text);
}

int DemoGateway::Body::read() {
    return fill() ? static_cast<unsigned char>(text[pos++]) : -1;
}

size_t DemoGateway::Body::readBytes(char * target, size_t count) {
    size_t done = 0;
    while (done < count && fill()) {
        const size_t n = text.copy(target + done, count - done, pos);
        pos += n;
        done += n;
    }
    return done;
}

} // namespace app
