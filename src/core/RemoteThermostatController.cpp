#include "RemoteThermostatController.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace core {
namespace {

// Welche Raumgeräte ein Hauptthermostat annimmt. Die Zeile wird nicht über Namen oder Produkt-ID bestimmt
// (BC400 und UI800 melden sich teils gleich), sondern über die Auswahlliste, die das Gateway für "control" liefert.
struct Family {
    const char *  marker; ///< Option, die nur in dieser Auswahlliste vorkommt
    RemoteProfile profiles[RemoteOptions::kMax];
};

// Der erste passende Eintrag ist der Vorschlag. RC200 steht vor RC100: Mit einem simulierten RC100 meldete ein
// RC300 nach vier Minuten A11(3113), mit RC200 nicht. Dafür schränkt der Regler bei einem RC200 seine eigenen
// Einstellungen für den Heizkreis ein. FB100 und TC100 fehlen absichtlich:
// Bei FB100 sendet EMS-ESP trotzdem als FB10, TC100 simuliert es gar nicht.
constexpr Family kFamilies[] = {
    {"RC20", {{"RC20", false}}},                                                            // RC30, RC35
    {"RC310", {{"RC100H", true}, {"RC200", false, true}, {"RC100", false}}},                   // RC100, RC200, RC300, RC310
    {"RC120RF", {{"RC100H", true}, {"RC120RF", true}, {"RC220", true}, {"RC100", false}}},  // BC400
    {"CR10H", {{"CR10H", true}, {"CR20RF", true}, {"RT800", true}, {"CR10", false}}},       // UI800
    {"FB10", {{"FB10", false}}},                                                            // Junkers/Bosch FW
};

bool contains(JsonArrayConst options, const char * name) {
    for (JsonVariantConst option : options) {
        if (!strcmp(option | "", name)) {
            return true;
        }
    }
    return false;
}

} // namespace

void RemoteThermostatController::path(char (&out)[48], const char * entity) const {
    snprintf(out, sizeof(out), "/api/thermostat/hc%u/%s", static_cast<unsigned>(session_.hc), entity);
}

RemoteOptions RemoteThermostatController::options(uint8_t hc, uint32_t now) {
    RemoteOptions out;
    const auto    fail = [&out](RemoteResult result) {
        out.result = result;
        return out;
    };

    if (!client_.managesCircuit(hc)) {
        return fail(RemoteResult::CircuitNotAssigned);
    }
    if (!sensors_.hasTemperature(now)) {
        return fail(RemoteResult::NoSensor);
    }

    SystemInfo system;
    ApiStatus  status = discoverSystem(client_, system);
    if (status != ApiStatus::Ok) {
        return fail(status == ApiStatus::UnsupportedFirmware ? RemoteResult::UnsupportedFirmware : RemoteResult::GatewayError);
    }
    out.fahrenheit = system.fahrenheit;
    if (!system.hasMasterThermostat()) {
        return fail(RemoteResult::NoMasterThermostat);
    }
    if (!system.writable) {
        return fail(RemoteResult::GatewayReadOnly);
    }
    if (!system.hasHeatingCircuit(hc)) {
        return fail(RemoteResult::CircuitMissing);
    }
    if (hc > kMaxCircuit) {
        return fail(RemoteResult::CircuitNotSupported);
    }
    if (system.hasCertainRemote(hc)) {
        return fail(RemoteResult::CircuitOccupied);
    }

    // Liefert schon jemand anderes eine Raumtemperatur, etwa eine Hausautomation? Unter 0 °C bedeutet frei.
    char url[56];
    char text[16];
    snprintf(url, sizeof(url), "/api/thermostat/hc%u/remotetemp/value", static_cast<unsigned>(hc));
    status = client_.readText(url, text, sizeof(text));
    if (status != ApiStatus::Ok && status != ApiStatus::NotFound) {
        return fail(RemoteResult::GatewayError);
    }
    out.otherSourceUnknown = status == ApiStatus::NotFound;
    if (out.otherSourceUnknown && system.hasPhysicalRemote(hc)) { // ob dort noch jemand sendet, ist nicht zu erkennen
        return fail(RemoteResult::CircuitOccupied);
    }
    if (status == ApiStatus::Ok && strtof(text, nullptr) >= (system.fahrenheit ? 32.0f : 0.0f)) {
        return fail(RemoteResult::CircuitOccupied);
    }

    JsonDocument filter;
    JsonDocument choices;
    filter.set(true);
    snprintf(url, sizeof(url), "/api/thermostat/hc%u/control/enum", static_cast<unsigned>(hc));
    status = client_.readJson(url, filter, choices);
    if (status != ApiStatus::Ok) {
        return fail(status == ApiStatus::NotFound ? RemoteResult::UnsupportedMaster : RemoteResult::GatewayError);
    }

    const JsonArrayConst list = choices.as<JsonArrayConst>();
    uint32_t bit = 1; // je Eintrag in kFamilies ein Bit in refused_
    for (const Family & family : kFamilies) {
        if (!contains(list, family.marker)) {
            bit <<= RemoteOptions::kMax;
            continue;
        }
        // Ein RC100H gehört zu Heizkreisen, die kühlen. Ein RC300 ohne Kühlung stellt ihn nach wenigen Sekunden zurück.
        bool humidity = sensors_.hasHumidity(now);
        if (humidity && !strcmp(family.marker, "RC310") && !coolingEnabled(hc, humidity)) {
            return fail(RemoteResult::GatewayError);
        }
        // Was der Hauptregler schon abgelehnt hat, fehlt ebenfalls, außer es bliebe sonst nichts übrig.
        for (const bool all : {false, true}) {
            for (uint8_t i = 0; i < RemoteOptions::kMax; i++) {
                const RemoteProfile & profile = family.profiles[i];
                if ((all || (refused_ & bit << i) == 0) && profile.name != nullptr && (humidity || !profile.humidity) && contains(list, profile.name)) {
                    out.profiles[out.count++] = &profile;
                }
            }
            if (out.count > 0) {
                break;
            }
        }
        break;
    }
    if (out.count == 0) {
        return fail(RemoteResult::UnsupportedMaster);
    }

    if (readAssignment(client_, system, hc, out.assignment) != ApiStatus::Ok) {
        return fail(RemoteResult::GatewayError);
    }
    out.result = out.assignment == CircuitAssignment::Free ? RemoteResult::Ok : RemoteResult::ConfirmationRequired;
    return out;
}

RemoteResult RemoteThermostatController::start(uint8_t hc, const char * profile, uint32_t now, bool confirmed) {
    if (state_ != State::Off) {
        return RemoteResult::AlreadyRunning;
    }
    suspect_ = renewed_ = false;
    ended_              = RemoteResult::Ok;
    const RemoteOptions available = options(hc, now);
    if (available.result != RemoteResult::Ok && !(confirmed && available.result == RemoteResult::ConfirmationRequired)) {
        return available.result;
    }
    const RemoteProfile * chosen = nullptr;
    for (uint8_t i = 0; i < available.count; i++) {
        if (profile != nullptr && !strcmp(available.profiles[i]->name, profile)) {
            chosen = available.profiles[i];
        }
    }
    if (chosen == nullptr) {
        return RemoteResult::ProfileNotAvailable;
    }

    session_            = RemoteSession{};
    session_.hc         = hc;
    session_.humidity   = chosen->humidity;
    session_.fahrenheit = available.fahrenheit;
    snprintf(session_.profile, sizeof(session_.profile), "%s", chosen->name);

    // Ohne gesicherten Ausgangswert wird nichts geschrieben. Er kommt vor dem ersten Schreiben in den
    // dauerhaften Speicher, damit auch ein Stromausfall mitten im Start rückgängig gemacht werden kann.
    char url[48];
    path(url, "control/value");
    if (client_.readText(url, session_.previousControl, sizeof(session_.previousControl)) != ApiStatus::Ok
        || session_.previousControl[0] == '\0' || !store_.save(session_)) {
        session_ = RemoteSession{};
        return RemoteResult::GatewayError;
    }

    path(url, "control");
    const ApiStatus status = client_.writeText(url, chosen->name);
    if (status != ApiStatus::Ok && status != ApiStatus::TransportError) { // sicher abgelehnt, nichts zurückzunehmen
        store_.clear();
        session_ = RemoteSession{};
        return status == ApiStatus::BlockedBySafetyGuard ? RemoteResult::BlockedBySafetyGuard : RemoteResult::GatewayError;
    }
    accepted_  = false;
    startedAt_ = now;
    // Nach einem Netzwerkfehler kann der Befehl trotzdem angekommen sein, deshalb auch dann zurücknehmen.
    if (status != ApiStatus::Ok || sendReading(now) != ApiStatus::Ok) {
        stop(now);
        return RemoteResult::GatewayError;
    }
    state_     = State::Active;
    lastTryAt_ = now;
    waitMs_    = kRetryIntervalMs;
    return RemoteResult::Ok;
}

void RemoteThermostatController::resume(const RemoteSession & session, uint32_t now) {
    if (state_ != State::Off || session.hc < 1 || session.hc > kMaxCircuit) {
        return;
    }
    session_   = session;
    accepted_  = true;
    state_     = State::Active;
    lastTryAt_ = now;
    waitMs_    = kRetryIntervalMs; // gibt dem Sensor Zeit für die erste Messung
}

void RemoteThermostatController::stop(uint32_t now) {
    if (session_.hc != 0) {
        tryStop(now);
    }
}

void RemoteThermostatController::tick(uint32_t now) {
    if (state_ == State::Off || now - lastTryAt_ < waitMs_) {
        return;
    }
    // Ohne aktuellen Messwert sauber beenden, statt die Heizung nach einem alten Wert regeln zu lassen
    if (state_ == State::Stopping || !sensors_.hasTemperature(now)) {
        if (state_ == State::Active) {
            ended_ = RemoteResult::NoSensor;
        }
        tryStop(now);
        return;
    }
    lastTryAt_ = now;
    // Der Hauptregler benutzt die Temperatur nur, solange "control" passt. Eine einzelne Abweichung kann ein alter Lesewert sein.
    char control[32];
    if (controlChanged(control, sizeof(control))) {
        waitMs_ = kRetryIntervalMs;
        if (!suspect_) {
            suspect_ = true;
        } else if (accepted_ && !renewed_) { // etwa nach einem Neustart des Reglers: einmal neu setzen, die nächste Prüfung entscheidet
            char url[48];
            path(url, "control");
            renewed_   = client_.writeText(url, session_.profile) == ApiStatus::Ok;
            renewedAt_ = now;
        } else {
            ended_ = accepted_ ? RemoteResult::Replaced : RemoteResult::NotAccepted;
            if (!accepted_) {
                refuse(session_.profile);
            }
            tryStop(now);
        }
        return;
    }
    if (renewed_ && now - renewedAt_ >= kRenewedMs) {
        renewed_ = false;
    }
    suspect_ = false;
    if (!accepted_) { // nach dem Start öfter prüfen
        accepted_ = now - startedAt_ >= kAcceptMs;
        if (now - sentAt_ < kSendIntervalMs) {
            if (accepted_) {
                sendHumidity(now);
            }
            waitMs_ = kRetryIntervalMs;
            return;
        }
    }
    // Seit dem letzten Senden nichts Neues gemessen: nicht so tun, als wäre der alte Wert aktuell
    if (sensors_.temperatureAge(now) >= kSendIntervalMs) {
        waitMs_ = kRetryIntervalMs;
        return;
    }
    waitMs_ = sendReading(now) == ApiStatus::Ok && accepted_ ? kSendIntervalMs : kRetryIntervalMs;
}

bool RemoteThermostatController::controlChanged(char * control, size_t size) {
    char url[48];
    path(url, "control/value");
    if (client_.readText(url, control, size) != ApiStatus::Ok || control[0] == '\0') {
        return false;
    }
    if (control[0] < '0' || control[0] > '9') {
        return strcmp(control, session_.profile) != 0;
    }
    JsonDocument all; // Gateway ist auf Zahlen statt Texte eingestellt
    JsonDocument choices;
    all.set(true);
    path(url, "control/enum");
    if (client_.readJson(url, all, choices) != ApiStatus::Ok) {
        return false;
    }
    const char * name = choices[atoi(control)] | "";
    return *name && strcmp(name, session_.profile) != 0;
}

// "hpmode" kommt aus demselben Telegramm wie "control": 0 = nur heizen, sonst mit Kühlung. Die Texte hängen von der Gateway-Sprache ab.
bool RemoteThermostatController::coolingEnabled(uint8_t hc, bool & cooling) {
    char url[48];
    char mode[32];
    cooling = false;
    snprintf(url, sizeof(url), "/api/thermostat/hc%u/hpmode/value", static_cast<unsigned>(hc));
    ApiStatus status = client_.readText(url, mode, sizeof(mode));
    if (status != ApiStatus::Ok || mode[0] == '\0') { // ohne den Wert kennt der Regler keine Kühlung
        return status == ApiStatus::Ok || status == ApiStatus::NotFound;
    }
    if (mode[0] >= '0' && mode[0] <= '9') {
        cooling = atoi(mode) > 0;
        return true;
    }
    JsonDocument all;
    JsonDocument choices;
    all.set(true);
    snprintf(url, sizeof(url), "/api/thermostat/hc%u/hpmode/enum", static_cast<unsigned>(hc));
    status  = client_.readJson(url, all, choices);
    cooling = status == ApiStatus::Ok && strcmp(choices[0] | "", mode) != 0;
    return status == ApiStatus::Ok || status == ApiStatus::NotFound;
}

void RemoteThermostatController::refuse(const char * name) {
    uint32_t bit = 1;
    for (const Family & family : kFamilies) {
        for (const RemoteProfile & profile : family.profiles) {
            if (profile.name != nullptr && !strcmp(profile.name, name)) {
                refused_ |= bit;
            }
            bit <<= 1;
        }
    }
}

ApiStatus RemoteThermostatController::sendReading(uint32_t now) {
    char                url[48];
    const SensorReading reading     = sensors_.current(now);
    float               temperature = reading.temperature;
    if (std::isnan(temperature)) { // zwischen Prüfung und Senden abgelaufen oder Sensor umgestellt
        return ApiStatus::InvalidArgument;
    }
    if (session_.fahrenheit) {
        temperature = temperature * 1.8f + 32.0f;
    }
    path(url, "remotetemp");
    const ApiStatus status = client_.writeNumber(url, temperature);
    if (status != ApiStatus::Ok) {
        return status;
    }
    sentAt_ = now;
    return sendHumidity(now);
}

// Die Feuchte gehört hinter die Temperatur: EMS-ESP legt das Raumgerät erst mit remotetemp an. Sie geht außerdem erst hinaus,
// wenn der Hauptregler das Raumgerät behalten hat: Fällt er auf ein Gerät ohne Feuchte zurück, wird EMS-ESP sie beim Beenden
// nicht mehr los. Das simulierte Gerät bestätigt dann keine Abfrage mehr, und der Regler meldet, dass es fehlt.
ApiStatus RemoteThermostatController::sendHumidity(uint32_t now) {
    if (!session_.humidity || !accepted_) {
        return ApiStatus::Ok;
    }
    char        url[48];
    const float humidity = sensors_.current(now).humidity;
    path(url, "remotehum");
    return client_.writeNumber(url, std::isnan(humidity) ? -1.0f : std::round(humidity)); // -1 = kein Wert
}

void RemoteThermostatController::tryStop(uint32_t now) {
    state_     = State::Stopping;
    lastTryAt_ = now;
    waitMs_    = kRetryIntervalMs;

    char       url[48];
    char       foreign[sizeof(session_.previousControl)] = {};
    const bool changed = accepted_ && controlChanged(foreign, sizeof(foreign));
    if (changed && session_.humidity) { // nur mit dem eigenen Raumgerät nimmt EMS-ESP die Feuchte zurück, siehe sendHumidity()
        path(url, "control");
        if (client_.writeText(url, session_.profile) != ApiStatus::Ok) {
            return;
        }
        snprintf(session_.previousControl, sizeof(session_.previousControl), "%s", foreign); // fremde Einstellung stehen lassen
        store_.save(session_);
    }
    if (session_.humidity && accepted_) {
        path(url, "remotehum");
        const ApiStatus status = client_.writeNumber(url, -1);
        if (status == ApiStatus::TransportError) {
            return;
        }
    }
    path(url, "remotetemp");
    if (client_.writeNumber(url, -1) != ApiStatus::Ok) {
        return;
    }
    path(url, "control");
    if ((!changed || session_.humidity) && client_.writeText(url, session_.previousControl) != ApiStatus::Ok) {
        return;
    }
    store_.clear();
    session_ = RemoteSession{};
    state_   = State::Off;
}

} // namespace core
