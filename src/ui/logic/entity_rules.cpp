#include "ui/logic/entity_rules.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "EntityCatalog.h"
#include "ui/logic/schedule.h"
#include "ui/logic/texts.h"

namespace ui {
namespace {

struct NamedRule {
    const char * key;
    Group        group;
    Level        level;
};

// Namen aus locale_translations.h von EMS-ESP, alle Reglerfamilien
constexpr NamedRule kRules[] = {
    {"seltemp", Group::Operation, Standard},
    {"mode", Group::Operation, Standard},
    {"tempautotemp", Group::Operation, Standard},
    {"boost", Group::Operation, Standard},
    {"boosttime", Group::Operation, Standard},
    {"party", Group::Operation, Standard},
    {"pause", Group::Operation, Standard},
    {"onetime", Group::Operation, Standard},
    {"charge", Group::Operation, Standard},
    {"chargeduration", Group::Operation, Advanced},
    {"activated", Group::Operation, Advanced},
    {"comfort", Group::Operation, Advanced},
    {"comfort1", Group::Operation, Advanced},
    {"heatup", Group::Operation, Advanced},
    {"fastheatup", Group::Operation, Advanced},

    {"comforttemp", Group::Temperatures, Advanced},
    {"ecotemp", Group::Temperatures, Advanced},
    {"manualtemp", Group::Temperatures, Advanced},
    {"daytemp", Group::Temperatures, Advanced},
    {"daytemp2", Group::Temperatures, Advanced},
    {"daytemp3", Group::Temperatures, Advanced},
    {"daytemp4", Group::Temperatures, Advanced},
    {"nighttemp", Group::Temperatures, Advanced},
    {"heattemp", Group::Temperatures, Advanced},
    {"holidaytemp", Group::Temperatures, Advanced},
    {"nofrosttemp", Group::Temperatures, Expert},
    {"offtemp", Group::Temperatures, Expert},
    {"settemp", Group::Temperatures, Advanced},
    {"settemplow", Group::Temperatures, Advanced},
    {"seltemplow", Group::Temperatures, Advanced},
    {"seltempsingle", Group::Temperatures, Advanced},
    {"tempecoplus", Group::Temperatures, Advanced},
    {"maxtemp", Group::Temperatures, Expert},

    {"program", Group::Schedule, Advanced},
    {"progmode", Group::Schedule, Advanced},
    {"switchtime", Group::Schedule, Standard},
    {"switchtime1", Group::Schedule, Standard},
    {"switchtime2", Group::Schedule, Standard},
    {"switchonoptimization", Group::Schedule, Advanced},
    {"switchprogmode", Group::Schedule, Expert},

    {"designtemp", Group::Curve, Advanced},
    {"offsettemp", Group::Curve, Advanced},
    {"controlmode", Group::Curve, Expert},
    {"heatingtype", Group::Curve, Expert},
    {"baseflowtemp", Group::Curve, Expert},
    {"minflowtemp", Group::Curve, Expert},
    {"maxflowtemp", Group::Curve, Expert},
    {"roominfluence", Group::Curve, Expert},
    {"roominflfactor", Group::Curve, Expert},
    {"solarinfl", Group::Curve, Expert},
    {"heatingpid", Group::Curve, Expert},

    {"summertemp", Group::Summer, Advanced},
    {"summersetmode", Group::Summer, Advanced},
    {"reducemode", Group::Summer, Expert},
    {"reducetemp", Group::Summer, Expert},
    {"noreducetemp", Group::Summer, Expert},
    {"redthreshold", Group::Summer, Expert},
    {"nofrostmode", Group::Summer, Expert},
    {"nofrostmode1", Group::Summer, Expert},

    {"cooltemp", Group::Cooling, Advanced},
    {"hpoperatingmode", Group::Cooling, Advanced},
    {"hpmode", Group::Cooling, Expert},
    {"hpcooling", Group::Cooling, Expert},
    {"dewoffset", Group::Cooling, Expert},
    {"dewpointcontrol", Group::Cooling, Expert},
    {"roomtempdiff", Group::Cooling, Expert},
    {"hpminflowtemp", Group::Cooling, Expert},
    {"hpminflowwith", Group::Cooling, Expert},
    {"hpminflowwithout", Group::Cooling, Expert},
    {"coolstart", Group::Cooling, Expert},
    {"coolondelay", Group::Cooling, Expert},
    {"cooloffdelay", Group::Cooling, Expert},

    {"circ", Group::Circulation, Advanced},
    {"circmode", Group::Circulation, Advanced},
    {"circprog", Group::Circulation, Advanced},
    {"circswitchtime", Group::Circulation, Standard},
    {"circpump", Group::Circulation, Expert},

    {"disinfecting", Group::Disinfection, Advanced},
    {"disinfect", Group::Disinfection, Advanced},
    {"disinfectiontemp", Group::Disinfection, Expert},
    {"disinfectday", Group::Disinfection, Advanced},
    {"disinfecttime", Group::Disinfection, Advanced},
    {"disinfecthour", Group::Disinfection, Advanced},
    {"disinfectduration", Group::Disinfection, Expert},
    {"dailyheating", Group::Disinfection, Advanced},
    {"dailyheattime", Group::Disinfection, Advanced},

    // Urlaub, alles für jeden erreichbar
    {"absent", Group::Operation, Standard},
    {"holidaymode", Group::Operation, Standard},
    {"vacreducemode", Group::Operation, Advanced},
    {"vacreducetemp", Group::Operation, Advanced},

    // Messwerte, die im Alltag helfen
    {"curtemp", Group::Values, Standard},
    {"charging", Group::Values, Standard},
    {"vacationmode", Group::Values, Standard},
    {"currtemp", Group::Values, Advanced},
    {"modetype", Group::Values, Advanced},
    {"targetflowtemp", Group::Values, Advanced},
    {"summermode", Group::Values, Advanced},
    {"outdoortemp", Group::Values, Standard},
    {"dampedoutdoortemp", Group::Values, Advanced},
    {"curflowtemp", Group::Values, Standard},
    {"rettemp", Group::Values, Advanced},
    {"syspress", Group::Values, Standard},
    {"curburnpow", Group::Values, Standard},
    {"hpcompon", Group::Values, Standard},
    {"hpactivity", Group::Values, Standard},
    {"hppower", Group::Values, Standard},
    {"hpcurrpower", Group::Values, Standard},
    {"hpcompspd", Group::Values, Advanced},
    {"hptc0", Group::Values, Advanced},
    {"hptc1", Group::Values, Advanced},
    {"hpbrinein", Group::Values, Advanced},
    {"hpbrineout", Group::Values, Advanced},
    {"auxheaterstatus", Group::Values, Advanced},
    {"nrgconstotal", Group::Values, Advanced},
    {"nrgsupptotal", Group::Values, Advanced},
    {"collectortemp", Group::Values, Standard},
    {"cylbottomtemp", Group::Values, Standard},
    {"solarpump", Group::Values, Standard},
    {"energytoday", Group::Values, Standard},
    {"energylasthour", Group::Values, Advanced},
    {"energytotal", Group::Values, Advanced},
    {"pumpworktime", Group::Values, Advanced},
    {"flowtemphc", Group::Values, Standard},
    {"flowsettemp", Group::Values, Advanced},
    {"valvestatus", Group::Values, Advanced},
    {"pumpstatus", Group::Values, Advanced},
    {"burnstarts", Group::Values, Advanced},
    {"burnworkmin", Group::Values, Advanced},
    {"nrgtotal", Group::Values, Advanced},
    {"servicecode", Group::Values, Standard},
    {"servicecodenumber", Group::Values, Standard},
    {"lastcode", Group::Values, Standard},
    {"errorcode", Group::Values, Standard},
    {"maintenancemessage", Group::Values, Standard},
};

template <size_t N>
bool oneOf(const char * key, const char * const (&names)[N]) {
    for (const char * name : names) {
        if (!strcmp(key, name)) {
            return true;
        }
    }
    return false;
}

bool startsWith(const char * text, const char * prefix) {
    return !strncmp(text, prefix, strlen(prefix));
}

bool isHotWater(const app::Item & item) {
    return startsWith(item.name, "dhw");
}

bool isFahrenheit(const app::Item & item) {
    return !strcmp(item.unit, "°F");
}

bool isTemperature(const app::Item & item) {
    return isFahrenheit(item) || !strcmp(item.unit, "°C");
}

bool isRoomTemperature(const app::Item & item) {
    constexpr const char * names[] = {"seltemp",   "comforttemp", "ecotemp",  "manualtemp",  "daytemp",      "daytemp2", "daytemp3",
                                      "daytemp4",  "nighttemp",   "heattemp", "holidaytemp", "tempautotemp", "cooltemp", "redthreshold"};
    return !isHotWater(item) && isTemperature(item) && oneOf(entityKey(item), names);
}

bool isHotWaterTemperature(const app::Item & item) {
    constexpr const char * names[] = {"seltemp", "seltemplow", "seltempsingle", "tempecoplus", "settemp", "settemplow", "maxtemp", "disinfectiontemp"};
    return isHotWater(item) && isTemperature(item) && oneOf(entityKey(item), names);
}

// Das Gateway zählt hier Minuten seit Mitternacht.
bool isClock(const app::Item & item) {
    constexpr const char * names[] = {"disinfecttime", "dailyheattime"};
    return oneOf(entityKey(item), names);
}

bool isDateRange(const char * key) {
    return startsWith(key, "holidays") || startsWith(key, "vacations");
}

bool isSchedule(const char * key) {
    return startsWith(key, "switchtime") || !strcmp(key, "circswitchtime");
}

/// Eigene Namen beim Warmwasser. EMS-ESP nennt den Zustand "charging" und den Schalter "charge" auf Deutsch,
/// Niederländisch und in weiteren Sprachen gleich ("Laden").
bool ownName(const app::Item & item, Text & out) {
    constexpr struct {
        const char * key;
        Text         text;
    } names[] = {{"charging", Text::WaterHeating},
                 {"onetime", Text::WaterOnce},
                 {"charge", Text::WaterExtra},
                 {"chargeduration", Text::WaterExtraTime}};
    if (isHotWater(item)) {
        for (const auto & name : names) {
            if (!strcmp(entityKey(item), name.key)) {
                out = name.text;
                return true;
            }
        }
    }
    return false;
}

float fromCelsius(const app::Item & item, float celsius) {
    return isFahrenheit(item) ? celsius * 1.8f + 32 : celsius;
}

} // namespace

const char * entityKey(const app::Item & item) {
    const char * dot = strchr(item.name, '.');
    return dot ? dot + 1 : item.name;
}

Rule classify(const app::Item & item) {
    const char * key = entityKey(item);
    if (isDateRange(key)) {
        return {Group::Operation, Standard};
    }
    // "control" und die Werte dazu gehören der Fernbedienungs-Seite, sie sichert und stellt den Ausgangswert zurück.
    const bool reserved = !strcmp(key, "control") || !strcmp(key, "remotetemp") || !strcmp(key, "remotehum");
    for (const NamedRule & rule : kRules) {
        if (!strcmp(rule.key, key)) {
            return {item.writable ? rule.group : Group::Values, rule.level};
        }
    }
    return {item.writable && !reserved ? Group::Other : Group::Values, Expert};
}

bool isVisible(const app::Item & item, uint8_t level) {
    if (item.type == core::EntityType::Command && item.optionCount == 0) {
        return false; // Das Gateway verrät nicht, welcher Wert erwartet wird.
    }
    if (classify(item).level > level) {
        return false;
    }
    // Ohne Wert ist eine Einstellung bei dieser Anlage meist ohne Funktion. Ausnahme: Urlaub, dort meldet zum
    // Beispiel der RC300 für "absent" nie einen Wert.
    const char * key = entityKey(item);
    return item.value[0] != '\0' || (item.writable && (level >= Expert || !strcmp(key, "absent") || isDateRange(key)));
}

Editor editorFor(const app::Item & item) {
    const char * key = entityKey(item);
    if (!item.writable || classify(item).group == Group::Values) {
        return Editor::None;
    }
    if (isDateRange(key)) {
        return Editor::DateRange;
    }
    if (isSchedule(key)) {
        return Editor::Schedule;
    }
    switch (item.type) {
    case core::EntityType::Number:
        return Editor::Number;
    case core::EntityType::Boolean:
        return Editor::Choice;
    case core::EntityType::Enum:
    case core::EntityType::Command:
        return item.optionCount ? Editor::Choice : Editor::None;
    default:
        return Editor::Text;
    }
}

bool offValue(const app::Item & item, float & out) {
    if (strcmp(entityKey(item), "tempautotemp") != 0 || !item.hasRange || item.min > 0) {
        return false;
    }
    out = item.min; // RC300: -1, RC35: 0
    return true;
}

Range rangeFor(const app::Item & item) {
    Range range{item.hasRange ? item.min : 0, item.hasRange ? item.max : 9999, 1};
    if (isRoomTemperature(item)) {
        range.low  = fmaxf(range.low, fromCelsius(item, 5));
        range.high = fminf(range.high, fromCelsius(item, 30));
        range.step = isFahrenheit(item) ? 1 : 0.5f;
    } else if (isHotWaterTemperature(item)) {
        range.low  = fmaxf(range.low, fromCelsius(item, 20));
        range.high = fminf(range.high, fromCelsius(item, 80));
    } else if (isClock(item)) {
        range.step = 15;
    }
    if (range.low > range.high) { // widersprüchliche Angaben, dann gilt das Gateway
        range.low  = item.min;
        range.high = item.max;
    }
    return range;
}

bool parseNumber(const char * text, float & out) {
    char *      end;
    const float value = strtof(text, &end);
    if (end == text || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

void formatNumber(float value, float step, const char * unit, char * out, size_t size) {
    const float rounded  = roundf(value * 10) / 10;
    const bool  decimals = fmodf(step, 1) != 0 || rounded != roundf(rounded);
    snprintf(out, size, decimals ? "%.1f" : "%.0f", static_cast<double>(rounded == 0 ? 0 : rounded)); // kein "-0"
    if (char * point = strchr(out, '.')) {
        *point = *tr(Text::DecimalPoint);
    }
    if (*unit) {
        const size_t length = strlen(out);
        snprintf(out + length, size - length, " %s", unit);
    }
}

void capitalize(char * text) {
    auto * bytes = reinterpret_cast<unsigned char *>(text);
    if (bytes[0] >= 'a' && bytes[0] <= 'z') {
        bytes[0] = static_cast<unsigned char>(bytes[0] - 0x20);
        return;
    }
    if (bytes[0] < 0xC3 || bytes[0] > 0xD1 || bytes[1] == '\0') {
        return;
    }
    unsigned code = (bytes[0] & 0x1Fu) << 6 | (bytes[1] & 0x3Fu);
    if ((code >= 0xE0 && code <= 0xFE && code != 0xF7) || (code >= 0x430 && code <= 0x44F)) { // ä, ö, é und Kyrillisch
        code -= 0x20;
    } else if (code == 0x131) { // ı
        text[0] = 'I';
        memmove(text + 1, text + 2, strlen(text + 2) + 1);
        return;
    } else if ((code >= 0x139 && code <= 0x148) || (code >= 0x179 && code <= 0x17E)) { // ľ, ň, ź, ż, ž: klein ist gerade
        code -= code % 2 == 0;
    } else if (code >= 0x100 && code <= 0x177) { // ą, č, ś, š: klein ist ungerade
        code -= code % 2;
    }
    bytes[0] = static_cast<unsigned char>(0xC0 | code >> 6);
    bytes[1] = static_cast<unsigned char>(0x80 | (code & 0x3F));
}

void formatLabel(const app::Item & item, char * out, size_t size) {
    Text own;
    if (ownName(item, own)) {
        snprintf(out, size, "%s", tr(own));
        return;
    }
    const char * text = item.label;
    if (strchr(item.name, '.')) { // Kreis steht als Kürzel davor: "HK2 ", "WWK ", "dhw "
        const char * space = strchr(text, ' ');
        if (space && space - text <= 8 && space[1] != '\0') {
            text = space + 1;
        }
    }
    snprintf(out, size, "%s", text);
    capitalize(out);
}

void formatValue(const app::Item & item, char * out, size_t size) {
    float number;
    float off;
    if (isDateRange(entityKey(item))) {
        Date from;
        Date to;
        if (parseDateRange(item.value, from, to)) {
            char first[12];
            char last[16];
            formatDate(from, tr(Text::FormatDateShort), first, sizeof(first));
            formatDate(to, tr(Text::FormatDateYear), last, sizeof(last));
            snprintf(out, size, tr(Text::Range), first, last);
        } else {
            snprintf(out, size, "%s", tr(Text::None));
        }
    } else if (editorFor(item) == Editor::Schedule) {
        out[0] = '\0'; // Der Text zeigt nur einen Tag, die Seite dahinter alle.
    } else if (item.value[0] == '\0') {
        snprintf(out, size, "%s", tr(Text::Unknown));
    } else if (item.type == core::EntityType::Boolean) {
        const bool on    = core::isOn(item.value);
        const bool state = isHotWater(item) && !strcmp(entityKey(item), "charging"); // läuft oder läuft nicht, kein Schalter
        snprintf(out, size, "%s", tr(state ? (on ? Text::Yes : Text::No) : (on ? Text::On : Text::Off)));
    } else if (item.type == core::EntityType::Number && parseNumber(item.value, number)) {
        if (offValue(item, off) && number <= off) {
            snprintf(out, size, "%s", tr(Text::Off));
        } else if (isClock(item)) {
            const int minutes = static_cast<int>(number);
            snprintf(out, size, tr(Text::FormatTime), static_cast<unsigned>(minutes / 60 % 100), static_cast<unsigned>(minutes % 60));
        } else {
            formatNumber(number, 1, item.unit, out, size);
        }
    } else {
        snprintf(out, size, "%s%s%s", item.value, *item.unit ? " " : "", item.unit);
        capitalize(out);
    }
}

} // namespace ui
