#include "plants.h"

#include <cstring>

namespace simulator {
namespace {

constexpr const char * kDays[] = {"mo", "tu", "we", "th", "fr", "sa", "su"};

JsonDocument entity(const std::string & label, const char * type, const char * value, bool writable, const char * unit = "") {
    JsonDocument json;
    json["fullname"] = label;
    json["type"]     = type;
    if (value && *value) {
        if (!strcmp(type, "number")) {
            json["value"] = serialized(std::string(value));
        } else if (!strcmp(type, "boolean")) {
            json["value"] = !strcmp(value, "true");
        } else {
            json["value"] = value;
        }
    }
    if (*unit) {
        json["uom"] = unit;
    }
    json["readable"]  = true;
    json["writeable"] = writable;
    return json;
}

JsonDocument number(const std::string & label, const char * value, const char * unit, float min, float max) {
    JsonDocument json = entity(label, "number", value, true, unit);
    json["min"]       = min;
    json["max"]       = max;
    return json;
}

JsonDocument choice(const std::string & label, const char * value, std::initializer_list<const char *> options) {
    JsonDocument json = entity(label, "enum", value, true);
    for (const char * option : options) {
        json["enum"].add(option);
    }
    return json;
}

JsonDocument toggle(const std::string & label, const char * value) {
    return entity(label, "boolean", value, true);
}

JsonDocument reading(const std::string & label, const char * value, const char * unit = "") {
    return entity(label, "number", value, false, unit);
}

void boiler(Plant & p, bool hotWater) {
    p.add("boiler", "outdoortemp", reading("Außentemperatur", "7.2", "°C"));
    p.add("boiler", "curflowtemp", reading("Aktuelle Vorlauftemperatur", "38.4", "°C"));
    p.add("boiler", "rettemp", reading("Rücklauftemperatur", "31.2", "°C"));
    p.add("boiler", "syspress", reading("Systemdruck", "1.5", "bar"));
    p.add("boiler", "curburnpow", reading("Aktuelle Brennerleistung", "24", "%"));
    p.add("boiler", "burnstarts", reading("Brennerstarts", "10250"));
    p.add("boiler", "heatingactive", entity("Heizen aktiv", "boolean", "true", false));
    p.add("boiler", "servicecodenumber", reading("Statusmeldungsnummer", "204"));
    p.add("boiler", "burnmaxpower", number("Maximale Brennerleistung", "60", "%", 23, 100));
    if (!hotWater) {
        return;
    }
    p.add("boiler", "dhw.seltemp", number("WWK gewählte Temperatur", "55", "°C", 0, 254));
    p.add("boiler", "dhw.onetime", toggle("WWK Einmalladung", "false"));
    p.add("boiler", "dhw.seltemplow", number("WWK ausgewählte untere Temperatur", "45", "°C", 0, 254));
    p.add("boiler", "dhw.seltempsingle", number("WWK Einmalladungstemperatur", "60", "°C", 0, 254));
    p.add("boiler", "dhw.comfort1", choice("WWK Komfort-Modus", "gehobener Komfort", {"gehobener Komfort", "Eco"}));
    p.add("boiler", "dhw.maxtemp", number("WWK maximale Temperatur", "65", "°C", 0, 80));
    p.add("boiler", "dhw.circmode", choice("WWK Zirkulationspumpenmodus", "3x3min", {"aus", "1x3min", "2x3min", "3x3min", "4x3min", "5x3min", "6x3min", "kontinuierlich"}));
    p.add("boiler", "dhw.circ", toggle("WWK Zirkulation aktiv", "false"));
    p.add("boiler", "dhw.disinfecting", toggle("WWK Desinfizieren", "false"));
    p.add("boiler", "dhw.disinfectiontemp", number("WWK Desinfektionstemperatur", "70", "°C", 60, 80));
    p.add("boiler", "dhw.curtemp", reading("WWK aktuelle interne Temperatur", "52.3", "°C"));
    p.add("boiler", "dhw.charging", entity("WWK Laden", "boolean", "false", false));
}

void rc310(Plant & p, int circuits, bool english) {
    p.add("thermostat", "errorcode", entity("Fehlercode", "string", "", false));
    p.add("thermostat", "dampedoutdoortemp", reading("Gedämpfte Außentemperatur", english ? "41" : "5.1", english ? "°F" : "°C"));
    p.add("thermostat", "minexttemp", number("Min. Außentemperatur", english ? "7" : "-14", english ? "°F" : "°C", -126, 126));
    p.add("thermostat", "absent", toggle(english ? "absent" : "Abwesend", ""));
    for (int i = 1; i <= circuits; i++) {
        const std::string  hc   = "hc" + std::to_string(i) + ".";
        const std::string  tag  = (english ? "hc" : "HK") + std::to_string(i) + " ";
        const char *       unit = english ? "°F" : "°C";
        const bool         mine = i == 2;
        const auto         temp = [&](const char * celsius, const char * fahrenheit) { return english ? fahrenheit : celsius; };
        p.add("thermostat", hc + "seltemp", number(tag + (english ? "selected room temperature" : "gewählte Raumtemperatur"), temp("21.5", "71"), unit, english ? 32 : 0, english ? 86 : 30));
        p.add("thermostat", hc + "mode", english ? choice(tag + "operating mode", "auto", {"manual", "auto"}) : choice(tag + "Betriebsart", "auto", {"Manuell", "auto"}));
        p.add("thermostat", hc + "comforttemp", number(tag + (english ? "comfort temperature" : "Komforttemperatur"), temp("21.5", "71"), unit, 0, 127));
        p.add("thermostat", hc + "ecotemp", number(tag + (english ? "eco temperature" : "eco Temperatur"), temp("18", "64"), unit, 0, 127));
        p.add("thermostat", hc + "manualtemp", number(tag + (english ? "manual temperature" : "manuelle Temperatur"), temp("21", "70"), unit, 0, 127));
        p.add("thermostat", hc + "tempautotemp", number(tag + (english ? "temporary set temperature automode" : "temporäre Solltemperatur Automatikmodus"), english ? "30" : "-1", unit, english ? 30 : -1, english ? 86 : 30));
        p.add("thermostat", hc + "summertemp", number(tag + "Sommertemperatur", temp("17", "63"), unit, 10, english ? 86 : 30));
        p.add("thermostat", hc + "summersetmode", choice(tag + "Einstellung Sommerbetrieb", "auto", {"Sommer", "auto", "Winter"}));
        p.add("thermostat", hc + "designtemp", number(tag + "Auslegungstemperatur", temp("55", "131"), unit, 0, 254));
        p.add("thermostat", hc + "offsettemp", number(tag + "Temperaturanhebung", "0", unit, -126, 126));
        p.add("thermostat", hc + "maxflowtemp", number(tag + "max. Vorlauftemperatur", temp("60", "140"), unit, 0, 254));
        p.add("thermostat", hc + "heatingtype", choice(tag + "Heizungstyp", "Heizkörper", {"aus", "Heizkörper", "Konvektor", "Fussboden"}));
        p.add("thermostat", hc + "controlmode", choice(tag + "Steuermodus", "Raum", {"Wetter kompensiert", "Basispunkt Außentemp.", "n/a", "Raum", "Leistung", "konstant"}));
        p.add("thermostat", hc + "program", choice(tag + "Programm", "prog 1", {"prog 1", "prog 2"}));
        p.add("thermostat", hc + "switchonoptimization", toggle(tag + "Einschaltoptimierung", "true"));
        p.add("thermostat", hc + "switchtime", entity(tag + (english ? "program switchtime" : "Programmschaltzeit"), "string", "tu 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco", true));
        p.add("thermostat", hc + "control", choice(tag + "Fernsteuerung", mine ? "RC310" : "RC200", {"RC310", "RC200", "RC100", "RC100H", "TC100"}));
        p.add("thermostat", hc + "remotetemp", number(tag + "Raumtemperatur Remote", mine ? "-1" : "21.2", unit, -1, 101));
        p.add("thermostat", hc + "hpcooling", toggle(tag + "WP Kühlen", ""));
        p.add("thermostat", hc + "currtemp", reading(tag + "aktuelle Raumtemperatur", temp("21.3", "71"), unit));
        p.add("thermostat", hc + "targetflowtemp", reading(tag + "berechnete Vorlauftemperatur", temp("41", "106"), unit));
        p.add("thermostat", hc + "vacationmode", entity(tag + "Urlaubsmodus", "boolean", "false", false));
        p.add("thermostat", hc + "modetype", entity(tag + "Modustyp", "enum", "Komfort", false));
    }
    p.add("thermostat", "dhw.mode", choice("WWK Betriebsart", "Eigenprog.", {"aus", "normal", "Komfort", "auto", "Eigenprog.", "Eco+"}));
    p.add("thermostat", "dhw.charge", toggle("WWK Laden", "false"));
    p.add("thermostat", "dhw.disinfecting", toggle("WWK Desinfizieren", "false"));
    p.add("thermostat", "dhw.chargeduration", number("WWK Ladedauer", "15", "min", 15, 2880));
    p.add("thermostat", "dhw.switchtime", entity("WWK Programmschaltzeit", "string", "tu 05:00 comfort, 08:00 off, 16:00 comfort, 21:00 off", true));
    p.add("thermostat", "dhw.circswitchtime", entity("WWK Zirculationsprogramm Schaltzeit", "string", "tu 05:30 on, 22:30 off", true));
    p.add("thermostat", "dhw.disinfectday", choice("WWK Desinfektionstag", "Di", {"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So", "Alle"}));
    p.add("thermostat", "dhw.disinfecttime", number("WWK Desinfektionszeit", "90", "min", 0, 1431));
}

void rc35(Plant & p) {
    p.add("thermostat", "errorcode", entity("Fehlercode", "string", "", false));
    const std::string hc  = "hc1.";
    const std::string tag = "HK1 ";
    p.add("thermostat", hc + "seltemp", number(tag + "gewählte Raumtemperatur", "20.5", "°C", 5, 30));
    p.add("thermostat", hc + "currtemp", reading(tag + "aktuelle Raumtemperatur", "", "°C"));
    p.add("thermostat", hc + "mode", choice(tag + "Betriebsart", "Tag", {"Nacht", "Tag", "auto"}));
    p.add("thermostat", hc + "daytemp", number(tag + "Tagestemperatur", "20.5", "°C", 5, 30));
    p.add("thermostat", hc + "nighttemp", number(tag + "Nachttemperatur", "16.5", "°C", 5, 30));
    p.add("thermostat", hc + "holidaytemp", number(tag + "Urlaubstemperatur", "15", "°C", 5, 30));
    p.add("thermostat", hc + "designtemp", number(tag + "Auslegungstemperatur", "62", "°C", 30, 90));
    p.add("thermostat", hc + "offsettemp", number(tag + "Temperaturanhebung", "0", "°C", -5, 5));
    p.add("thermostat", hc + "controlmode", choice(tag + "Steuermodus", "Außen", {"Außen", "Raum"}));
    p.add("thermostat", hc + "holidays", entity(tag + "Feiertage", "string", "24.12.2026-01.01.2027", true));
    p.add("thermostat", hc + "vacations", entity(tag + "Urlaubstage", "string", "00.00.2000-00.00.2000", true));
    p.add("thermostat", hc + "pause", number(tag + "Pausenzeit", "0", "h", 0, 99));
    p.add("thermostat", hc + "party", number(tag + "Partyzeit", "0", "h", 0, 99));
    p.add("thermostat", hc + "tempautotemp", number(tag + "temporäre Solltemperatur Automatikmodus", "0", "°C", 0, 30));
    p.add("thermostat", hc + "program", choice(tag + "Programm", "Eigen 1", {"Eigen 1", "Familie", "morgens", "abends", "vormittags", "nachmittags", "mittags", "Singles", "Senioren", "neu", "Eigen 2"}));
    p.add("thermostat", hc + "switchtime1", entity(tag + "Programmschaltzeit Eigen 1", "string", "00 mo 05:30 on", true));
    p.add("thermostat", hc + "control", choice(tag + "Fernsteuerung", "aus", {"aus", "FB10", "RC20", "RC20", "RC3x"}));
}

void ui800(Plant & p) {
    p.add("thermostat", "errorcode", entity("Fehlercode", "string", "", false));
    p.add("thermostat", "vacations", entity("Urlaubstage", "string", "10.07.2027-24.07.2027", true));
    for (int i = 1; i <= 2; i++) {
        const std::string hc  = "hc" + std::to_string(i) + ".";
        const std::string tag = "HK" + std::to_string(i) + " ";
        p.add("thermostat", hc + "seltemp", number(tag + "gewählte Raumtemperatur", "21", "°C", 0, 30));
        p.add("thermostat", hc + "currtemp", reading(tag + "aktuelle Raumtemperatur", i == 1 ? "21.3" : "", "°C"));
        p.add("thermostat", hc + "airhumidity", reading(tag + "relative Luftfeuchte", "46", "%"));
        p.add("thermostat", hc + "mode", choice(tag + "Betriebsart", "auto", {"aus", "Manuell", "auto"}));
        p.add("thermostat", hc + "tempautotemp", number(tag + "temporäre Solltemperatur Automatikmodus", "-1", "°C", -1, 30));
        p.add("thermostat", hc + "switchtime", entity(tag + "Programmschaltzeit", "string", "tu 05:30 comfort, 08:00 eco, 15:30 comfort, 22:00 eco", true));
        p.add("thermostat", hc + "cooltemp", number(tag + "Kühltemperatur", "25", "°C", -1, 30));
        p.add("thermostat", hc + "hpoperatingmode", choice(tag + "WP Betriebsmodus", "auto", {"aus", "auto", "Heizen", "Kühlen"}));
        p.add("thermostat", hc + "dewoffset", number(tag + "Taupunktdifferenz", "5", "K", 2, 10));
        p.add("thermostat", hc + "designtemp", number(tag + "Auslegungstemperatur", "35", "°C", 0, 254));
        p.add("thermostat", hc + "offsettemp", number(tag + "Temperaturanhebung", "0", "°C", -126, 126));
        p.add("thermostat", hc + "controlmode", choice(tag + "Steuermodus", "Wetter kompensiert", {"Wetter kompensiert", "Basispunkt Außentemp.", "n/a", "Raum", "Leistung", "konstant"}));
        p.add("thermostat", hc + "boost", toggle(tag + "Boost", "false"));
        p.add("thermostat", hc + "boosttime", number(tag + "Boost-Dauer", "4", "h", 0, 254));
        p.add("thermostat", hc + "control", choice(tag + "Fernsteuerung", "aus", {"aus", "CR10", "CR10H", "CR20RF", "RT800"}));
        p.add("thermostat", hc + "remotetemp", number(tag + "Raumtemperatur Remote", "-1", "°C", -1, 101));
    }
}

void junkers(Plant & p) {
    p.add("thermostat", "errorcode", entity("Fehlercode", "string", "A21 Raumtemperaturfühler defekt", false));
    p.add("thermostat", "hc1.seltemp", number("HK1 gewählte Raumtemperatur", "20", "°C", 5, 30));
    p.add("thermostat", "hc1.currtemp", reading("HK1 aktuelle Raumtemperatur", "19.4", "°C"));
    p.add("thermostat", "hc1.mode", choice("HK1 Betriebsart", "Heizen", {"Frostschutz", "eco", "Heizen", "auto"}));
    p.add("thermostat", "hc1.holidaymode", choice("HK1 Urlaubsbetrieb", "auto", {"Frostschutz", "eco", "Heizen", "auto"}));
    p.add("thermostat", "hc1.heattemp", number("HK1 Heiztemperatur", "20", "°C", 5, 30));
    p.add("thermostat", "hc1.ecotemp", number("HK1 eco Temperatur", "17", "°C", 5, 30));
}

// Solarmodul, Mischer und Wärmepumpe, Namen wie bei EMS-ESP
void solar(Plant & p) {
    p.add("solar", "collectortemp", reading("Kollektortemperatur (TS1)", "64.3", "°C"));
    p.add("solar", "cylbottomtemp", reading("Speicherbodentemperatur (TS2)", "41.7", "°C"));
    p.add("solar", "solarpump", entity("Pumpe (PS1)", "boolean", "true", false));
    p.add("solar", "energylasthour", reading("Energie letzte Std", "820", "Wh"));
    p.add("solar", "energytoday", reading("Energie heute", "4210", "Wh"));
    p.add("solar", "energytotal", reading("Gesamtenergie", "3120.5", "kWh"));
    p.add("solar", "cylmaxtemp", number("maximale Speichertemperatur", "60", "°C", 0, 254));
    p.add("solar", "turnondiff", number("Einschaltdifferenz Pumpe", "8", "°C", 0, 254));
}

void mixers(Plant & p, int circuits) {
    for (int i = 1; i <= circuits; i++) {
        const std::string hc  = "hc" + std::to_string(i) + ".";
        const std::string tag = "HK" + std::to_string(i) + " ";
        p.add("mixer", hc + "flowtemphc", reading(tag + "Vorlauftemperatur HK (TC1)", std::to_string(33 + i).c_str(), "°C"));
        p.add("mixer", hc + "valvestatus", reading(tag + "Mischerventilposition (VC1)", std::to_string(30 + 10 * i).c_str(), "%"));
        p.add("mixer", hc + "pumpstatus", entity(tag + "Pumpenstatus HK (PC1)", "boolean", i % 2 ? "true" : "false", false));
    }
}

void heatPump(Plant & p) {
    p.add("boiler", "hpcompon", entity("WP Kompressor", "boolean", "true", false));
    p.add("boiler", "hpactivity", entity("Kompressoraktivität", "enum", "Heizen", false));
    p.add("boiler", "hppower", reading("Kompressorleistung", "4.2", "kW"));
    p.add("boiler", "hpcompspd", reading("Kompressordrehzahl", "46", "%"));
    p.add("boiler", "nrgconstotal", reading("Gesamtverbrauch", "2310.4", "kWh"));
    p.add("boiler", "nrgsupptotal", reading("Gesamte Energieabgabe", "9120.8", "kWh"));
    p.add("boiler", "auxheaterstatus", reading("Status Zuheizer", "0"));
    p.add("boiler", "hppowerlimit", number("Leistungsgrenze", "6000", "W", 0, 25400));
    p.add("heatpump", "airhumidity", reading("Luftfeuchte", "47", "%"));
    p.add("heatpump", "dewtemperature", reading("Taupunkttemperatur", "9", "°C"));
}

} // namespace

void Plant::add(const char * type, const std::string & name, JsonDocument json) {
    for (auto & device : deviceEntities) {
        if (device.first == type) {
            JsonDocument all;
            deserializeJson(all, device.second);
            all[name] = json;
            device.second.clear();
            serializeJson(all, device.second);
            return;
        }
    }
    JsonDocument all;
    std::string  text;
    all[name] = json;
    serializeJson(all, text);
    deviceEntities.emplace_back(type, text);
}

void Plant::set(const char * type, const std::string & name, const char * value) {
    for (auto & device : deviceEntities) {
        JsonDocument all;
        deserializeJson(all, device.second);
        if (device.first != type || all[name].isNull()) {
            continue;
        }
        const char * kind = all[name]["type"] | "";
        if (!strcmp(kind, "number")) {
            all[name]["value"] = serialized(std::string(value));
        } else if (!strcmp(kind, "boolean")) {
            all[name]["value"] = !strcmp(value, "1") || !strcmp(value, "true");
        } else {
            all[name]["value"] = std::string(value);
        }
        device.second.clear();
        serializeJson(all, device.second);
    }
}

// Heizkreis, Warmwasser und Zirkulation eines RC300 mit erfundenen Zeiten
std::map<int, std::string> & Plant::week(const std::string & key) {
    std::map<int, std::string> & week  = weeks_[key];
    const bool                   circ  = key.find("circ") != std::string::npos;
    const bool                   water = !circ && key.find("dhw") != std::string::npos;
    const bool                   fresh = week.size() < 7 * 2;
    for (int d = 0; fresh && d < 7; d++) {
        week[d * 6]     = std::string(d < 5 ? "05:30" : "07:00") + (circ ? " on" : " comfort");
        week[d * 6 + 1] = std::string(d < 5 ? "08:00" : "22:30") + (circ || water ? " off" : " eco");
        if (d < 5) {
            week[d * 6 + 2] = std::string("15:30") + (circ ? " on" : " comfort");
            week[d * 6 + 3] = std::string("22:00") + (circ || water ? " off" : " eco");
        }
    }
    return week;
}

// Wie switch_program_toJson
void Plant::answerProgram(const std::string & path) {
    const size_t cut  = path.find("switchprogram");
    std::string  name = path.substr(11, cut - 11) + "switchtime"; // "thermostat/hc2/" -> "hc2.switchtime"
    name[name.find('/')] = '.';
    bool supported = false;
    for (auto & device : deviceEntities) {
        supported |= device.first == "thermostat" && device.second.find("\"" + name + "\"") != std::string::npos;
    }
    if (!supported) {
        return;
    }
    JsonDocument out;
    out["rc300"]      = !timesOnly;
    out["times_only"] = timesOnly;
    out["absolute"]   = false;
    out["complete"]   = true;
    for (int day = 0; day < 7; day++) {
        JsonObject entry = out["days"].add<JsonObject>();
        entry["day"]     = kDays[day];
        JsonArray points = entry["points"].to<JsonArray>();
        for (int slot = 0; slot < 6; slot++) {
            const std::string & point = week(name)[day * 6 + slot];
            if (point.empty() || point == "not_set") {
                continue;
            }
            JsonObject json = points.add<JsonObject>();
            json["no"]      = slot;
            json["time"]    = point.substr(0, 5);
            json["minutes"] = std::stoi(point.substr(0, 2)) * 60 + std::stoi(point.substr(3, 2));
            json["mode"]    = point.substr(6);
        }
    }
    serializeJson(out, entityLists[path] = "");
}

// Wie set_rc300_switchtime und set_switchtime: Tag oder Nummer allein zeigt nur an, sonst wird ein Platz geschrieben.
bool Plant::changeSchedule(const std::string & key, const std::string & command, std::string & shown) {
    if (command.size() >= 2 && isdigit(command[0])) {
        std::map<int, std::string> & week = weeks_[key];
        const int no = std::stoi(command.substr(0, 2));
        if (command.size() > 3) {
            week[no] = command.substr(3);
        } else if (!week.count(no)) {
            week[no] = no == 0 ? "mo 05:30 on" : no == 1 ? "mo 22:00 off" : "not_set";
        }
        shown = command.substr(0, 2) + " " + week[no];
        return no < 42;
    }
    for (int day = 0; day < 7; day++) {
        if (command.compare(0, 2, kDays[day]) != 0) {
            continue;
        }
        std::map<int, std::string> & week = this->week(key);
        if (command.size() > 5) {
            week[day * 6 + command[3] - '0'] = command.substr(5);
        }
        shown = kDays[day];
        for (int slot = 0, n = 0; slot < 6; slot++) {
            const std::string & point = week[day * 6 + slot];
            if (!point.empty() && point != "not_set") {
                shown += (n++ ? ", " : " ") + point;
            }
        }
        shown += shown.size() == 2 ? " not_set" : "";
        return true;
    }
    return false;
}

int Plant::change(const std::string & type, const std::string & name, const char * value) {
    std::string text = value;
    if (name.find("switchtime") != std::string::npos && !changeSchedule(name, value, text)) {
        return 400;
    }
    set(type.c_str(), name, text.c_str());
    // Im Automatikbetrieb legt der Regler die neue Temperatur nur bis zum nächsten Schaltpunkt ab.
    if (name.size() == 11 && name.substr(3) == ".seltemp") {
        for (const auto & device : deviceEntities) {
            JsonDocument all;
            deserializeJson(all, device.second);
            if (device.first == type && !strcmp(all[name.substr(0, 4) + "mode"]["value"] | "", "auto")) {
                set(type.c_str(), name.substr(0, 4) + "tempautotemp", value);
                break;
            }
        }
    }
    return 200;
}

int Plant::open(const core::HttpRequest & request) {
    if (!strncmp(request.path, "/api/thermostat/", 16) && strstr(request.path, "switchprogram")) {
        answerProgram(request.path + 5);
    }
    if (request.method == core::HttpMethod::Post && offline == 0 && forcedStatus == 0 && !strncmp(request.path, "/api/", 5) && strncmp(request.path, "/api/custom/", 12)) {
        std::string  path = request.path + 5;
        const size_t cut  = path.find('/');
        std::string  name = path.substr(cut + 1);
        for (char & c : name) {
            c = c == '/' ? '.' : c;
        }
        JsonDocument body;
        deserializeJson(body, request.body);
        busWrites.push_back(path + "=" + body["value"].as<std::string>());
        return change(path.substr(0, cut), name, body["value"].as<std::string>().c_str());
    }
    return MockEmsEspRestServer::open(request);
}

void loadPlant(Plant & plant, int number) {
    plant.values.clear();
    switch (number) {
    case 1:
        plant.title   = "RC35";
        plant.devices = R"({"type":"boiler","name":"GB142","deviceID":"0x08","productID":123},{"type":"thermostat","name":"RC35","deviceID":"0x10","productID":86})";
        boiler(plant, true);
        rc35(plant);
        break;
    case 2:
        plant.title   = "UI800 mit Wärmepumpe";
        plant.devices = R"({"type":"boiler","name":"CS6800i","deviceID":"0x08","productID":172},{"type":"thermostat","name":"UI800","deviceID":"0x10","productID":253})";
        boiler(plant, true);
        ui800(plant);
        break;
    case 3:
        plant.title   = "FW120 ohne Warmwasser";
        plant.devices = R"({"type":"boiler","name":"Condens","deviceID":"0x08","productID":95},{"type":"thermostat","name":"FW120","deviceID":"0x10","productID":192})";
        boiler(plant, false);
        junkers(plant);
        break;
    case 4:
        plant.title    = "RC310, °F, englisch";
        plant.settings = R"("readonlyMode":false,"fahrenheit":true)";
        plant.devices  = R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123},{"type":"thermostat","name":"RC310","deviceID":"0x10","productID":158})";
        rc310(plant, 1, true);
        break;
    case 5:
        plant.title     = "CW100, nur Uhrzeiten änderbar";
        plant.timesOnly = true;
        plant.devices   = R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123},{"type":"thermostat","name":"CW100","deviceID":"0x10","productID":157})";
        boiler(plant, true);
        rc310(plant, 1, false);
        break;
    case 6:
        plant.title   = "RC310 mit vier Heizkreisen, Solar und Mischern";
        plant.devices = R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123},{"type":"thermostat","name":"RC310","deviceID":"0x10","productID":158},)"
                        R"({"type":"mixer","name":"MM100","deviceID":"0x20","productID":160},{"type":"solar","name":"SM200","deviceID":"0x30","productID":164})";
        boiler(plant, true);
        rc310(plant, 4, false);
        mixers(plant, 4);
        solar(plant);
        break;
    case 7:
        plant.title   = "UI800, Wärmepumpe und Solar";
        plant.devices = R"({"type":"boiler","name":"CS6800i","deviceID":"0x08","productID":172},{"type":"thermostat","name":"UI800","deviceID":"0x10","productID":253},)"
                        R"({"type":"heatpump","name":"HP Module","deviceID":"0x53","productID":248},{"type":"solar","name":"SM100","deviceID":"0x30","productID":163})";
        boiler(plant, true);
        ui800(plant);
        heatPump(plant);
        solar(plant);
        break;
    case 8:
        plant.title   = "RC310 mit sechs Heizkreisen";
        plant.devices = R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123},{"type":"thermostat","name":"RC310","deviceID":"0x10","productID":158})";
        boiler(plant, true);
        rc310(plant, 6, false);
        break;
    default:
        plant.title   = "RC310 mit drei Heizkreisen";
        plant.devices = R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123},{"type":"thermostat","name":"RC310","deviceID":"0x10","productID":158},)"
                        R"({"type":"thermostat","name":"RC200","deviceID":"0x38","productID":157},{"type":"thermostat","name":"RC200","deviceID":"0x3A","productID":157})";
        boiler(plant, true);
        rc310(plant, 3, false);
    }
}

} // namespace simulator
