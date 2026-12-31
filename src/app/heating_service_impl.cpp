#include "app/heating_service_impl.h"

#include "EntityCatalog.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace app {
namespace {

using core::ApiStatus;
using Lock = std::lock_guard<std::mutex>;

/// Ist der Zeitpunkt erreicht? Der Überlauf des Millisekundenzählers nach 49 Tagen stört nicht.
bool due(uint32_t now, uint32_t at) {
    return static_cast<int32_t>(now - at) >= 0;
}

/// Übernimmt nur Rechnername oder IP-Adresse mit Port. Ein Pfad in der Adresse käme an der Prüfung in SafetyGuard vorbei.
void copyHost(const char * text, char * out, size_t size) {
    out[0] = '\0';
    while (*text == ' ') {
        text++;
    }
    if (!strncmp(text, "http://", 7)) {
        text += 7;
    }
    size_t length = strlen(text);
    while (length && (text[length - 1] == '/' || text[length - 1] == ' ')) {
        length--;
    }
    for (size_t i = 0; i < length; i++) {
        if (!isalnum(static_cast<unsigned char>(text[i])) && !strchr(".-_:", text[i])) {
            return;
        }
    }
    if (length < size) {
        memcpy(out, text, length);
        out[length] = '\0';
    }
}

/// Lässt Leerzeichen und Zeilenumbrüche weg, die beim Einfügen des Schlüssels leicht mitkommen.
void copyKey(const char * text, char * out, size_t size) {
    size_t length = 0;
    for (; *text && length + 1 < size; text++) {
        if (*text > ' ' && *text < 0x7F) {
            out[length++] = *text;
        }
    }
    out[length] = '\0';
}

/// Je nach Einstellung meldet das Gateway Wahrheitswerte als true, 1 oder als "on" in seiner Sprache.
bool isOn(JsonVariantConst value) {
    if (value.is<bool>()) {
        return value.as<bool>();
    }
    if (value.is<float>()) {
        return value.as<float>() != 0;
    }
    return core::isOn(value | "");
}

void copyFault(JsonVariantConst value, char (&out)[sizeof(HomeValues::fault)]) {
    const char * text = value | "";
    if (strstr(text, "(0)")) { // Zusatzcode 0 heißt ebenfalls: keine Störung
        return;
    }
    for (const char * p = text; *p; p++) {
        if (isalnum(static_cast<unsigned char>(*p))) { // "" und "-" heißen: keine Störung
            snprintf(out, sizeof(out), "%s", text);
            return;
        }
    }
}

/// Heizkreis im Namen, z. B. 2 bei "hc2.seltemp", sonst 0
uint8_t circuitOf(const char * name) {
    return name[0] == 'h' && name[1] == 'c' && name[2] >= '1' && name[2] <= '9' && name[3] == '.' ? static_cast<uint8_t>(name[2] - '0') : 0;
}

/// Urlaub bietet das Display nicht an: Viele Regler nehmen ihn über das Gateway nicht oder nur ohne Rückmeldung an.
/// Läuft er am Regler, zeigt die Startseite trotzdem, dass das Programm ruht (HomeValues::vacation).
bool isHoliday(const char * name) {
    for (const char * word : {"holiday", "vacation", "vacreduce", "absent"}) {
        if (strstr(name, word)) {
            return true;
        }
    }
    return false;
}

struct ListTarget {
    ItemList &                     items;
    const core::EmsEspRestClient & client;
    const char *                   device;
    List                           list;
    size_t                         maxBytes;
    bool                           full;
    std::mutex &                   mutex;
    const ItemList *               shown; ///< vollständiger Stand derselben Liste, nullptr beim ersten Laden. Nur unter Sperre
};

} // namespace

// --- Aufrufe aus anderen Tasks ---

Link HeatingServiceImpl::link() {
    Lock lock(mutex_);
    return link_;
}

HomeValues HeatingServiceImpl::home() {
    Lock lock(mutex_);
    return mainCircuit_ && homes_[slot(mainCircuit_)].known ? homes_[slot(mainCircuit_)].values : common_;
}

HomeValues HeatingServiceImpl::circuit(uint8_t hc) {
    Lock lock(mutex_);
    if (hc == 0 || hc > core::kMaxHeatingCircuits || (kCircuits == 1 && hc != mainCircuit_)) {
        return common_;
    }
    return homes_[slot(hc)].known ? homes_[slot(hc)].values : common_;
}

PlantValues HeatingServiceImpl::plant() {
    Lock lock(mutex_);
    return plant_;
}

bool HeatingServiceImpl::system(core::SystemInfo & out) {
    Lock lock(mutex_);
    if (systemKnown_) {
        out = system_;
    }
    return systemKnown_;
}

core::CircuitAssignment HeatingServiceImpl::assignment(uint8_t hc) {
    Lock lock(mutex_);
    return hc >= 1 && hc <= core::kMaxHeatingCircuits ? assignments_[hc - 1] : core::CircuitAssignment::Unknown;
}

uint32_t HeatingServiceImpl::localTime() {
    const time_t utc = time(nullptr);
    if (utc < 1767225600) { // vor 2026: Die Uhr wurde noch nicht gestellt
        return 0;
    }
    struct tm local;
    localtime_r(&utc, &local);
    // Tage seit 1970 aus Jahr und Tag im Jahr
    const uint32_t year = static_cast<uint32_t>(local.tm_year) + 1899; // letztes volles Jahr
    const uint32_t days = (year - 1969) * 365 + year / 4 - year / 100 + year / 400 - 477 + static_cast<uint32_t>(local.tm_yday);
    return days * 86400 + static_cast<uint32_t>(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
}

bool HeatingServiceImpl::program(Program which, WeekProgram & out) {
    if (which == Program::Circuit) {
        uint8_t hc;
        {
            Lock lock(mutex_);
            hc = mainCircuit_;
        }
        return circuitProgram(hc, out);
    }
    const size_t index = which == Program::HotWater ? 0 : 1;
    Lock         lock(mutex_);
    if (programKnown_[index]) {
        out = programs_[index];
    }
    return programKnown_[index];
}

bool HeatingServiceImpl::circuitProgram(uint8_t hc, WeekProgram & out) {
    Lock lock(mutex_);
    if (hc == 0 || hc > core::kMaxHeatingCircuits || (kCircuits == 1 && hc != mainCircuit_) || !weekKnown_[slot(hc)]) {
        return false;
    }
    out = weeks_[slot(hc)];
    return true;
}

void HeatingServiceImpl::viewCircuit(uint8_t hc) {
    Lock lock(mutex_);
    view_ = hc <= core::kMaxHeatingCircuits ? hc : 0;
}

void HeatingServiceImpl::openList(List list) {
    ItemList old; // wird erst nach dem Entsperren freigegeben
    Lock     lock(mutex_);
    listRequest_++;
    if (list != list_ || list == List::None || (list == List::Circuit && view_ != opened_)) {
        items_.swap(old);
        revision_++;
        list_      = list;
        opened_    = view_;
        listState_ = list == List::None ? ListState::Empty : ListState::Loading;
    }
}

ListState HeatingServiceImpl::listState() {
    Lock lock(mutex_);
    return listState_;
}

uint32_t HeatingServiceImpl::listRevision() {
    Lock lock(mutex_);
    return revision_;
}

size_t HeatingServiceImpl::listSize() {
    Lock lock(mutex_);
    return items_.size();
}

bool HeatingServiceImpl::item(size_t index, Item & out) {
    Lock lock(mutex_);
    return items_.get(index, out);
}

bool HeatingServiceImpl::option(size_t index, uint8_t option, char * out, size_t size) {
    Lock lock(mutex_);
    return items_.option(index, option, out, size);
}

bool HeatingServiceImpl::order(const char * device, const char * name, const char * text, float value) {
    Lock lock(mutex_);
    if (writeState_ == WriteState::Pending) {
        return false;
    }
    if (link_ != Link::Online) { // nie später nachholen: Dann passt der Befehl vielleicht nicht mehr
        writeState_  = WriteState::Failed;
        writeResult_ = ApiStatus::TransportError;
        return true;
    }
    order_        = Order{};
    order_.isText = text != nullptr;
    order_.value  = value;
    if (strlen(device) >= sizeof(order_.device) || strlen(name) >= sizeof(order_.name) || (text && strlen(text) >= sizeof(order_.text))) {
        writeState_  = WriteState::Failed;
        writeResult_ = ApiStatus::InvalidArgument;
        return true;
    }
    strcpy(order_.device, device);
    strcpy(order_.name, name);
    strcpy(order_.text, text ? text : "");
    writeState_ = WriteState::Pending;
    return true;
}

bool HeatingServiceImpl::write(const char * device, const char * name, const char * text) {
    return order(device, name, text ? text : "", 0);
}

bool HeatingServiceImpl::write(const char * device, const char * name, float value) {
    return order(device, name, nullptr, value);
}

WriteState HeatingServiceImpl::writeState() {
    Lock lock(mutex_);
    return writeState_;
}

ApiStatus HeatingServiceImpl::writeResult() {
    Lock lock(mutex_);
    return writeResult_;
}

// --- Netzwerk-Task ---

bool HeatingServiceImpl::addJob(GatewayJob & job) {
    if (jobCount_ == kMaxJobs) {
        return false;
    }
    jobs_[jobCount_++] = &job;
    return true;
}

void HeatingServiceImpl::setLink(Link link) {
    Lock lock(mutex_);
    link_ = link;
    if (link != Link::Online) {
        clearHome(); // lieber nichts zeigen als einen alten Wert, der wie ein aktueller aussieht
        if (writeState_ == WriteState::Pending) {
            writeState_  = WriteState::Failed;
            writeResult_ = ApiStatus::TransportError;
        }
    }
}

void HeatingServiceImpl::lose(Link reason, uint32_t now) {
    setLink(reason);
    failures_  = 0;
    buildStep_ = 0;
    building_.clear();
    retryAt_ = now + retryMs_;
    retryMs_ = retryMs_ * 2 > kMaxRetryMs ? kMaxRetryMs : retryMs_ * 2;
}

/// Zählt Fehler beim Lesen. Ein einzelner Aussetzer trennt die Verbindung noch nicht.
bool HeatingServiceImpl::check(ApiStatus status, uint32_t now) {
    if (status == ApiStatus::Unauthorized) {
        lose(Link::Unauthorized, now);
        return false;
    }
    if (status == ApiStatus::TransportError || status == ApiStatus::ParseError) {
        if (++failures_ >= 2) {
            lose(Link::GatewayUnreachable, now);
        }
        return false;
    }
    failures_ = 0;
    return true;
}

/// Übernimmt geänderte Einstellungen. false, solange die Jobs im alten Heizkreis noch aufräumen.
bool HeatingServiceImpl::applySettings(uint32_t now, WifiPhase wifi) {
    if (reload_.exchange(false)) {
        next_ = store_.load();
        if (!changing_) {
            changingSince_ = now;
            jobAt_         = now;
        }
        changing_ = true;
    }
    if (!changing_) {
        return true;
    }

    char host[sizeof(host_)];
    char key[sizeof(key_)];
    copyHost(next_.gatewayHost, host, sizeof(host));
    copyKey(next_.gatewayKey, key, sizeof(key));
    const bool gatewayChanged = strcmp(host, host_) || strcmp(key, key_);
    const bool circuitChanged = next_.circuit != wantedCircuit_;

    if (started_ && host_[0] && (gatewayChanged || circuitChanged)) {
        if (!due(now, jobAt_)) {
            return false;
        }
        jobAt_        = now + kJobMs;
        bool released = true;
        for (size_t i = 0; i < jobCount_; i++) {
            released = (wifi == WifiPhase::Connected && jobs_[i]->release(client_, now)) && released;
        }
        if (!released && !(gatewayChanged && now - changingSince_ >= kReleaseMs)) {
            return false;
        }
    }

    changing_ = false;
    if (gatewayChanged || circuitChanged) {
        strcpy(host_, host);
        strcpy(key_, key);
        wantedCircuit_ = next_.circuit;
        buildStep_     = 0;
        building_.clear();
        programJob_.reset();
        for (TargetRange & range : ranges_) {
            range = TargetRange{};
        }

        ItemList old;
        Lock     lock(mutex_);
        items_.swap(old);
        revision_++;
        listState_ = list_ == List::None ? ListState::Empty : ListState::Loading;
        clearHome();
        for (size_t i = 0; i < 2; i++) {
            programKnown_[i] = false;
            programAt_[i]    = now;
        }
        for (size_t i = 0; i < kCircuits; i++) {
            weekKnown_[i] = false;
            weekAt_[i]    = now;
        }
        if (gatewayChanged) {
            systemKnown_       = false;
            plant_.hasHotWater = false;
            for (auto & assignment : assignments_) {
                assignment = core::CircuitAssignment::Unknown;
            }
        }
    }
    started_ = true;
    retryMs_ = kFirstRetryMs;
    retryAt_ = now;
    homeAt_  = now;
    listAt_  = now;
    if (gatewayChanged) {
        setLink(Link::WifiConnecting); // der bisherige Zustand gehört zum alten Gateway
    }
    if (wifi == WifiPhase::Connected && host_[0]) {
        connect(now); // auch ohne Änderung: So lässt sich die Verbindung prüfen
    }
    return true;
}

void HeatingServiceImpl::tick(uint32_t now, WifiPhase wifi) {
    if (wifi == WifiPhase::Connected && wifi_ != WifiPhase::Connected) {
        retryMs_ = kFirstRetryMs;
        retryAt_ = now;
    }
    wifi_              = wifi;
    const bool settled = applySettings(now, wifi);

    if (wifi != WifiPhase::Connected) {
        setLink(wifi == WifiPhase::NotConfigured ? Link::NotConfigured : wifi == WifiPhase::Connecting ? Link::WifiConnecting : Link::WifiFailed);
        return;
    }
    if (host_[0] == '\0') {
        setLink(Link::NotConfigured);
        return;
    }
    if (link() != Link::Online) {
        if (due(now, retryAt_)) {
            connect(now);
        }
        return;
    }

    // Je Durchlauf höchstens eine längere Arbeit. So kommt ein Auftrag auch während des Ladens einer Liste bald dran.
    if (writeState() == WriteState::Pending) {
        execute(now);
        return;
    }
    if (settled) {
        runJobs(now);
    }
    if (due(now, homeAt_)) {
        pollHome(now);
        return;
    }
    bool saved = false;
    if (settled && programJob_.step(client_, now, saved)) {
        if (saved) {
            programsWritten(now);
        }
        return;
    }
    if (rangeNext_ != 0) {
        readRange(now);
        return;
    }
    if (readProgram(now)) {
        return;
    }
    bool listDue;
    {
        Lock lock(mutex_);
        listDue = list_ != List::None && (buildStep_ != 0 || buildRequest_ != listRequest_ || due(now, listAt_));
    }
    if (listDue) {
        stepList(now);
    } else if (due(now, discoverAt_)) {
        connect(now);
    } else if (assignmentNext_ != 0) {
        readNextAssignment(now);
    }
}

void HeatingServiceImpl::runJobs(uint32_t now) {
    if (!due(now, jobAt_)) {
        return;
    }
    jobAt_ = now + kJobMs;
    for (size_t i = 0; i < jobCount_; i++) {
        jobs_[i]->run(client_, now);
    }
}

/// Liest die Anlage aus, beim Verbinden und danach regelmäßig, weil das Gateway Geräte auch später noch findet.
void HeatingServiceImpl::connect(uint32_t now) {
    const bool      wasOnline = link() == Link::Online;
    const ApiStatus status    = discoverSystem(client_, found_);
    if (status != ApiStatus::Ok) {
        if (status == ApiStatus::UnsupportedFirmware) {
            lose(Link::UnsupportedFirmware, now);
        } else if (status == ApiStatus::Unauthorized) {
            lose(Link::Unauthorized, now);
        } else if (!wasOnline) {
            lose(Link::GatewayUnreachable, now);
        } else {
            discoverAt_ = now + kHomeMs;
            check(ApiStatus::TransportError, now);
        }
        return;
    }
    failures_ = 0;
    retryMs_  = kFirstRetryMs;
    memcpy(timeServer_, found_.timeServer, sizeof(timeServer_));

    circuit_ = wantedCircuit_;
    if (circuit_ == 0) { // noch nichts gewählt: der einzige Heizkreis, auf großen Displays der erste
        uint8_t first = 0;
        uint8_t count = 0;
        for (uint8_t hc = core::kMaxHeatingCircuits; hc >= 1; hc--) {
            if (found_.hasHeatingCircuit(hc)) {
                first = hc;
                count++;
            }
        }
        circuit_ = count == 1 || !singleCircuit_ ? first : 0;
    }
    client_.assignCircuit(circuit_);

    rangeNext_      = 1;
    assignmentNext_ = 1;
    discoverAt_     = now + (found_.heatingCircuits ? kDiscoverMs : kMaxRetryMs);
    if (!wasOnline) {
        homeAt_ = now;
        listAt_ = now;
    }
    {
        Lock lock(mutex_);
        system_      = found_;
        mainCircuit_ = circuit_;
        systemKnown_ = true;
    }
    setLink(Link::Online);
}

void HeatingServiceImpl::readNextAssignment(uint32_t now) {
    while (assignmentNext_ <= core::kMaxHeatingCircuits && !found_.hasHeatingCircuit(assignmentNext_)) {
        assignmentNext_++;
    }
    if (assignmentNext_ > core::kMaxHeatingCircuits) {
        assignmentNext_ = 0;
        return;
    }
    core::CircuitAssignment result;
    const ApiStatus         status = readAssignment(client_, found_, assignmentNext_, result);
    if (check(status, now)) {
        Lock lock(mutex_);
        assignments_[assignmentNext_ - 1] = result;
    }
    assignmentNext_++; // bei einem Fehler holt es die nächste Erkennung nach
}

void HeatingServiceImpl::readRange(uint32_t now) {
    while (rangeNext_ <= core::kMaxHeatingCircuits && !managed(rangeNext_)) {
        rangeNext_++;
    }
    if (rangeNext_ > core::kMaxHeatingCircuits) {
        rangeNext_ = 0;
        return;
    }
    const uint8_t hc = rangeNext_++; // bei einem Fehler holt es die nächste Erkennung nach
    char       path[56];
    char       text[16];
    const auto read = [&](const char * attribute, const char * entity = "seltemp") {
        snprintf(path, sizeof(path), "/api/thermostat/hc%u/%s/%s", static_cast<unsigned>(hc), entity, attribute);
        const ApiStatus status = client_.readText(path, text, sizeof(text));
        if (status == ApiStatus::Ok) {
            failures_ = 0;
        } else {
            text[0] = '\0';
        }
        return isMissing(status) || check(status, now);
    };
    const auto number = [&text]() {
        char *      end;
        const float value = strtof(text, &end);
        return end == text ? NAN : value;
    };
    float min = NAN;
    float max = NAN;
    if (!read("min")) {
        return;
    }
    min = number();
    if (!read("max")) {
        return;
    }
    max = number();
    if (!read("writeable")) {
        return;
    }
    const bool writable = !strcmp(text, "true") || !strcmp(text, "1");
    if (!read("min", "tempautotemp")) {
        return;
    }
    // Nur RC300 und RC100 kennen -1 °C als "keine". Beim RC35 beginnt der Bereich bei 0, die Wirkung ist nicht belegt.
    const float  lowest = number();
    const bool   canEnd = found_.fahrenheit ? lowest >= 30 && lowest < 31 : lowest == -1;
    TargetRange & range = ranges_[slot(hc)];
    range               = {min, max, writable, canEnd ? lowest : NAN};

    Lock         lock(mutex_);
    HomeValues & home       = homes_[slot(hc)].values;
    home.roomTargetMin      = range.min;
    home.roomTargetMax      = range.max;
    home.roomTargetWritable = range.writable;
    home.endTemporary       = home.overridden ? range.endTemporary : NAN;
}

bool HeatingServiceImpl::managed(uint8_t hc) const {
    return hc != 0 && (hc == circuit_ || (kCircuits > 1 && found_.hasHeatingCircuit(hc) && client_.managesCircuit(hc)));
}

/// Nur unter Sperre aufrufen.
void HeatingServiceImpl::clearHome() {
    for (Home & home : homes_) {
        home = Home{};
    }
    const bool hotWater = plant_.hasHotWater; // gehört zur Anlage, nicht zu den Messwerten
    common_             = HomeValues{};
    plant_              = PlantValues{};
    plant_.hasHotWater  = hotWater;
}

/// Ergänzt "values" um das, was der Regler für einen Heizkreis meldet.
void HeatingServiceImpl::readCircuitValues(uint8_t hc, JsonObjectConst circuit, HomeValues & values) {
    const TargetRange & range = ranges_[slot(hc)];
    values.roomTargetMin      = range.min;
    values.roomTargetMax      = range.max;
    values.roomTargetWritable = range.writable;
    values.room               = circuit["currtemp"] | NAN;
    values.roomTarget         = circuit["seltemp"] | NAN;
    values.humidity           = circuit["airhumidity"] | NAN;

    JsonVariantConst mode = circuit["mode"];
    if (mode.is<const char *>()) {
        snprintf(values.mode, sizeof(values.mode), "%s", mode.as<const char *>());
    } else if (mode.is<int>()) { // Gateway ist auf Zahlen statt Texte eingestellt
        char         path[48];
        JsonDocument all;
        JsonDocument options;
        all.set(true);
        snprintf(path, sizeof(path), "/api/thermostat/hc%u/mode/enum", static_cast<unsigned>(hc));
        if (client_.readJson(path, all, options) == ApiStatus::Ok) {
            snprintf(values.mode, sizeof(values.mode), "%s", options[mode.as<int>()] | "");
        }
    }

    // Nur Regler mit "tempautotemp" kennen eine vorübergehende Temperatur. RC30 (Produkt 67) und ES73 (76) melden
    // den Wert zwar, EMS-ESP ändert bei ihnen aber die Tag- oder Nachttemperatur dauerhaft.
    const float temporary = circuit["tempautotemp"] | NAN;
    const bool  permanent = found_.master.productId == 67 || found_.master.productId == 76;
    values.untilNextPoint = !std::isnan(temporary) && !permanent && !strcmp(values.mode, "auto");
    const float lowest    = found_.fahrenheit ? 41 : 5;
    values.overridden     = values.untilNextPoint && temporary >= lowest; // sonst -1 oder 0
    // Der RC300 meldet als aktuelles Soll zeitweise 0, obwohl die vorübergehende Temperatur gilt.
    if (values.overridden && !(values.roomTarget >= lowest)) {
        values.roomTarget = temporary;
    }
    values.endTemporary = values.overridden ? range.endTemporary : NAN;
    values.vacation       = isOn(circuit["vacationmode"]);

    // Ruht der Kreis, melden die Regler 0 oder wenige Grad. Unter 15 °C kann kein Vorlauf einen Raum heizen.
    const float flow = circuit["targetflowtemp"] | NAN;
    if (!std::isnan(flow)) {
        values.circuitHeat = flow < (found_.fahrenheit ? 59 : 15) ? CircuitHeat::Idle : values.heating ? CircuitHeat::Heating : CircuitHeat::Waiting;
    }
}

void HeatingServiceImpl::pollHome(uint32_t now) {
    homeAt_ = now + kHomeMs;
    HomeValues common;

    JsonDocument filter;
    JsonDocument thermostat;
    JsonDocument doc;
    char         name[4];
    for (uint8_t hc = 1; hc <= core::kMaxHeatingCircuits; hc++) {
        if (!managed(hc)) {
            continue;
        }
        snprintf(name, sizeof(name), "hc%u", static_cast<unsigned>(hc % 10));
        for (const char * value : {"currtemp", "seltemp", "mode", "airhumidity", "tempautotemp", "vacationmode", "targetflowtemp"}) {
            filter[name][value] = true;
        }
    }
    filter["errorcode"]         = true;
    filter["dampedoutdoortemp"] = true;
    if (!singleCircuit_) {
        filter["dhw"]["mode"] = true;
    }

    const ApiStatus regulator = client_.readJson("/api/thermostat/values", filter, thermostat);
    if (regulator != ApiStatus::Ok && !isMissing(regulator)) {
        check(regulator, now);
        return;
    }
    if (regulator == ApiStatus::Ok) {
        common.outdoor = thermostat["dampedoutdoortemp"] | NAN;
        copyFault(thermostat["errorcode"], common.fault);
    }

    filter.clear();
    for (const char * value : {"heatingactive", "outdoortemp", "errorcode"}) {
        filter[value] = true;
    }
    for (const char * value : {"curtemp", "curtemp2", "charging", "onetime"}) {
        filter["dhw"][value] = true;
    }
    if (!singleCircuit_) {
        for (const char * value : {"curflowtemp", "syspress"}) {
            filter[value] = true;
        }
        for (const char * value : {"seltemp", "settemp"}) {
            filter["dhw"][value] = true;
        }
    }

    ApiStatus status = client_.readJson("/api/boiler/values", filter, doc);
    if (status != ApiStatus::Ok && !isMissing(status)) {
        check(status, now);
        return;
    }
    failures_ = 0;
    PlantValues plant;
    plant.hasHotWater = !thermostat["dhw"]["mode"].isNull();
    if (status == ApiStatus::Ok) {
        JsonObjectConst water = doc["dhw"];
        common.heating        = isOn(doc["heatingactive"]);
        common.outdoor        = doc["outdoortemp"] | common.outdoor; // der Messwert selbst statt des gedämpften
        common.hotWater       = water["curtemp"] | (water["curtemp2"] | NAN);
        if (common.fault[0] == '\0') {
            copyFault(doc["errorcode"], common.fault);
        }
        plant.hasHotWater    = plant.hasHotWater || water.size() != 0;
        plant.flow           = doc["curflowtemp"] | NAN;
        plant.pressure       = doc["syspress"] | NAN;
        plant.hotWaterTarget = water["seltemp"] | (water["settemp"] | NAN);
        plant.charging       = isOn(water["charging"]);
        plant.canHeatOnce    = !water["onetime"].isNull();
        plant.heatingOnce    = isOn(water["onetime"]);
    }
    if (!singleCircuit_ && found_.hasDevice("solar")) {
        filter.clear();
        for (const char * value : {"collectortemp", "energytoday", "solarpump"}) {
            filter[value] = true;
        }
        status = client_.readJson("/api/solar/values", filter, doc);
        if (status == ApiStatus::Ok) { // fehlt die Antwort, bleibt nur diese Kachel leer
            plant.collector  = doc["collectortemp"] | NAN;
            plant.solarToday = doc["energytoday"] | NAN;
            plant.solarPump  = isOn(doc["solarpump"]);
        } else if (!isMissing(status) && !check(status, now)) {
            return;
        }
    }

    {
        Lock lock(mutex_);
        common_ = common;
        plant_  = plant;
    }
    for (uint8_t hc = 1; hc <= core::kMaxHeatingCircuits; hc++) {
        if (!managed(hc)) {
            continue;
        }
        snprintf(name, sizeof(name), "hc%u", static_cast<unsigned>(hc % 10));
        HomeValues values = common;
        readCircuitValues(hc, thermostat[static_cast<const char *>(name)], values);
        Lock lock(mutex_);
        homes_[slot(hc)] = {values, true};
    }
}

/// Liest höchstens ein fälliges Wochenprogramm. false, wenn nichts zu tun war.
bool HeatingServiceImpl::readProgram(uint32_t now) {
    if (!found_.hasMasterThermostat()) {
        return false;
    }
    for (uint8_t hc = 1; hc <= core::kMaxHeatingCircuits; hc++) {
        const size_t i = slot(hc);
        if (managed(hc) && due(now, weekAt_[i])) {
            char circuit[8];
            snprintf(circuit, sizeof(circuit), "hc%u", static_cast<unsigned>(hc));
            readWeek(circuit, "switchprogram", weeks_[i], weekKnown_[i], weekAt_[i], now);
            return true;
        }
    }
    bool hotWater;
    {
        Lock lock(mutex_);
        hotWater = list_ == List::HotWater;
    }
    for (size_t i = 0; hotWater && i < 2; i++) {
        if (due(now, programAt_[i])) {
            readWeek("dhw", i == 0 ? "switchprogram" : "circswitchprogram", programs_[i], programKnown_[i], programAt_[i], now);
            return true;
        }
    }
    return false;
}

void HeatingServiceImpl::readWeek(const char * circuit, const char * command, WeekProgram & out, bool & known, uint32_t & at, uint32_t now) {
    char path[48];
    snprintf(path, sizeof(path), "/api/thermostat/%s/%s", circuit, command);
    JsonDocument filter;
    JsonDocument doc;
    filterWeekProgram(filter);
    const ApiStatus status = client_.readJson(path, filter, doc);
    at                     = now + (isMissing(status) ? kDiscoverMs : kMaxRetryMs);
    if (!isMissing(status) && !check(status, now)) {
        return;
    }
    WeekProgram read;
    const bool  valid = status == ApiStatus::Ok && parseWeekProgram(doc, read);
    if (valid) {
        at = now + kProgramMs;
    }
    Lock lock(mutex_);
    out   = read;
    known = valid;
}

/// Der Tagesverlauf auf der Startseite soll die Änderung bald zeigen.
void HeatingServiceImpl::programsWritten(uint32_t now) {
    for (uint32_t & at : programAt_) {
        at = now + kAfterWriteMs;
    }
    for (uint32_t & at : weekAt_) {
        at = now + kAfterWriteMs;
    }
}

void HeatingServiceImpl::execute(uint32_t now) {
    Order order;
    {
        Lock lock(mutex_);
        order = order_;
    }
    char      path[72];
    ApiStatus status = ApiStatus::InvalidArgument;
    if (changing_) { // Heizkreis oder Gateway wechseln gerade
        status = ApiStatus::OutsideCircuit;
    } else if (core::entityPath(order.device, order.name, path, sizeof(path))) {
        status = order.isText ? client_.writeText(path, order.text) : client_.writeNumber(path, order.value);
    }
    {
        Lock lock(mutex_);
        writeState_  = status == ApiStatus::Ok ? WriteState::Done : WriteState::Failed;
        writeResult_ = status;
    }
    if (status == ApiStatus::Ok || status == ApiStatus::TransportError) { // auch bei verlorener Antwort kann er gewirkt haben
        homeAt_ = now + kAfterWriteMs;
        listAt_ = now + kAfterWriteMs;
        if (strstr(order.name, "switchtime") || strstr(order.name, "prog")) {
            programsWritten(now);
        }
    }
    if (status == ApiStatus::TransportError) {
        check(status, now);
    }
}

/// Aus welchen Abfragen eine Liste besteht. false nach der letzten.
bool HeatingServiceImpl::listSource(List list, uint8_t step, Source & out) const {
    constexpr Source kHotWater[] = {{"boiler", "dhw"}, {"thermostat", "dhw"}, {"water", nullptr}};
    constexpr Source kInfo[]     = {{"boiler", nullptr},     {"thermostat", nullptr}, {"heatpump", nullptr},    {"heatsource", nullptr}, {"solar", nullptr},
                                    {"mixer", nullptr},      {"water", nullptr},      {"ventilation", nullptr}, {"pool", nullptr}};
    constexpr Source kGenerator[] = {{"boiler", nullptr}, {"heatpump", nullptr}, {"heatsource", nullptr}};
    constexpr Source kSystem[]    = {{"thermostat", nullptr}, {"mixer", nullptr}, {"water", nullptr}, {"ventilation", nullptr}, {"pool", nullptr}};
    const auto       pick        = [&](const Source * sources, size_t count) {
        for (size_t i = 0; i < count; i++) {
            if (found_.hasDevice(sources[i].device) && step-- == 0) {
                out = sources[i];
                return true;
            }
        }
        return false;
    };
    switch (list) {
    case List::Circuit:
        out = {"thermostat", buildCircuit_};
        return step == 0 && buildCircuit_[0] != '\0';
    case List::HotWater:
        return pick(kHotWater, sizeof(kHotWater) / sizeof(kHotWater[0]));
    case List::Info:
        return pick(kInfo, sizeof(kInfo) / sizeof(kInfo[0]));
    case List::Generator:
        return pick(kGenerator, sizeof(kGenerator) / sizeof(kGenerator[0]));
    case List::Solar:
        out = {"solar", nullptr};
        return step == 0 && found_.hasDevice("solar");
    case List::System:
        return pick(kSystem, sizeof(kSystem) / sizeof(kSystem[0]));
    case List::None:
        break;
    }
    return false;
}

/// Gehört die Entität schon ihrem Namen nach nicht in die Liste?
static bool isUnwanted(const ListTarget & target, const char * name) {
    const uint8_t hc = circuitOf(name);
    if (hc != 0 && !target.client.managesCircuit(hc)) {
        return true;
    }
    if (isHoliday(name)) {
        return true;
    }
    const bool hotWater = !strncmp(name, "dhw", 3);
    switch (target.list) {
    case List::Generator:
        return hotWater; // steht unter Warmwasser
    case List::System: // Heizkreise und Warmwasser haben eigene Listen
        return !strcmp(target.device, "thermostat") && (hc != 0 || hotWater);
    default:
        return false;
    }
}

void HeatingServiceImpl::onListEntity(const core::EntityInfo & entity, void * context) {
    auto & target = *static_cast<ListTarget *>(context);
    if (isUnwanted(target, entity.name) || (target.list == List::Info && (entity.writable || entity.value[0] == '\0'))) {
        return;
    }
    target.full = target.full || !target.items.add(target.device, entity, target.maxBytes);
}

/// Beim Auffrischen genügt der neue Wert. Bezeichnung, Grenzen und Auswahl einzeln nachzulesen wären bei Anlagen
/// mit mehreren Reglern Hunderte Anfragen in jeder Runde.
bool HeatingServiceImpl::onListKnown(const char * name, const char * value, void * context) {
    auto & target = *static_cast<ListTarget *>(context);
    if (isUnwanted(target, name)) {
        return true;
    }
    if (target.shown == nullptr) {
        return false;
    }
    Lock lock(target.mutex);
    target.full = target.full || !target.items.addUpdated(*target.shown, target.device, name, value, target.maxBytes);
    return true;
}

/// Liest eine Abfrage der offenen Liste. Der alte Stand bleibt sichtbar, bis der neue vollständig ist.
void HeatingServiceImpl::stepList(uint32_t now) {
    bool refresh;
    {
        Lock lock(mutex_);
        refresh = listState_ == ListState::Ready;
        if (buildStep_ == 0 || buildRequest_ != listRequest_) {
            buildRequest_ = listRequest_;
            buildList_    = list_;
            buildStep_    = 1;
            buildFull_    = false;
            building_.clear();
            const uint8_t hc = opened_ != 0 && client_.managesCircuit(opened_) ? opened_ : circuit_;
            buildCircuit_[0] = '\0';
            if (hc != 0) {
                snprintf(buildCircuit_, sizeof(buildCircuit_), "hc%u", static_cast<unsigned>(hc % 10));
            }
        }
    }
    Source source;
    if (!buildFull_ && listSource(buildList_, static_cast<uint8_t>(buildStep_ - 1), source)) {
        ListTarget      target{building_, client_, source.device, buildList_, kMaxListBytes, false, mutex_, refresh ? &items_ : nullptr};
        const ApiStatus status = source.circuit ? readCircuitEntities(client_, source.device, source.circuit, onListEntity, &target, onListKnown)
                                                : readEntities(client_, source.device, onListEntity, &target, onListKnown);
        buildFull_ = target.full;
        if (!isMissing(status) && !check(status, now)) {
            buildStep_ = 0; // von vorn, sobald die Verbindung wieder steht
            building_.clear();
            listAt_ = now + kFirstRetryMs;
            Lock lock(mutex_);
            if (listRequest_ == buildRequest_ && listState_ == ListState::Loading) {
                listState_ = ListState::Failed;
            }
            return;
        }
        buildStep_++;
        return;
    }

    buildStep_ = 0;
    listAt_    = now + kListMs;
    {
        Lock lock(mutex_);
        if (listRequest_ == buildRequest_) {
            if (buildFull_) { // eine unvollständige Liste nicht als vollständig zeigen
                listState_ = items_.size() ? ListState::Ready : ListState::Failed;
            } else {
                if (!building_.equals(items_)) {
                    items_.swap(building_);
                    revision_++;
                }
                listState_ = ListState::Ready;
            }
        }
    }
    building_.clear();
}

} // namespace app
