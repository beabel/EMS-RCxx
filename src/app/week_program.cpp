#include "app/week_program.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace app {
namespace {

constexpr const char * kLevels[] = {"off", "eco", "eco+", "comfort", "on", "T1", "T2", "T3", "T4"};
constexpr const char * kDayKeys[] = {"mo", "tu", "we", "th", "fr", "sa", "su"};

} // namespace

bool WeekProgram::next(uint8_t day, uint16_t minutes, uint8_t & daysAhead, Slot & out) const {
    for (uint8_t ahead = 0; ahead <= kDays; ahead++) {
        const Slot * best = nullptr;
        for (const Slot & slot : days[(day + ahead) % kDays]) {
            const bool later = slot.minutes != kEmpty && (ahead > 0 || slot.minutes > minutes);
            if (later && (!best || slot.minutes < best->minutes)) {
                best = &slot;
            }
        }
        if (best) {
            daysAhead = ahead;
            out       = *best;
            return true;
        }
    }
    return false;
}

bool WeekProgram::current(uint8_t day, uint16_t minutes, Slot & out) const {
    for (uint8_t back = 0; back <= kDays; back++) {
        const Slot * best = nullptr;
        for (const Slot & slot : days[(day + kDays - back % kDays) % kDays]) {
            const bool reached = slot.minutes != kEmpty && (back > 0 || slot.minutes <= minutes);
            if (reached && (!best || slot.minutes > best->minutes)) {
                best = &slot;
            }
        }
        if (best) {
            out = *best;
            return true;
        }
    }
    return false;
}

void programMode(const WeekProgram & program, const WeekProgram::Slot & slot, char * out, size_t size) {
    if (program.absolute) {
        snprintf(out, size, "%u.%u", slot.value / 2, slot.value % 2 * 5);
    } else {
        snprintf(out, size, "%s", slot.value < sizeof(kLevels) / sizeof(kLevels[0]) ? kLevels[slot.value] : "");
    }
}

void filterWeekProgram(JsonDocument & filter) {
    for (const char * name : {"rc300", "absolute", "times_only", "complete"}) {
        filter[name] = true;
    }
    filter["days"][0]["day"] = true;
    for (const char * name : {"no", "minutes", "mode"}) {
        filter["days"][0]["points"][0][name] = true;
    }
}

bool parseWeekProgram(JsonVariantConst json, WeekProgram & out) {
    out           = WeekProgram{};
    out.absolute  = json["absolute"] | false;
    out.timesOnly = json["times_only"] | false;
    out.editable  = out.timesOnly || (json["rc300"] | false);
    if (!(json["complete"] | false)) {
        return false;
    }
    uint8_t seen = 0;
    for (JsonVariantConst entry : json["days"].as<JsonArrayConst>()) {
        uint8_t day = 0;
        while (day < WeekProgram::kDays && strcmp(entry["day"] | "", kDayKeys[day]) != 0) {
            day++;
        }
        if (day == WeekProgram::kDays) {
            return false;
        }
        seen |= static_cast<uint8_t>(1u << day);
        for (JsonVariantConst point : entry["points"].as<JsonArrayConst>()) {
            const int    no      = point["no"] | -1;
            const int    minutes = point["minutes"] | -1;
            const char * mode    = point["mode"] | "";
            if (no < 0 || no >= WeekProgram::kSlots || minutes < 0 || minutes > 24 * 60) {
                return false;
            }
            WeekProgram::Slot & slot = out.days[day][no];
            slot.minutes             = static_cast<uint16_t>(minutes);
            if (out.absolute) {
                slot.value = static_cast<uint8_t>(strtof(mode, nullptr) * 2 + 0.5f);
                continue;
            }
            for (uint8_t level = 0; level < sizeof(kLevels) / sizeof(kLevels[0]); level++) {
                if (!strcmp(mode, kLevels[level])) {
                    slot.value = level;
                }
            }
            if (slot.value == WeekProgram::Other) {
                out.editable = false; // eine unbekannte Stufe ließe sich nicht zurückschreiben
            }
        }
    }
    return seen == 0x7F;
}

} // namespace app
