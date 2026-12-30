#include "web/program_api.h"

#include <string>

#include "ui/logic/view_rules.h"

namespace web {
namespace {

using app::DayPlan;
using app::HeatPeriod;
using app::HeatPlan;
using app::ProgramId;
using app::ProgramPoints;
using app::ProgramState;
using app::WeekProgram;

/// Kennung für die Weboberfläche: warum ein Programm nicht gelesen oder gespeichert wurde
const char * errorName(core::ApiStatus status) {
    switch (status) {
    case core::ApiStatus::Ok:
        return "";
    case core::ApiStatus::BlockedBySafetyGuard:
        return "testMode";
    case core::ApiStatus::TransportError:
        return "programNoAnswer";
    case core::ApiStatus::Unauthorized:
        return "programKey";
    case core::ApiStatus::TooManyWrites:
        return "programPause";
    default:
        return "programRejected";
    }
}

std::string levelText(const ProgramPoints & points, uint8_t level) {
    char text[12];
    app::levelName(points.absolute, level, text, sizeof(text));
    return text;
}

/// false, wenn es die Stufe hier nicht gibt
bool parseLevel(const ProgramPoints & points, JsonVariantConst json, uint8_t & out) {
    out = app::parseLevel(points.absolute, json | "");
    return points.absolute ? out >= 10 && out <= 60 : out < WeekProgram::Other; // 5 bis 30 °C
}

bool parseDay(const ProgramPoints & points, JsonVariantConst json, DayPlan & out) {
    JsonArrayConst periods = json["periods"];
    if (periods.isNull() || periods.size() > DayPlan::kMax || !parseLevel(points, json["rest"], out.rest)) {
        return false;
    }
    for (JsonVariantConst entry : periods) {
        HeatPeriod & period = out.periods[out.count++];
        period.start        = entry[0] | ProgramPoints::kEmpty; // zu große Zeiten lehnt pointsFromPlan() ab
        period.end          = entry[1] | ProgramPoints::kEmpty;
        if (!parseLevel(points, entry[2], period.level)) {
            return false;
        }
    }
    return true;
}

void writeProgram(const ProgramPoints & points, JsonObject out) {
    HeatPlan   plan;
    const bool fits = app::planFromPoints(points, plan);
    out["editable"] = points.editable && fits;
    out["step"]     = points.step();
    out["absolute"] = points.absolute;
    out["perDay"]   = points.kind == ProgramPoints::Kind::List ? +DayPlan::kMax : ProgramPoints::kSlots / 2;
    if (!fits) { // wechselt zu oft, um es darzustellen
        return;
    }
    uint8_t       choice[WeekProgram::Other];
    const uint8_t count  = app::programLevels(points, choice);
    JsonArray     levels = out["levels"].to<JsonArray>(); // kalt zuerst, leer bei Temperaturen und festen Stufen
    for (uint8_t i = 0; i < count; i++) {
        levels.add(levelText(points, choice[i]));
    }
    JsonArray days = out["days"].to<JsonArray>();
    for (const DayPlan & day : plan.days) {
        JsonObject entry  = days.add<JsonObject>();
        entry["rest"]     = levelText(points, day.rest);
        JsonArray periods = entry["periods"].to<JsonArray>();
        for (uint8_t i = 0; i < day.count; i++) {
            JsonArray period = periods.add<JsonArray>();
            period.add(day.periods[i].start);
            period.add(day.periods[i].end);
            period.add(levelText(points, day.periods[i].level));
        }
    }
}

bool hidden(ProgramId id, const app::Settings & settings) {
    if (id.hc) {
        return settings.hiddenCircuits >> (id.hc - 1) & 1;
    }
    return settings.hiddenParts & (id.kind == ProgramId::Kind::Circulation ? ui::PartCirculation : ui::PartHotWater);
}

} // namespace

void readPrograms(app::ProgramService * programs, const app::Settings & settings, JsonDocument & out) {
    static constexpr const char * kLoad[] = {"none", "loading", "ready", "failed"}; // wie ProgramState::Load
    static constexpr const char * kSave[] = {"none", "running", "done", "failed"};  // wie ProgramState::Save

    JsonArray list = out["programs"].to<JsonArray>();
    if (!programs) {
        return;
    }
    const uint32_t available = programs->available();
    for (uint8_t i = 0; i < ProgramId::kCount; i++) {
        if ((available >> i & 1) && !hidden(ProgramId::at(i), settings)) {
            list.add(i);
        }
    }
    const ProgramState state = programs->state();
    out["id"]                = state.id.index();
    out["load"]              = kLoad[static_cast<uint8_t>(state.load)];
    out["save"]              = kSave[static_cast<uint8_t>(state.save)];
    out["done"]              = state.done;
    out["total"]             = state.total;
    out["error"]             = errorName(state.error);
    out["revision"]          = state.revision;
    ProgramPoints points;
    if (programs->points(points)) {
        writeProgram(points, out["program"].to<JsonObject>());
    }
}

int openProgram(app::ProgramService * programs, const JsonDocument & in, const char *& error) {
    const uint8_t index = in["id"] | ProgramId::kCount;
    if (!programs || index >= ProgramId::kCount || !(programs->available() >> index & 1)) {
        error = "unknown";
        return 400;
    }
    if (!programs->open(ProgramId::at(index))) {
        error = "programBusy";
        return 409;
    }
    return 200;
}

int saveProgram(app::ProgramService * programs, const JsonDocument & in, const char *& error) {
    ProgramPoints points;
    HeatPlan      plan;
    DayPlan       day;
    const uint8_t index = in["id"] | ProgramId::kCount;
    const uint8_t days  = in["days"] | uint8_t{0};
    if (!programs || !programs->points(points) || programs->state().id.index() != index || programs->state().revision != (in["revision"] | 0u)) {
        error = "programChanged"; // inzwischen am Display geändert oder ein anderes geöffnet
        return 409;
    }
    error = "unknown";
    if (days == 0 || days > 0x7F || !app::planFromPoints(points, plan) || !parseDay(points, in["day"], day)) {
        return 400;
    }
    app::applyDay(plan, days, day);
    switch (programs->save(ProgramId::at(index), plan)) {
    case app::SaveResult::Started:
    case app::SaveResult::Unchanged:
        error = nullptr;
        return 200;
    case app::SaveResult::Busy:
        error = "programBusy";
        return 409;
    case app::SaveResult::NotLoaded:
        error = "programChanged";
        return 409;
    case app::SaveResult::TooMany:
        error = "programTooMany";
        return 400;
    case app::SaveResult::ReadOnly:
    case app::SaveResult::Invalid:
        break;
    }
    return 400;
}

} // namespace web
