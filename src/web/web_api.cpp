#include "web/web_api.h"

#include <cctype>
#include <cmath>
#include <cstring>

#include "app/time_server.h"
#include "ui/logic/view_rules.h"
#include "version.h"
#include "web/program_api.h"

namespace web {

namespace {

constexpr float   kMaxTemperatureOffset = 5;  // K
constexpr float   kMaxHumidityOffset    = 20; // Prozentpunkte
constexpr size_t  kSaltSize             = 16;
constexpr size_t  kMaxNetworks          = 20;
constexpr uint8_t kLastSensor           = static_cast<uint8_t>(app::SensorType::Auto);
constexpr uint8_t kAllParts             = (1u << ui::kPartCount) - 1;

int fail(JsonDocument & out, int status, const char * code) {
    out["error"] = code;
    return status;
}

void toHex(const uint8_t * data, size_t size, char * out) {
    static constexpr char kDigits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; i++) {
        *out++ = kDigits[data[i] >> 4];
        *out++ = kDigits[data[i] & 15];
    }
    *out = '\0';
}

/// Vergleich, dessen Dauer nicht verrät, wie viele Zeichen stimmen
bool equalText(const char * a, const char * b) {
    const size_t length = strlen(a);
    if (length != strlen(b)) {
        return false;
    }
    uint8_t difference = 0;
    for (size_t i = 0; i < length; i++) {
        difference |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return difference == 0;
}

template <size_t N>
void copyText(char (&target)[N], const char * text) {
    strncpy(target, text, N - 1);
    target[N - 1] = '\0';
}

bool allowedChars(const char * text, bool (*allowed)(char)) {
    for (; *text; text++) {
        if (!allowed(*text)) {
            return false;
        }
    }
    return true;
}

bool isHostChar(char c) {
    return isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':' || c == '_';
}
bool isDigit(char c) {
    return c >= '0' && c <= '9';
}
/// Ohne Leer- und Steuerzeichen, damit sich über den Schlüssel keine Kopfzeilen einschleusen lassen
bool isKeyChar(char c) {
    return c > ' ' && c < 127;
}
bool isPrintable(char c) {
    return static_cast<unsigned char>(c) >= ' ' && c != 127;
}

/// Zeichen, die das Display darstellen kann: Latein mit Akzenten, in UTF-8 bis U+017F, mit Bulgarisch auch Kyrillisch
bool isNameChar(char c) {
    const auto byte = static_cast<unsigned char>(c);
#if LOCALE_CYRILLIC
    if (byte == 0xd0 || byte == 0xd1) {
        return true;
    }
#endif
    return isPrintable(c) && byte <= 0xc5;
}

/// Liest ein Textfeld. Fehlt es, bleibt "text" nullptr. false, wenn es kein Text oder zu lang ist.
bool readField(JsonDocument & in, const char * key, size_t max, const char *& text) {
    JsonVariantConst value = in.as<JsonObjectConst>()[key];
    text                   = value.as<const char *>();
    return value.isUnbound() || (text && strlen(text) <= max);
}

/// Geheimes Feld: nullptr, wenn es fehlt, leer oder null ist. false, wenn es kein Text ist.
bool readSecret(JsonDocument & in, const char * key, const char *& text) {
    JsonVariantConst value = in.as<JsonObjectConst>()[key];
    text                   = value.as<const char *>();
    if (text && !text[0]) {
        text = nullptr;
        return true;
    }
    return text || value.isNull();
}

/// Übernimmt ein geheimes Feld. Leer = unverändert, null = löschen.
template <size_t N>
void applySecret(JsonDocument & in, const char * key, const char * text, char (&target)[N]) {
    JsonVariantConst value = in.as<JsonObjectConst>()[key];
    if (text) {
        copyText(target, text);
    } else if (!value.isUnbound() && value.isNull()) {
        target[0] = '\0';
    }
}

/// Liest eine ganze Zahl. Fehlt sie, bleibt der alte Wert. false außerhalb der Grenzen.
template <typename T>
bool readInteger(JsonDocument & in, const char * key, int min, int max, T & target) {
    JsonVariantConst value = in.as<JsonObjectConst>()[key];
    if (value.isUnbound()) {
        return true;
    }
    if (!value.is<int>() || value.as<int>() < min || value.as<int>() > max) {
        return false;
    }
    target = static_cast<T>(value.as<int>());
    return true;
}

bool readFlag(JsonDocument & in, const char * key, uint8_t & target) {
    JsonVariantConst value = in.as<JsonObjectConst>()[key];
    if (!value.isUnbound() && !value.is<bool>()) {
        return false;
    }
    target = value.isUnbound() ? target : value.as<bool>();
    return true;
}

/// Wie readInteger() für Korrekturwerte von -limit bis +limit
bool readOffset(JsonDocument & in, const char * key, float limit, float & target) {
    JsonVariantConst value = in.as<JsonObjectConst>()[key];
    if (value.isUnbound()) {
        return true;
    }
    if (!value.is<float>() || !(std::fabs(value.as<float>()) <= limit)) {
        return false;
    }
    target = value.as<float>();
    return true;
}

/// Eigene Namen der Heizkreise, immer alle zusammen. Fehlen sie, bleiben die alten.
bool readCircuitNames(JsonDocument & in, app::Settings & target) {
    JsonVariantConst value = in.as<JsonObjectConst>()["circuitNames"];
    if (value.isUnbound()) {
        return true;
    }
    JsonArrayConst names = value.as<JsonArrayConst>();
    if (names.size() != app::Settings::kNamedCircuits) {
        return false;
    }
    for (uint8_t i = 0; i < app::Settings::kNamedCircuits; i++) {
        const char * name = names[i].as<const char *>();
        if (!name || strlen(name) >= sizeof(target.circuitNames[i]) || !allowedChars(name, isNameChar)) {
            return false;
        }
        copyText(target.circuitNames[i], name);
    }
    return true;
}

/// ArduinoJson hält ein "const char[N]" für ein Literal und merkt sich nur die Adresse. Als Zeiger wird der Text kopiert.
const char * copy(const char * text) {
    return text;
}

/// NAN = Feld fehlt
void setNumber(JsonObject target, const char * key, float value) {
    if (!std::isnan(value)) {
        target[key] = std::round(value * 100) / 100;
    }
}

const char * linkName(app::Link link) {
    switch (link) {
    case app::Link::NotConfigured:
        return "notConfigured";
    case app::Link::WifiConnecting:
        return "wifiConnecting";
    case app::Link::WifiFailed:
        return "wifiFailed";
    case app::Link::GatewayUnreachable:
        return "gatewayUnreachable";
    case app::Link::Unauthorized:
        return "unauthorized";
    case app::Link::UnsupportedFirmware:
        return "unsupportedFirmware";
    case app::Link::Online:
        return "online";
    }
    return "";
}

const char * adviceName(core::CurveAdvice::Status status) {
    using Status = core::CurveAdvice::Status;
    switch (status) {
    case Status::Collecting:
        return "collecting";
    case Status::Fits:
        return "fits";
    case Status::Suggest:
        return "suggest";
    case Status::Unclear:
        return "unclear";
    case Status::LimitReached:
        return "limitReached";
    case Status::NotAdjustable:
        return "notAdjustable";
    case Status::Resting:
        return "resting";
    case Status::NeedsCold:
        return "needsCold";
    case Status::SwitchCurve:
        return "switchCurve";
    }
    return "";
}

const char * reasonName(core::CurveAdvice::Reason reason) {
    using Reason = core::CurveAdvice::Reason;
    switch (reason) {
    case Reason::None:
        return "none";
    case Reason::RoomControlled:
        return "roomControlled";
    case Reason::OtherControlMode:
        return "otherControlMode";
    case Reason::HeatingOff:
        return "heatingOff";
    case Reason::NoCurveValues:
        return "noCurveValues";
    }
    return "";
}

void writeAdvice(JsonObject out, const core::CurveAdvice & advice) {
    using Value      = core::CurveAdvice::Value;
    out["status"]    = adviceName(advice.status);
    out["reason"]    = reasonName(advice.reason);
    out["value"]     = advice.value == Value::Offset ? "offset" : advice.value == Value::Design ? "design" : "none";
    out["nights"]    = advice.nights;
    out["minNights"] = core::HeatCurveLearner::kMinNights;
    setNumber(out, "current", advice.current);
    setNumber(out, "proposed", advice.proposed);
    setNumber(out, "offset", advice.offset);
}

} // namespace

bool WebApi::update() {
    if (!settingsChanged_.exchange(false)) {
        return false;
    }
    heating_.settingsChanged();
    return true;
}

bool WebApi::sameOrigin(const Request & request) const {
    // Jeder Browser schickt bei POST die Herkunft mit. Fremde Webseiten verraten sich dadurch.
    const char * origin = request.origin;
    if (strncmp(origin, "http://", 7) != 0 || !request.host[0]) {
        return false;
    }
    return strcmp(origin + 7, request.host) == 0;
}

static constexpr size_t kTokenSize = 32;

/// Stelle einer dauerhaften Anmeldung in Settings::webLogins, nullptr = keine
static char * findLogin(app::Settings & settings, const char * token) {
    for (char * entry = settings.webLogins; strlen(entry) >= kTokenSize; entry += kTokenSize) {
        char known[kTokenSize + 1];
        snprintf(known, sizeof(known), "%.*s", static_cast<int>(kTokenSize), entry);
        if (equalText(known, token)) {
            return entry;
        }
    }
    return nullptr;
}

/// Beendet alle Sitzungen, wenn am Display der Webzugang zurückgesetzt wurde.
void WebApi::dropStaleSessions(const app::Settings & settings) {
    char access[sizeof(access_)];
    snprintf(access, sizeof(access), "%s%s", settings.setupCode, settings.webPassword);
    if (strcmp(access, access_) != 0) {
        copyText(access_, access);
        for (Session & session : sessions_) {
            session = Session{};
        }
    }
}

int WebApi::sessionIndex(const char * cookie) {
    const char * found = strstr(cookie, "session=");
    if (!found || (found != cookie && found[-1] != ' ' && found[-1] != ';')) {
        return -1;
    }
    char token[33];
    copyText(token, found + 8);
    if (strlen(token) != 32) {
        return -1;
    }
    const auto settings = loadSettings();
    dropStaleSessions(*settings);
    const uint32_t now = platform_.now();
    for (uint8_t i = 0; i < kSessions; i++) {
        Session & session = sessions_[i];
        if (session.token[0] && now - session.usedAt >= kSessionMs) {
            session = Session{};
        }
        if (session.token[0] && equalText(session.token, token)) {
            return i;
        }
    }
    return findLogin(*settings, token) ? static_cast<int>(&addSession(token) - sessions_) : -1;
}

bool WebApi::loggedIn(const char * cookie) {
    const int index = sessionIndex(cookie);
    if (index < 0) {
        return false;
    }
    sessions_[index].usedAt = platform_.now();
    return true;
}

/// Auf dem Heap: Mehrere Kopien übereinander passen nicht in den Stapel des Webservers.
std::unique_ptr<app::Settings> WebApi::loadSettings() {
    return std::unique_ptr<app::Settings>(new app::Settings(settings_.load()));
}

int WebApi::authorizeUpload(const Request & request) {
    if (!sameOrigin(request)) {
        return 403;
    }
    return loggedIn(request.cookie) ? 200 : 401;
}

void WebApi::handle(const Request & request, Response & response) {
    JsonDocument in;
    JsonDocument out;
    out.to<JsonObject>();

    const auto is = [&](bool post, const char * path) { return request.post == post && strcmp(request.path, path) == 0; };

    if (request.post && !sameOrigin(request)) {
        response.status = fail(out, 403, "origin");
    } else if (request.post && request.body[0] && deserializeJson(in, request.body)) {
        response.status = fail(out, 400, "json");
    } else if (is(false, "/api/session")) {
        // Bewusst ohne Anmeldung, die Seite muss wissen, ob sie nach dem Passwort fragt.
        out["loggedIn"]    = loggedIn(request.cookie);
        out["ownPassword"] = loadSettings()->webPassword[0] != '\0';
        response.status    = 200;
    } else if (is(true, "/api/login")) {
        response.status = login(in, out, response.cookie);
    } else if (!loggedIn(request.cookie)) {
        response.status = fail(out, 401, "login");
    } else if (is(true, "/api/logout")) {
        response.status = logout(request, out, response.cookie);
    } else if (is(true, "/api/password")) {
        response.status = changePassword(request, in, out);
    } else if (is(false, "/api/status")) {
        response.status = status(out);
    } else if (is(false, "/api/settings")) {
        response.status = readSettings(out);
    } else if (is(true, "/api/settings")) {
        response.status = writeSettings(in, out);
    } else if (is(false, "/api/networks")) {
        response.status = readNetworks(out);
    } else if (is(true, "/api/networks")) {
        response.status = network_.startScan() || network_.scanning() ? 200 : fail(out, 503, "scan");
    } else if (is(false, "/api/programs")) {
        readPrograms(heating_.programs(), *loadSettings(), out);
        response.status = 200;
    } else if (is(true, "/api/programs/open") || is(true, "/api/programs/save")) {
        const char * error = nullptr;
        response.status    = (is(true, "/api/programs/open") ? openProgram : saveProgram)(heating_.programs(), in, error);
        if (error) {
            out["error"] = error;
        }
    } else if (is(false, "/api/update")) {
        response.status = readUpdate(out);
    } else if (is(true, "/api/update/check")) {
        response.status = updater_.requestCheck(!(in["automatic"] | false)) ? 200 : fail(out, 409, "firmwareBusy");
    } else if (is(true, "/api/update/install")) {
        response.status = installUpdate(in, out);
    } else if (is(true, "/api/restart")) {
        platform_.restart();
        response.status = 200;
    } else {
        response.status = fail(out, 404, "notFound");
    }
    serializeJson(out, response.body);
}

// --- Anmeldung ---

bool WebApi::passwordMatches(const app::Settings & settings, const char * password) {
    if (!settings.webPassword[0]) {
        return settings.setupCode[0] && equalText(settings.setupCode, password);
    }
    if (strlen(settings.webPassword) != 2 * (kSaltSize + Platform::kHashSize)) {
        return false; // beschädigt, das Display kann den Zugang zurücksetzen
    }
    char salt[2 * kSaltSize + 1];
    copyText(salt, settings.webPassword);
    uint8_t hash[Platform::kHashSize];
    char    hex[2 * Platform::kHashSize + 1];
    if (!platform_.hash(password, salt, hash)) {
        return false;
    }
    toHex(hash, sizeof(hash), hex);
    return equalText(settings.webPassword + 2 * kSaltSize, hex);
}

WebApi::Session & WebApi::addSession(const char * token) {
    const uint32_t now    = platform_.now();
    Session *      oldest = &sessions_[0];
    for (Session & session : sessions_) {
        if (!session.token[0]) {
            oldest = &session;
            break;
        }
        if (now - session.usedAt > now - oldest->usedAt) {
            oldest = &session;
        }
    }
    copyText(oldest->token, token);
    oldest->usedAt = now;
    return *oldest;
}

void WebApi::startSession(bool stay, std::string & cookie) {
    uint8_t random[kTokenSize / 2];
    char    token[kTokenSize + 1];
    platform_.random(random, sizeof(random));
    toHex(random, sizeof(random), token);

    const auto settings = loadSettings();
    dropStaleSessions(*settings);
    if (stay) { // die älteste fällt hinten heraus
        memmove(settings->webLogins + kTokenSize, settings->webLogins, sizeof(settings->webLogins) - 1 - kTokenSize);
        memcpy(settings->webLogins, token, kTokenSize);
        stay = settings_.save(*settings);
    }
    addSession(token);
    cookie = std::string("session=") + token + (stay ? "; Max-Age=31536000" : "") + "; HttpOnly; SameSite=Strict; Path=/";
}

/// Prüft ein Passwort und bremst das Durchprobieren.
/// @return 200, 401 bei falschem Passwort, 429 während der Sperre
int WebApi::checkPassword(const app::Settings & settings, const char * password, JsonDocument & out) {
    if (failedLogins_ >= kLoginAttempts) {
        if (platform_.now() - lockedAt_ < kLoginLockMs) {
            return fail(out, 429, "locked");
        }
        failedLogins_ = 0;
    }
    if (!password[0] || strlen(password) > kMaxPassword || !passwordMatches(settings, password)) {
        if (++failedLogins_ >= kLoginAttempts) {
            lockedAt_ = platform_.now();
        }
        return fail(out, 401, "password");
    }
    failedLogins_ = 0;
    return 200;
}

int WebApi::login(JsonDocument & in, JsonDocument & out, std::string & cookie) {
    const int result = checkPassword(*loadSettings(), in["password"] | "", out);
    if (result == 200) {
        startSession(in["stay"] | false, cookie);
    }
    return result;
}

int WebApi::logout(const Request & request, JsonDocument & out, std::string & cookie) {
    const int index = sessionIndex(request.cookie);
    if (index < 0) { // seit der Prüfung in handle() am Display zurückgesetzt
        return fail(out, 401, "login");
    }
    Session &  session  = sessions_[index];
    const auto settings = loadSettings();
    if (char * entry = findLogin(*settings, session.token)) {
        memmove(entry, entry + kTokenSize, strlen(entry + kTokenSize) + 1);
        if (!settings_.save(*settings)) {
            return fail(out, 500, "save");
        }
    }
    session = Session{};
    cookie  = "session=; Max-Age=0; HttpOnly; SameSite=Strict; Path=/";
    return 200;
}

int WebApi::changePassword(const Request & request, JsonDocument & in, JsonDocument & out) {
    const char *  password = in["password"] | "";
    const auto    stored   = loadSettings();
    app::Settings & settings = *stored;
    if (strlen(password) < kMinPassword || strlen(password) > kMaxPassword) {
        return fail(out, 400, "passwordLength");
    }
    // Eine offen gelassene Sitzung genügt nicht, um jemanden auszusperren.
    if (const int result = checkPassword(settings, in["current"] | "", out); result != 200) {
        return result == 401 ? 400 : result; // 401 hieße für die Seite "abgemeldet"
    }
    uint8_t salt[kSaltSize];
    uint8_t hash[Platform::kHashSize];
    platform_.random(salt, sizeof(salt));
    toHex(salt, sizeof(salt), settings.webPassword);
    if (!platform_.hash(password, settings.webPassword, hash)) {
        return fail(out, 500, "save");
    }
    toHex(hash, sizeof(hash), settings.webPassword + 2 * kSaltSize);
    // Das Rechnen dauert. Was inzwischen am Display geändert wurde, darf nicht verloren gehen.
    const auto latest = loadSettings();
    const int  index  = sessionIndex(request.cookie);
    if (index < 0) { // inzwischen am Display zurückgesetzt, das gilt
        return fail(out, 401, "login");
    }
    const Session own  = sessions_[index];
    const bool    stay = findLogin(*latest, own.token) != nullptr;
    copyText(latest->webPassword, settings.webPassword);
    copyText(latest->webLogins, stay ? own.token : "");
    if (!settings_.save(*latest)) {
        return fail(out, 500, "save");
    }
    dropStaleSessions(*latest); // alle anderen Geräte abmelden
    addSession(own.token);
    return 200;
}

// --- Status ---

void addSensorUse(RoomReading & out, app::RemoteService * remote) {
    using State = core::RemoteThermostatController::State;
    if (remote == nullptr) {
        return;
    }
    const State state = remote->state();
    out.use           = remote->busy() || state == State::Stopping ? "busy" : state == State::Active ? "heating" : "display";
    remote->profile(out.profile, sizeof(out.profile));
}

int WebApi::status(JsonDocument & out) {
    const auto              stored   = loadSettings();
    const app::Settings &   settings = *stored;
    const app::NetworkState net      = network_.state();
    const RoomReading       room     = room_();
    const app::Link         link     = heating_.link();

    out["board"]     = board_.name;
    out["version"]   = APP_VERSION;
    out["uptime"]    = platform_.now() / 1000;
    out["freeHeap"]  = platform_.freeHeap();
    out["writeLock"] = !settings.demo && core::kBuildWritePolicy != core::WritePolicy::Production;
    out["localTime"] = heating_.localTime();
    out["circuit"]   = settings.circuit;
    out["link"]      = linkName(link);

    JsonObject network     = out["network"].to<JsonObject>();
    network["ssid"]        = copy(settings.wifiSsid);
    network["connected"]   = net.connected;
    network["accessPoint"] = net.accessPoint;
    network["ip"]          = copy(net.ip);
    network["rssi"]        = net.rssi;

    network["timeServer"]   = copy(net.timeServer);
    network["timeAnswered"] = net.timeAnswered;

    JsonObject sensor = out["sensor"].to<JsonObject>();
    sensor["health"]  = room.health;
    sensor["model"]   = room.model;
    sensor["use"]     = room.use;
    sensor["profile"] = copy(room.profile);
    setNumber(sensor, "temperature", room.temperature);
    setNumber(sensor, "humidity", room.humidity);

    core::SystemInfo info;
    if (!heating_.system(info)) {
        return 200;
    }
    JsonObject system    = out["system"].to<JsonObject>();
    system["version"]    = copy(info.version);
    system["writable"]   = info.writable;
    system["fahrenheit"] = info.fahrenheit;
    system["master"]     = copy(info.hasMasterThermostat() ? info.master.name : "");
    JsonArray devices    = system["devices"].to<JsonArray>();
    for (uint8_t i = 0; i < info.deviceCount; i++) {
        JsonObject device = devices.add<JsonObject>();
        device["type"]    = copy(info.devices[i].type);
        device["name"]    = copy(info.devices[i].name);
    }
    JsonArray circuits = system["circuits"].to<JsonArray>();
    for (uint8_t hc = 1; hc <= core::kMaxHeatingCircuits; hc++) {
        if (info.hasHeatingCircuit(hc)) {
            circuits.add(hc);
        }
    }
    if (board_.role == hal::DeviceRole::System) {
        system["parts"] = ui::availableParts(info, heating_.plant().hasHotWater); // Bits wie ui::Part
    }
    if (link == app::Link::Online && board_.role == hal::DeviceRole::System) {
        writeOverview(out["overview"].to<JsonObject>(), info, settings);
    }
    if (link == app::Link::Online && settings.circuit) {
        const app::HomeValues values = heating_.home();
        JsonObject            home   = out["home"].to<JsonObject>();
        setNumber(home, "room", values.room);
        setNumber(home, "target", values.roomTarget);
        setNumber(home, "outdoor", values.outdoor);
        setNumber(home, "hotWater", values.hotWater);
        home["mode"]    = copy(values.mode);
        home["fault"]   = copy(values.fault);
        if (values.circuitHeat == app::CircuitHeat::Unknown) {
            home["source"] = values.heating;
        } else {
            home["heating"] = values.circuitHeat == app::CircuitHeat::Heating;
        }
        writeAdvice(out["curve"].to<JsonObject>(), curve_.advice());
    }
    return 200;
}

/// Dasselbe wie die Startseite großer Displays: alles, was in der Einrichtung nicht abgewählt wurde
void WebApi::writeOverview(JsonObject out, const core::SystemInfo & info, const app::Settings & settings) {
    const app::HomeValues  common = heating_.home(); // Außentemperatur, Warmwasser und Störung gelten für die ganze Anlage
    const app::PlantValues plant  = heating_.plant();
    const uint8_t          parts  = ui::visibleParts(info, plant.hasHotWater, settings);
    setNumber(out, "outdoor", common.outdoor);
    out["fault"] = copy(common.fault);

    JsonArray     circuits = out["circuits"].to<JsonArray>();
    const uint8_t visible  = ui::visibleCircuits(info, settings);
    for (uint8_t i = 0; const uint8_t hc = ui::circuitAt(visible, i); i++) {
        const app::HomeValues values  = heating_.circuit(hc);
        JsonObject            circuit = circuits.add<JsonObject>();
        circuit["id"]                 = hc;
        setNumber(circuit, "room", values.room);
        setNumber(circuit, "target", values.roomTarget);
        setNumber(circuit, "humidity", values.humidity);
        circuit["mode"]     = copy(values.mode);
        circuit["vacation"] = values.vacation;
    }
    if (parts & ui::PartHotWater) {
        JsonObject water = out["hotWater"].to<JsonObject>();
        setNumber(water, "current", common.hotWater);
        setNumber(water, "target", plant.hotWaterTarget);
        water["heating"] = plant.charging;
    }
    if (parts & ui::PartGenerator) {
        JsonObject generator = out["generator"].to<JsonObject>();
        setNumber(generator, "flow", plant.flow);
        setNumber(generator, "pressure", plant.pressure);
        generator["heating"] = common.heating;
    }
    if (parts & ui::PartSolar) {
        JsonObject solar = out["solar"].to<JsonObject>();
        setNumber(solar, "collector", plant.collector);
        setNumber(solar, "today", plant.solarToday); // Wh
    }
}

int WebApi::readNetworks(JsonDocument & out) {
    out["scanning"] = network_.scanning();
    JsonArray         list = out["networks"].to<JsonArray>();
    app::FoundNetwork found[kMaxNetworks];
    const size_t      count = network_.networks(found, kMaxNetworks);
    for (size_t i = 0; i < count; i++) {
        JsonObject entry = list.add<JsonObject>();
        entry["ssid"]    = copy(found[i].ssid);
        entry["rssi"]    = found[i].rssi;
        entry["secured"] = found[i].secured;
    }
    return 200;
}

// --- Firmware ---

const char * firmwareErrorName(app::FirmwareError error) {
    switch (error) {
    case app::FirmwareError::None:
        return "";
    case app::FirmwareError::Busy:
        return "firmwareBusy";
    case app::FirmwareError::Size:
        return "firmwareSize";
    case app::FirmwareError::File:
        return "firmwareFile";
    case app::FirmwareError::Board:
        return "firmwareBoard";
    case app::FirmwareError::Md5:
        return "firmwareMd5";
    case app::FirmwareError::Write:
        return "firmwareWrite";
    }
    return "";
}

int WebApi::readUpdate(JsonDocument & out) {
    static constexpr const char * kPhases[] = {"idle", "checking", "downloading", "restarting", "preparing"}; // wie UpdatePhase
    static constexpr const char * kErrors[] = {"", "updateOffline", "updateNone", "updateMemory", ""}; // wie UpdateError

    const app::UpdateState state = updater_.state();
    out["installed"]             = APP_VERSION;
    out["repository"]            = updater_.repository();
    out["phase"]                 = kPhases[static_cast<uint8_t>(state.phase)];
    out["checked"]               = state.checked;
    out["percent"]               = state.percent;
    out["error"]                 = state.error == app::UpdateError::Firmware ? firmwareErrorName(state.firmware) : kErrors[static_cast<uint8_t>(state.error)];

    static constexpr const char * kChannels[app::kChannels] = {"stable", "dev"};
    for (size_t i = 0; i < app::kChannels; i++) {
        if (state.releases[i].version[0]) {
            JsonObject release = out[kChannels[i]].to<JsonObject>();
            release["version"] = copy(state.releases[i].version);
            release["date"]    = copy(state.releases[i].date);
        }
    }
    return 200;
}

int WebApi::installUpdate(JsonDocument & in, JsonDocument & out) {
    const char * channel = in["channel"] | "";
    const bool   dev     = strcmp(channel, "dev") == 0;
    if (!dev && strcmp(channel, "stable") != 0) {
        return fail(out, 400, "unknown");
    }
    return updater_.requestInstall(dev ? app::Channel::Dev : app::Channel::Stable) ? 200 : fail(out, 409, "firmwareBusy");
}

// --- Einstellungen ---

int WebApi::readSettings(JsonDocument & out) {
    const auto            stored   = loadSettings();
    const app::Settings & settings = *stored;

    out["wifiSsid"]          = copy(settings.wifiSsid);
    out["wifiPasswordSet"]   = settings.wifiPassword[0] != '\0';
    out["gatewayHost"]       = copy(settings.gatewayHost);
    out["gatewayKeySet"]     = settings.gatewayKey[0] != '\0';
    out["timezone"]          = copy(settings.timezone);
    out["timeServer"]        = copy(settings.timeServer);
    out["circuit"]           = settings.circuit;
    out["sensor"]            = static_cast<uint8_t>(settings.sensor);
    out["sensorDataPin"]     = settings.sensorDataPin;
    out["temperatureOffset"] = settings.temperatureOffset;
    out["humidityOffset"]    = settings.humidityOffset;

    out["menuLevel"]         = settings.menuLevel;
    out["pinSet"]            = settings.pin[0] != '\0';
    out["brightness"]        = settings.brightness;
    out["screenOffMinutes"]  = settings.screenOffMinutes;
    out["standbyBrightness"] = settings.standbyBrightness;
    out["flipped"]           = settings.flipped != 0;
    out["simulation"]        = settings.demo != 0;

    out["wholePlant"] = board_.role == hal::DeviceRole::System;
    if (board_.role == hal::DeviceRole::System) {
        out["viewChosen"]     = settings.viewChosen != 0;
        out["hiddenCircuits"] = settings.hiddenCircuits;
        out["hiddenParts"]    = settings.hiddenParts;
        JsonArray names       = out["circuitNames"].to<JsonArray>();
        for (const auto & name : settings.circuitNames) {
            names.add(copy(name));
        }
    }

    // Pins, die das Board für einen Sensor herausführt
    JsonArray pins = out["sensorPins"].to<JsonArray>();
    for (const int8_t pin : {board_.sensorDataPin, board_.sensorSclPin}) {
        if (pin >= 0) {
            pins.add(pin);
        }
    }
    return 200;
}

/// Übernimmt nur Felder, die in der Anfrage stehen, und nur alle zusammen oder keins.
/// Passwort, Schlüssel und PIN: leer = unverändert, null = löschen.
int WebApi::writeSettings(JsonDocument & in, JsonDocument & out) {
    const auto            stored  = loadSettings();
    const app::Settings & before  = *stored;
    const auto            changed = std::unique_ptr<app::Settings>(new app::Settings(before));
    app::Settings &       next    = *changed;
    const char *          text    = nullptr;

    if (!readField(in, "wifiSsid", sizeof(next.wifiSsid) - 1, text) || (text && !allowedChars(text, isPrintable))) {
        return fail(out, 400, "wifiSsid");
    }
    if (text && strcmp(text, before.wifiSsid) != 0) {
        copyText(next.wifiSsid, text);
        next.wifiPassword[0] = '\0'; // gehörte zum alten Netz
    }
    if (!readSecret(in, "wifiPassword", text) || (text && (strlen(text) < 8 || strlen(text) > 64 || !allowedChars(text, isPrintable)))) {
        return fail(out, 400, "wifiPassword");
    }
    applySecret(in, "wifiPassword", text, next.wifiPassword);

    if (!readField(in, "gatewayHost", sizeof(next.gatewayHost) - 1, text) || (text && !allowedChars(text, isHostChar))) {
        return fail(out, 400, "gatewayHost");
    }
    const bool hostChanged = text && strcmp(text, before.gatewayHost) != 0;
    if (hostChanged) {
        copyText(next.gatewayHost, text);
    }
    if (!readSecret(in, "gatewayKey", text) || (text && (strlen(text) >= sizeof(next.gatewayKey) || !allowedChars(text, isKeyChar)))) {
        return fail(out, 400, "gatewayKey");
    }
    if (hostChanged && before.gatewayKey[0] && !text) {
        // Sonst ließe sich der gespeicherte Schlüssel an eine fremde Adresse schicken und dort mitlesen.
        return fail(out, 400, "gatewayKeyNeeded");
    }
    applySecret(in, "gatewayKey", text, next.gatewayKey);

    if (!readField(in, "timezone", sizeof(next.timezone) - 1, text) || (text && (!text[0] || !allowedChars(text, isKeyChar)))) {
        return fail(out, 400, "timezone");
    }
    if (text) {
        copyText(next.timezone, text);
    }
    if (!readField(in, "timeServer", sizeof(next.timeServer) - 1, text) || (text && text[0] && !app::validTimeServer(text))) {
        return fail(out, 400, "timeServer");
    }
    if (text) {
        copyText(next.timeServer, text); // leer = automatisch
    }

    const std::unique_ptr<core::SystemInfo> info(new core::SystemInfo); // auf dem Heap wie loadSettings()
    if (!readInteger(in, "circuit", 0, core::kMaxHeatingCircuits, next.circuit)
        || (next.circuit != before.circuit && next.circuit && heating_.system(*info) && !info->hasHeatingCircuit(next.circuit))) {
        return fail(out, 400, "circuit");
    }

    int sensor = static_cast<int>(next.sensor);
    int pin    = next.sensorDataPin;
    if (!readInteger(in, "sensor", 0, kLastSensor, sensor)) {
        return fail(out, 400, "sensor");
    }
    next.sensor = static_cast<app::SensorType>(sensor);
    if (!readInteger(in, "sensorDataPin", -1, 127, pin) || (pin != -1 && pin != board_.sensorDataPin && pin != board_.sensorSclPin)) {
        return fail(out, 400, "sensorDataPin");
    }
    next.sensorDataPin = static_cast<int8_t>(pin);
    if (!readOffset(in, "temperatureOffset", kMaxTemperatureOffset, next.temperatureOffset)) {
        return fail(out, 400, "temperatureOffset");
    }
    if (!readOffset(in, "humidityOffset", kMaxHumidityOffset, next.humidityOffset)) {
        return fail(out, 400, "humidityOffset");
    }

    if (!readInteger(in, "menuLevel", 0, 2, next.menuLevel) || !readInteger(in, "brightness", 10, 100, next.brightness)
        || !readInteger(in, "screenOffMinutes", 0, 60, next.screenOffMinutes)
        || !readInteger(in, "standbyBrightness", 0, 100, next.standbyBrightness)) {
        return fail(out, 400, "display");
    }
    if (!readFlag(in, "flipped", next.flipped) || !readFlag(in, "simulation", next.demo)) {
        return fail(out, 400, "display");
    }
    if (!readSecret(in, "pin", text) || (text && (strlen(text) != sizeof(next.pin) - 1 || !allowedChars(text, isDigit)))) {
        return fail(out, 400, "pin");
    }
    applySecret(in, "pin", text, next.pin);

    const JsonObjectConst fields = in.as<JsonObjectConst>();
    const bool            view   = !fields["hiddenCircuits"].isUnbound() || !fields["hiddenParts"].isUnbound();
    if ((view || !fields["circuitNames"].isUnbound()) && board_.role != hal::DeviceRole::System) {
        return fail(out, 400, "view"); // dieses Display zeigt nur einen Heizkreis
    }
    if (!readInteger(in, "hiddenCircuits", 0, 255, next.hiddenCircuits) || !readInteger(in, "hiddenParts", 0, kAllParts, next.hiddenParts)) {
        return fail(out, 400, "view");
    }
    if (!readCircuitNames(in, next)) {
        return fail(out, 400, "circuitNames");
    }
    if (view) {
        next.viewChosen = 1;
    }

    if (!settings_.save(next)) {
        return fail(out, 500, "save");
    }
    settingsChanged_ = true;
    return 200;
}

} // namespace web
