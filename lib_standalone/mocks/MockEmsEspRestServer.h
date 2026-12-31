#pragma once

#include <ArduinoJson.h>

#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "HttpTransport.h"

/// Simuliertes EMS-ESP-Gateway im Speicher. Es öffnet keine Netzwerkverbindung.
///
/// Pfade, Statuscodes und Nebenwirkungen sind dem Quellcode von EMS-ESP32 nachgebildet (Stand 3.10.0-dev.41:
/// WebAPIService.cpp, command.cpp, thermostat.cpp, WebCustomEntityService.cpp). Die Klasse kennt den Schreibschutz
/// nicht und führt auch gefährliche Anfragen aus. So zeigen die Tests, was ohne ihn passieren würde.
class MockEmsEspRestServer : public core::SimulatedTransport {
  public:
    struct Received {
        bool        post;
        std::string path;
        std::string body;
    };

    std::string              apiKey = "test-key";
    std::vector<Received>    received; ///< jede angekommene Anfrage
    std::vector<std::string> busWrites; ///< alles, was die Heizung verändert hätte
    std::vector<std::string> commands; ///< ausgeführte Befehle wie Neustart

    std::map<std::string, std::string> values;  ///< "thermostat/hc1/control" -> "RC310"
    std::map<std::string, std::string> entityLists; ///< "thermostat/entities" -> JSON
    /// Mehrere Geräte je Typ: {"thermostat", {"hc1.seltemp":{...}}}, Reihenfolge wie im Gateway erkannt
    std::vector<std::pair<std::string, std::string>> deviceEntities;
    std::map<std::string, std::string> storage; ///< Custom Entities: Name -> "ram", "nvs" oder "ems"
    std::string                        controlOptions = R"(["RC310","RC200","RC100","RC100H","TC100"])";
    std::string                        devices = R"({"type":"boiler","name":"GB172","deviceID":"0x08","productID":123},)"
                                                 R"({"type":"thermostat","name":"RC310","deviceID":"0x10","productID":158})";
    std::string                        settings = R"("readonlyMode":false,"fahrenheit":false)";

    std::string ntp; ///< Abschnitt "ntp" in system/info, leer wie bei einem Gateway ohne Zeitserver
    std::string rawInfo; ///< ersetzt die ganze Antwort auf system/info
    int         offline      = 0; ///< so viele Anfragen schlagen mit Netzwerkfehler fehl, -1 = alle
    bool        loseAnswer   = false; ///< führt den nächsten POST aus, die Antwort geht aber verloren
    int         forcedStatus = 0; ///< fester HTTP-Status für alle POST-Anfragen
    bool        oldFormat    = false; ///< Aufbau von system/info wie bis 3.6
    bool        remotetempReadable = true; ///< false entspricht 3.7 bis 3.9
    std::string rejectPost; ///< POST auf diesen Pfad wird mit 400 abgelehnt

    MockEmsEspRestServer() {
        values["thermostat/hc1/seltemp"]    = "21.0";
        values["thermostat/hc1/control"]    = "RC310";
        values["thermostat/hc1/remotetemp"] = "-1";
        values["thermostat/hc1/hpmode"]     = "Heizen & Kühlen";
        addCustom("test_ram", "ram");
        addCustom("test_nvs", "nvs");
        addCustom("test_bus", "ems"); // heißt test_*, schreibt aber auf den Heizungsbus
        addCustom("hausautomation", "ram");
    }

    void addCustom(const std::string & name, const std::string & where) {
        values["custom/" + name] = "0";
        storage[name]            = where;
    }

    size_t postCount() const {
        size_t n = 0;
        for (const auto & r : received) {
            n += r.post;
        }
        return n;
    }

    int open(const core::HttpRequest & request) override {
        if (offline != 0) {
            offline -= offline > 0;
            return -1;
        }
        const bool post = request.method == core::HttpMethod::Post;
        received.push_back({post, request.path, request.body ? request.body : ""});
        body_.text.clear();
        body_.pos = 0;

        if (request.bearer == nullptr || apiKey != request.bearer) { // seit 3.10 auch für GET nötig
            return 401;
        }
        if (post && forcedStatus) {
            return forcedStatus;
        }
        if (post && rejectPost == request.path) {
            return 400;
        }
        const int status = handle(request.path, request.body);
        if (post && loseAnswer) {
            loseAnswer = false;
            return -1;
        }
        return status;
    }

    core::BodyReader & body() override {
        return body_;
    }
    void close() override {
    }

  private:
    struct Body : core::BodyReader {
        std::string text;
        size_t      pos = 0;

        int read() override {
            return pos < text.size() ? static_cast<unsigned char>(text[pos++]) : -1;
        }
        size_t readBytes(char * buffer, size_t count) override {
            const size_t n = text.copy(buffer, count, pos);
            pos += n;
            return n;
        }
    };
    Body body_;

    int reply(const std::string & text) {
        body_.text = text;
        return 200;
    }

    // Wie im Original entscheidet nicht die HTTP-Methode über Lesen oder Schreiben, sondern ob ein Wert dabei ist.
    int handle(std::string path, const char * requestBody) {
        std::string value;
        if (requestBody) {
            JsonDocument doc;
            if (deserializeJson(doc, requestBody)) {
                return 400;
            }
            value = doc["value"].as<std::string>();
        }
        if (path.rfind("/api?device=", 0) == 0) { // alte Schreibweise: /api?device=x&cmd=y&data=z
            const size_t cmd  = path.find("&cmd=");
            const size_t data = path.find("&data=");
            if (cmd == std::string::npos || data == std::string::npos) {
                return 400;
            }
            value = path.substr(data + 6);
            path  = "/api/" + path.substr(12, cmd - 12) + "/" + path.substr(cmd + 5, data - cmd - 5);
        }
        if (path.rfind("/api/", 0) != 0) {
            return 404;
        }
        path.erase(0, 5);
        for (char & c : path) {
            c = static_cast<char>(tolower(c)); // Groß- und Kleinschreibung ist dem Gateway egal
        }

        if (path == "system/info" && oldFormat) {
            return reply(R"({"System Info":{"version":"3.6.5"},"Settings":{"readonly mode":false},"Devices":[]})");
        }
        if (path == "system/info" && !rawInfo.empty()) {
            return reply(rawInfo);
        }
        if (path == "system/info") {
            return reply(R"({"system":{"version":"3.10.0","uptime":"000+01:00:00.000"},"ntp":{)" + ntp + R"(},"settings":{"locale":"de",)" + settings
                         + R"(},"devices":[)" + devices + "]}");
        }
        if (path == "system/restart" || path == "system/format" || path.rfind("commands/", 0) == 0 || path.rfind("profiles/", 0) == 0) {
            commands.push_back(path);
            return 200;
        }
        if (entityLists.count(path)) {
            return reply(entityLists[path]);
        }
        const size_t end = path.rfind('/');
        const size_t dev = path.find('/');
        if (end != std::string::npos && modelled(path.substr(0, dev)) && (path.substr(end) == "/entities" || path.substr(end) == "/values")) {
            return listing(path.substr(0, dev), end > dev ? path.substr(dev + 1, end - dev - 1) : "", path.substr(end) == "/values");
        }
        if (path == "thermostat/values") {
            return reply(circuits());
        }
        if (value.empty()) {
            return read(path);
        }
        return write(path, value);
    }

    bool modelled(const std::string & type) const {
        for (const auto & device : deviceEntities) {
            if (device.first == type) {
                return true;
            }
        }
        return false;
    }

    // Wie EMSESP::get_device_value_info und EMSdevice::export_values: "values" fasst alle Geräte des Typs zusammen,
    // "entities" liefert nur das erste, das zur Anfrage etwas hat.
    int listing(const std::string & type, const std::string & circuit, bool merged) {
        JsonDocument out;
        out.to<JsonObject>();
        for (const auto & device : deviceEntities) {
            if (device.first != type) {
                continue;
            }
            JsonDocument in;
            deserializeJson(in, device.second);
            for (JsonPair entity : in.as<JsonObject>()) {
                const std::string name = entity.key().c_str();
                const size_t      dot  = name.find('.');
                const std::string own  = dot == std::string::npos ? "" : name.substr(0, dot);
                const std::string key  = dot == std::string::npos ? name : name.substr(dot + 1);
                if (!circuit.empty() && own != circuit) {
                    continue;
                }
                if (!merged) {
                    out[circuit.empty() ? name : key] = entity.value();
                } else {
                    JsonObject target = !circuit.empty() || own.empty() ? out.as<JsonObject>() : (out[own].is<JsonObject>() ? out[own].as<JsonObject>() : out[own].to<JsonObject>());
                    if (!entity.value()["value"].isNull()) {
                        target[key] = entity.value()["value"];
                    }
                }
            }
            if (!merged && out.size()) {
                break;
            }
        }
        std::string text;
        serializeJson(out, text);
        return out.size() ? reply(text) : 400;
    }

    // Ein Attribut des ersten Geräts, das die Entität kennt
    int modelledAttribute(const std::string & entity, const std::string & attribute) {
        std::string name = entity.substr(entity.find('/') + 1);
        for (char & c : name) {
            c = c == '/' ? '.' : c;
        }
        for (const auto & device : deviceEntities) {
            JsonDocument in;
            deserializeJson(in, device.second);
            if (device.first == entity.substr(0, entity.find('/')) && !in[name].isNull()) {
                return in[name][attribute].isNull() ? 400 : reply(in[name][attribute].as<std::string>());
            }
        }
        return 404;
    }

    std::string circuits() const {
        std::string out;
        for (int hc = 1; hc <= 8; hc++) {
            const std::string name = "hc" + std::to_string(hc);
            const auto        temp = values.find("thermostat/" + name + "/seltemp");
            if (temp != values.end()) {
                out += (out.empty() ? "" : ",") + ("\"" + name + "\":{\"seltemp\":" + temp->second + ",\"mode\":\"auto\"}");
            }
        }
        return "{" + out + (out.empty() ? "" : ",") + "\"dhw\":{}}";
    }

    int read(const std::string & path) {
        const size_t      slash     = path.rfind('/');
        const std::string entity    = path.substr(0, slash);
        const std::string attribute = path.substr(slash + 1);
        const auto        found     = values.find(entity);
        const bool        hidden    = !remotetempReadable && path.find("/remotetemp/") != std::string::npos;
        if (found == values.end() || hidden) {
            return hidden ? 404 : modelledAttribute(entity, attribute);
        }
        if (attribute == "value") {
            return reply(found->second);
        }
        if (attribute == "enum" && entity.size() > 8 && entity.substr(entity.size() - 8) == "/control") {
            return reply(controlOptions);
        }
        if (attribute == "enum" && entity.size() > 7 && entity.substr(entity.size() - 7) == "/hpmode") {
            return reply(R"(["Heizen","Kühlen","Heizen & Kühlen","nur Kühlen"])");
        }
        if (attribute == "storage" && entity.rfind("custom/", 0) == 0 && !storage[entity.substr(7)].empty()) {
            return reply(storage[entity.substr(7)]);
        }
        return modelledAttribute(entity, attribute);
    }

    int write(const std::string & path, const std::string & value) {
        const bool humidity = path.size() > 10 && path.substr(path.size() - 10) == "/remotehum"; // Befehl ohne lesbaren Wert
        if (!humidity && values.find(path) == values.end()) {
            return 404;
        }
        const bool custom = path.rfind("custom/", 0) == 0;
        if (!custom || storage[path.substr(7)] == "ems") {
            busWrites.push_back(path + "=" + value);
        }
        if (!humidity) {
            const bool off = path.size() > 11 && path.substr(path.size() - 11) == "/remotetemp" && strtof(value.c_str(), nullptr) < 0;
            values[path]   = off ? "-1" : value;
        }
        return 200;
    }
};
