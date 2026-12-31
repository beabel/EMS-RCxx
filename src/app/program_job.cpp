#include <ArduinoJson.h>

#include <cstdio>
#include <cstring>

#include "EntityCatalog.h"
#include "app/program_service.h"

namespace app {

using core::ApiStatus;
using Lock = std::lock_guard<std::mutex>;

ProgramId ProgramId::at(uint8_t index) {
    if (index >= 16) {
        return {0, index == 17 ? Kind::Circulation : Kind::Main};
    }
    return {static_cast<uint8_t>(index / 2 + 1), index % 2 ? Kind::Second : Kind::Main};
}

bool programOf(const char * entity, ProgramId & out) {
    const char * name = strchr(entity, '.');
    if (!name) {
        return false;
    }
    name++;
    out = ProgramId{};
    if (!strncmp(entity, "dhw.", 4)) {
        out.kind = !strcmp(name, "circswitchtime") ? ProgramId::Kind::Circulation : ProgramId::Kind::Main;
        return out.kind == ProgramId::Kind::Circulation || !strcmp(name, "switchtime");
    }
    if (strncmp(entity, "hc", 2) != 0 || entity[2] < '1' || entity[2] > '8' || entity[3] != '.') {
        return false;
    }
    out.hc   = static_cast<uint8_t>(entity[2] - '0');
    out.kind = !strcmp(name, "switchtime2") ? ProgramId::Kind::Second : ProgramId::Kind::Main;
    return out.kind == ProgramId::Kind::Second || !strcmp(name, "switchtime") || !strcmp(name, "switchtime1");
}

uint32_t ProgramJob::available() {
    Lock lock(mutex_);
    wantScan_ = true;
    return available_;
}

bool ProgramJob::open(ProgramId id) {
    Lock lock(mutex_);
    if (state_.save == ProgramState::Save::Running) {
        return state_.id == id;
    }
    if (state_.id == id && state_.load == ProgramState::Load::Loading) {
        return true;
    }
    const uint32_t age   = now_ - loadedAt_;
    const bool     fresh = state_.id == id && state_.load == ProgramState::Load::Ready && age < (slow_ ? kFreshSlowMs : kFreshMs);
    if (!fresh) {
        const uint32_t revision = state_.revision;
        const uint32_t saves    = state_.saves;
        state_          = ProgramState{};
        state_.id       = id;
        state_.load     = ProgramState::Load::Loading;
        state_.revision = revision + 1;
        state_.saves    = saves;
        request_        = true;
    }
    return true;
}

ProgramState ProgramJob::state() {
    Lock lock(mutex_);
    return state_;
}

bool ProgramJob::points(ProgramPoints & out) {
    Lock lock(mutex_);
    if (state_.load != ProgramState::Load::Ready) {
        return false;
    }
    out = stored_;
    return true;
}

SaveResult ProgramJob::save(ProgramId id, const HeatPlan & plan) {
    Lock lock(mutex_);
    if (state_.save == ProgramState::Save::Running) {
        return SaveResult::Busy;
    }
    if (!(state_.id == id) || state_.load != ProgramState::Load::Ready) {
        return SaveResult::NotLoaded;
    }
    if (!stored_.editable) {
        return SaveResult::ReadOnly;
    }
    switch (pointsFromPlan(stored_, plan, target_)) {
    case PlanError::None:
        break;
    case PlanError::TooMany:
        return SaveResult::TooMany;
    default:
        return SaveResult::Invalid;
    }
    state_.done  = 0;
    state_.total = programChanges(stored_, target_, order_);
    state_.error = ApiStatus::Ok;
    if (state_.total == 0) {
        return SaveResult::Unchanged;
    }
    state_.save = ProgramState::Save::Running;
    return SaveResult::Started;
}

// --- Netzwerk-Task ---

void ProgramJob::reset() {
    Lock lock(mutex_);
    step_      = Step::Idle;
    request_   = false;
    available_ = 0;
    scanAt_    = now_;
    if (state_.save == ProgramState::Save::Running) {
        state_.save  = ProgramState::Save::Failed;
        state_.error = ApiStatus::TransportError;
        state_.saves++;
    }
    state_.load = ProgramState::Load::None;
    state_.revision++;
}

const char * ProgramJob::entity() const {
    if (id_.hc == 0) {
        return id_.kind == ProgramId::Kind::Circulation ? "circswitchtime" : "switchtime";
    }
    return id_.kind == ProgramId::Kind::Second ? "switchtime2" : first_ >> id_.index() & 1 ? "switchtime1" : "switchtime";
}

void ProgramJob::path(const char * command, char * out, size_t size) const {
    char circuit[8] = "dhw";
    if (id_.hc) {
        snprintf(circuit, sizeof(circuit), "hc%u", static_cast<unsigned>(id_.hc));
    }
    snprintf(out, size, "/api/thermostat/%s/%s", circuit, command);
}

bool ProgramJob::step(core::EmsEspRestClient & client, uint32_t now, bool & saved) {
    bool saving;
    bool scanning;
    {
        Lock           lock(mutex_);
        const uint32_t pause = now - ranAt_;
        now_                 = now;
        ranAt_               = now;
        saving               = state_.save == ProgramState::Save::Running;
        if (saving && pause > kStaleMs) { // nach langer Unterbrechung passt der Auftrag vielleicht nicht mehr
            state_.save  = ProgramState::Save::Failed;
            state_.load  = ProgramState::Load::None;
            state_.error = ApiStatus::TransportError;
            state_.saves++;
            return false;
        }
        if (request_) {
            request_ = false;
            id_      = state_.id;
            step_    = Step::Week;
            reading_ = ProgramPoints{};
            next_    = 0;
            tries_   = 0;
            waits_   = 0;
            at_      = now;
        }
        scanning = (wantScan_ || step_ != Step::Idle) && (available_ == 0 || wantScan_) && due(now, scanAt_);
        wantScan_ = false;
    }
    if (scanning) {
        scan(client, now);
        return true;
    }
    if (!due(now, at_)) {
        return false;
    }
    if (saving) {
        write(client, now, saved);
        return true;
    }
    if (step_ != Step::Idle) {
        load(client, now);
        return true;
    }
    return false;
}

/// Je nach Einstellung meldet das Gateway "off" in seiner Sprache oder die Nummer.
static bool circulationOff(JsonVariantConst water) {
    JsonVariantConst mode = water["circmode"];
    return mode.is<int>() ? mode.as<int>() == 0 : core::isOff(mode | "");
}

/// Welche Programme gibt es, und wie heißen sie?
void ProgramJob::scan(core::EmsEspRestClient & client, uint32_t now) {
    JsonDocument filter;
    JsonDocument doc;
    char         circuit[4] = "hc1";
    for (; circuit[2] <= '8'; circuit[2]++) {
        for (const char * name : {"switchtime", "switchtime1", "switchtime2"}) {
            filter[circuit][name] = true;
        }
    }
    filter["dhw"]["switchtime"]     = true;
    filter["dhw"]["circswitchtime"] = true;
    filter["dhw"]["circmode"]       = true;
    const ApiStatus status          = client.readJson("/api/thermostat/values", filter, doc);
    scanAt_                         = now + (status == ApiStatus::Ok ? kScanMs : 5 * kRetryMs);
    if (status != ApiStatus::Ok) {
        return;
    }
    uint32_t found = 0;
    uint32_t first = 0;
    for (uint8_t hc = 1; hc <= 8; hc++) {
        circuit[2] = static_cast<char>('0' + hc);
        if (!client.managesCircuit(hc)) {
            continue;
        }
        JsonObjectConst values = doc[static_cast<const char *>(circuit)];
        const uint8_t   index  = ProgramId{hc, ProgramId::Kind::Main}.index();
        const bool      plain  = values["switchtime"].is<const char *>();
        const bool      one    = values["switchtime1"].is<const char *>();
        found |= static_cast<uint32_t>(plain || one) << index;
        first |= static_cast<uint32_t>(one && !plain) << index;
        found |= static_cast<uint32_t>(values["switchtime2"].is<const char *>()) << (index + 1);
    }
    found |= static_cast<uint32_t>(doc["dhw"]["switchtime"].is<const char *>()) << 16;
    if (doc["dhw"]["circswitchtime"].is<const char *>() && !circulationOff(doc["dhw"])) {
        // Auch der Wärmeerzeuger kann die Pumpe abschalten. Fehlt seine Antwort, bleibt das Programm sichtbar.
        filter.clear();
        filter["dhw"]["circmode"] = true;
        const bool off            = client.readJson("/api/boiler/values", filter, doc) == ApiStatus::Ok && circulationOff(doc["dhw"]);
        found |= static_cast<uint32_t>(!off) << 17;
    }
    Lock lock(mutex_);
    available_ = found;
    first_     = first;
}

void ProgramJob::fail(ApiStatus status) {
    step_ = Step::Idle;
    Lock lock(mutex_);
    if (request_) {
        return; // inzwischen ist etwas anderes gefragt
    }
    state_.load  = ProgramState::Load::Failed;
    state_.error = status;
}

void ProgramJob::again(ApiStatus status, uint32_t now) {
    if (status == ApiStatus::TooManyWrites && waits_ < kMaxWaits) {
        waits_++;
        at_ = now + kPauseMs;
        return;
    }
    at_ = now + kRetryMs;
    if (++tries_ >= kMaxTries || status == ApiStatus::Blocked || status == ApiStatus::OutsideCircuit || status == ApiStatus::Unauthorized) {
        fail(status);
    }
}

void ProgramJob::finish(ProgramPoints & points, bool slow, uint32_t now) {
    step_ = Step::Idle;
    Lock lock(mutex_);
    if (request_) {
        return;
    }
    stored_          = points;
    slow_            = slow;
    loadedAt_        = now;
    state_.load      = ProgramState::Load::Ready;
    state_.revision++;
}

void ProgramJob::loadWeek(core::EmsEspRestClient & client, uint32_t now) {
    if (id_.kind == ProgramId::Kind::Second) { // die ganze Woche liefert das Gateway nur für neuere Regler
        step_ = Step::First;
        return;
    }
    char         text[56];
    JsonDocument filter;
    JsonDocument doc;
    path(id_.kind == ProgramId::Kind::Circulation ? "circswitchprogram" : "switchprogram", text, sizeof(text));
    filterWeekProgram(filter);
    const ApiStatus status = client.readJson(text, filter, doc);
    if (isMissing(status) || (status == ApiStatus::Ok && doc["days"].isNull())) {
        step_ = Step::First;
        return;
    }
    WeekProgram week;
    if (status == ApiStatus::Ok && parseWeekProgram(doc, week)) {
        ProgramPoints points = pointsFromWeek(week, id_.kind == ProgramId::Kind::Circulation);
        finish(points, false, now);
        return;
    }
    again(status == ApiStatus::Ok ? ApiStatus::NotFound : status, now); // nach einem Neustart kennt das Gateway noch nicht alle Tage
}

void ProgramJob::load(core::EmsEspRestClient & client, uint32_t now) {
    if (step_ == Step::Week) {
        loadWeek(client, now);
        return;
    }
    char      text[56];
    char      value[96];
    uint8_t   number = 0;
    ApiStatus status;
    if (step_ == Step::Select) {
        path(entity(), text, sizeof(text));
        formatProgramSelect(reading_.kind, next_, value, sizeof(value));
        status = client.writeText(text, value);
        if (status != ApiStatus::Ok) {
            again(status, now);
            return;
        }
        step_ = Step::Read;
        return;
    }
    char command[24];
    snprintf(command, sizeof(command), "%s/value", entity());
    path(command, text, sizeof(text));
    status = client.readText(text, value, sizeof(value));
    // Der Aufbau des Textes verrät die Art des Reglers.
    if (step_ == Step::First) {
        ProgramPoints probe;
        if (status == ApiStatus::Ok && parseProgramText(value, probe, number)) {
            reading_.kind = probe.kind;
            step_         = Step::Select;
            tries_        = 0;
        } else {
            again(status == ApiStatus::Ok ? ApiStatus::ParseError : status, now);
        }
        return;
    }
    ProgramPoints next = reading_;
    if (status != ApiStatus::Ok || !parseProgramText(value, next, number) || number != next_) {
        again(status == ApiStatus::Ok ? ApiStatus::NotFound : status, now); // der Regler hat noch nicht geantwortet
        return;
    }
    reading_            = next;
    tries_              = 0;
    waits_              = 0;
    const uint8_t total = reading_.kind == ProgramPoints::Kind::List ? ProgramPoints::kPoints : 7;
    next_++;
    if (next_ == total) {
        reading_.switches = reading_.kind == ProgramPoints::Kind::List || id_.kind == ProgramId::Kind::Circulation;
        reading_.editable = true;
        finish(reading_, true, now);
        return;
    }
    step_ = Step::Select;
    Lock lock(mutex_);
    if (!request_) {
        state_.done  = next_;
        state_.total = total;
    }
}

void ProgramJob::write(core::EmsEspRestClient & client, uint32_t now, bool & saved) {
    char    address[56];
    char    text[32];
    uint8_t slot;
    {
        Lock lock(mutex_);
        slot = order_[state_.done];
        formatProgramPoint(target_, slot, text, sizeof(text));
        id_ = state_.id;
    }
    path(entity(), address, sizeof(address));
    const ApiStatus status = client.writeText(address, text);
    Lock            lock(mutex_);
    if (status == ApiStatus::Ok) {
        waits_             = 0;
        saved              = true;
        loadedAt_          = now;
        stored_.points[slot] = target_.points[slot];
        if (++state_.done == state_.total) {
            state_.save = ProgramState::Save::Done;
            state_.revision++;
            state_.saves++;
        }
        return;
    }
    // Mehrere Tage sind viele Aufträge. Weist das Gateway sie ab, geht es nach einer Pause weiter.
    if (status == ApiStatus::TooManyWrites && waits_ < kMaxWaits) {
        waits_++;
        at_ = now + kPauseMs;
        return;
    }
    waits_       = 0;
    state_.save  = ProgramState::Save::Failed;
    state_.error = status;
    state_.saves++;
    if (state_.done || status == ApiStatus::TransportError) { // was im Regler steht, ist jetzt unklar
        state_.load = ProgramState::Load::None;
        state_.revision++;
    }
}

} // namespace app
