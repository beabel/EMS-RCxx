#pragma once

#include <ArduinoJson.h>

#include "HttpTransport.h"
#include "SafetyGuard.h"

namespace core {

enum class ApiStatus {
    Ok,
    BlockedBySafetyGuard, ///< Es wurde nichts gesendet.
    OutsideCircuit,       ///< Liegt außerhalb dessen, was dieses Display verwaltet. Es wurde nichts gesendet.
    InvalidArgument,      ///< Wert nicht darstellbar. Es wurde nichts gesendet.
    TransportError,       ///< Gateway nicht erreichbar. Ob ein Schreibbefehl noch ankam, ist offen.
    Unauthorized,         ///< API-Key fehlt, ist falsch oder darf nicht schreiben
    NotFound,             ///< Entität fehlt oder hat noch keinen Wert
    TooManyWrites,        ///< Schreibbegrenzung des Gateways
    Rejected,             ///< Gateway hat den Befehl abgelehnt
    ParseError,           ///< Antwort unlesbar oder zu lang
    UnsupportedFirmware,  ///< Antwort hat nicht den Aufbau von EMS-ESP 3.7 oder neuer
};

/// Antworten, mit denen das Gateway sagt: Das gibt es hier nicht.
inline bool isMissing(ApiStatus status) {
    return status == ApiStatus::NotFound || status == ApiStatus::Rejected;
}

/// Zugriff auf die REST-API des EMS-ESP-Gateways. Jede Anfrage läuft durch den Schreibschutz.
class EmsEspRestClient {
  public:
    /// Längere Antworten gelten als unlesbar. Die größte echte ist die Liste eines Gerätes mit gut 60 KB.
    static constexpr size_t kMaxResponse = 256 * 1024;

    /// Normalfall: Der Schreibschutz folgt fest dem Build-Flag TEST_SAFE_MODE und ist zur Laufzeit nicht änderbar.
    EmsEspRestClient(HttpTransport & transport, const char * apiKey)
        : EmsEspRestClient(transport, apiKey, kBuildWritePolicy, kBuildSingleCircuit, 0) {
    }

    /// Nur für Simulationen: Hier ist die Regel frei wählbar, weil keine echte Heizung dahinter hängt.
    /// Mit einem echten Transport lässt sich dieser Konstruktor nicht übersetzen.
    EmsEspRestClient(SimulatedTransport & transport, const char * apiKey, WritePolicy policy, bool singleCircuit = false)
        : EmsEspRestClient(transport, apiKey, policy, singleCircuit, 0) {
    }

    /// Weist einem Display für nur einen Heizkreis diesen Kreis zu, Warmwasser und Urlaub kommen dazu. Bis dahin kann es an der Heizung nichts ändern.
    /// Auf Displays für die ganze Anlage ohne Wirkung. Ein laufendes Fernthermostat vorher beenden und auf
    /// State::Off warten, sonst lässt es sich im alten Heizkreis nicht mehr abschalten.
    void assignCircuit(uint8_t hc) {
        assignedCircuit_ = hc;
    }

    /// Darf dieses Display den Heizkreis verwalten?
    bool managesCircuit(uint8_t hc) const {
        return !singleCircuit_ || hc == assignedCircuit_;
    }

    /// Liest einen einzelnen Wert als Text, z. B. "/api/thermostat/hc1/control/value".
    [[nodiscard]] ApiStatus readText(const char * path, char * out, size_t size);

    /// Liest JSON. Der Filter hält nur die benötigten Felder im RAM.
    [[nodiscard]] ApiStatus readJson(const char * path, const JsonDocument & filter, JsonDocument & out);

    /// Liest {"a":{...},"b":{...}} Eintrag für Eintrag und meldet jeden einzeln.
    using MemberHandler = void (*)(const char * key, JsonObjectConst value, void * context);
    [[nodiscard]] ApiStatus readMembers(const char * path, const JsonDocument & filter, MemberHandler handler, void * context);

    [[nodiscard]] ApiStatus writeNumber(const char * path, float value);
    [[nodiscard]] ApiStatus writeText(const char * path, const char * value);

  private:
    EmsEspRestClient(HttpTransport & transport, const char * apiKey, WritePolicy policy, bool singleCircuit, int)
        : transport_(transport)
        , apiKey_(apiKey)
        , policy_(policy)
        , singleCircuit_(singleCircuit) {
    }

    ApiStatus open(HttpMethod method, const char * path, const char * body);
    ApiStatus write(const char * path, const char * body);

    HttpTransport &   transport_;
    const char *      apiKey_; // gehört dem Aufrufer und muss länger leben als der Client
    const WritePolicy policy_;
    const bool        singleCircuit_;
    uint8_t           assignedCircuit_ = 0; // 0 = noch keiner
};

} // namespace core
