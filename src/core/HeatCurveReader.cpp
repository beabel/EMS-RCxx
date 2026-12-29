#include "HeatCurveReader.h"

#include <cstdlib>
#include <cstring>

#include "EntityCatalog.h"

namespace core {
namespace {

float parse(const char * text) {
    char *      end;
    const float value = strtof(text, &end);
    return end == text || *end != '\0' ? NAN : value;
}

float toCelsius(float value, bool fahrenheit) {
    return fahrenheit ? (value - 32.0f) / 1.8f : value;
}
float toKelvin(float difference, bool fahrenheit) {
    return fahrenheit ? difference / 1.8f : difference;
}

// Auswahltexte kommen in der Sprache des Gateways, verlässlich ist nur die Stelle in der Liste.
// Je nach Einstellung meldet das Gateway statt des Textes gleich diese Stelle.
int optionIndex(const EntityInfo & entity) {
    int index = 0;
    for (JsonVariantConst option : entity.options) {
        if (!strcmp(option | "", entity.value)) {
            return index;
        }
        index++;
    }
    const float number = parse(entity.value);
    return number >= 0 && number < static_cast<float>(index) ? static_cast<int>(number) : -1;
}

// Die Länge der Liste verrät die Reglerfamilie, siehe enum_controlmode* in locale_common.h von EMS-ESP.
CurveMode parseMode(const EntityInfo & entity) {
    const int index = optionIndex(entity);
    if (index < 0) {
        return CurveMode::Unknown;
    }
    switch (entity.options.size()) {
    case 2: // RC30, RC35: außen, Raum
        return index == 0 ? CurveMode::Weather : CurveMode::Room;
    case 4: // Junkers: aus oder die Art der Mischung. Die Regelungsart meldet EMS-ESP dort nicht.
        return index == 0 ? CurveMode::Off : CurveMode::Unknown;
    case 5: // RC100, CR120
    case 6: // RC300, RC310, BC400, UI800
        return index <= 1 ? CurveMode::Weather : index == 3 ? CurveMode::Room : CurveMode::Other;
    default:
        return CurveMode::Unknown;
    }
}

struct Target {
    HeatCurveReading & out;
    bool               fahrenheit;
    bool               heatingOff;
};

void onEntity(const EntityInfo & e, void * context) {
    Target &           target = *static_cast<Target *>(context);
    HeatCurveReading & out    = target.out;
    const bool         f      = target.fahrenheit;
    const float        value  = parse(e.value);
    const char *       dot    = strchr(e.name, '.'); // "hc2.designtemp"
    const char *       key    = dot ? dot + 1 : e.name;
    const auto         is     = [key](const char * name) { return !strcmp(key, name); };

    if (is("designtemp")) {
        out.design    = toCelsius(value, f);
        out.designMin = e.hasRange ? toCelsius(e.min, f) : NAN;
        out.designMax = e.hasRange ? toCelsius(e.max, f) : NAN;
    } else if (is("offsettemp")) {
        out.offset    = toKelvin(value, f);
        out.offsetMin = e.hasRange ? toKelvin(e.min, f) : NAN;
        out.offsetMax = e.hasRange ? toKelvin(e.max, f) : NAN;
    } else if (is("minflowtemp")) {
        out.minFlow = toCelsius(value, f);
    } else if (is("maxflowtemp")) {
        out.maxFlow = toCelsius(value, f);
    } else if (is("targetflowtemp")) {
        out.flowTarget = toCelsius(value, f);
    } else if (is("seltemp")) {
        out.roomTarget = toCelsius(value, f);
    } else if (is("currtemp")) {
        out.room = toCelsius(value, f);
    } else if (is("curroominfl")) {
        out.roomControl = toKelvin(value, f);
    } else if (is("boost")) {
        out.boost = value == 1 || !strcmp(e.value, "true") || !strcmp(e.value, "on") || !strcmp(e.value, "ON");
    } else if (is("controlmode")) {
        out.mode = parseMode(e);
    } else if (is("heatingtype")) { // "aus" steht überall vorn, Fußboden an 4. Stelle, bei Junkers an 5.
        const int index   = optionIndex(e);
        target.heatingOff = index == 0;
        out.floor         = index >= 3 && index == static_cast<int>(e.options.size()) - 1;
    }
}

bool isNotNeeded(const char * name, const char *, void *) {
    const char * dot = strchr(name, '.');
    for (const char * needed : {"designtemp", "offsettemp", "minflowtemp", "maxflowtemp", "targetflowtemp", "seltemp", "currtemp", "curroominfl", "boost", "controlmode", "heatingtype"}) {
        if (dot && !strcmp(dot + 1, needed)) {
            return false;
        }
    }
    return true;
}

} // namespace

ApiStatus readHeatCurve(EmsEspRestClient & client, uint8_t hc, bool fahrenheit, HeatCurveReading & out) {
    out = HeatCurveReading{};
    if (hc < 1 || hc > 8) {
        return ApiStatus::InvalidArgument;
    }
    char circuit[4] = "hc1";
    circuit[2]      = static_cast<char>('0' + hc);
    Target    target{out, fahrenheit, false};
    ApiStatus status = readCircuitEntities(client, "thermostat", circuit, onEntity, &target, isNotNeeded);
    if (status != ApiStatus::Ok) {
        return status;
    }
    if (target.heatingOff) {
        out.mode = CurveMode::Off;
    }

    for (const char * source : {"/api/thermostat/dampedoutdoortemp/value", "/api/boiler/outdoortemp/value"}) {
        char text[16];
        status = client.readText(source, text, sizeof(text));
        if (status == ApiStatus::Ok) {
            out.outdoor = toCelsius(parse(text), fahrenheit);
            if (!std::isnan(out.outdoor)) {
                break;
            }
        } else if (status != ApiStatus::NotFound) {
            return status;
        }
    }
    if (out.mode == CurveMode::Room) {
        char text[16];
        status = client.readText("/api/thermostat/minexttemp/value", text, sizeof(text));
        if (status == ApiStatus::Ok) {
            out.minOutdoor = toCelsius(parse(text), fahrenheit);
        } else if (status != ApiStatus::NotFound) {
            return status;
        }
    }
    return ApiStatus::Ok; // ohne Außentemperatur bleibt outdoor NAN, dann ruht das Lernen
}

} // namespace core
