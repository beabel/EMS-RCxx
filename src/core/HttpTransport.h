#pragma once

#include <cstddef>

namespace core {

enum class HttpMethod { Get, Post };

/// Eine Anfrage an das Gateway. Der Pfad enthält nie Host oder Port, die kennt nur der Transport.
struct HttpRequest {
    HttpMethod   method;
    const char * path;   ///< z. B. "/api/thermostat/hc1/seltemp/value"
    const char * bearer; ///< API-Key ohne das Wort "Bearer". Darf nie ins Log.
    const char * body;   ///< JSON-Text oder nullptr
};

/// Liest den Antwort-Body stückweise. So muss er nie vollständig im RAM liegen.
/// Die beiden Methoden sind genau die, die ArduinoJson von einem eigenen Reader erwartet.
class BodyReader {
  public:
    virtual int    read()                                 = 0; ///< nächstes Byte oder -1 am Ende
    virtual size_t readBytes(char * buffer, size_t count) = 0;

  protected:
    ~BodyReader() = default;
};

/// Reicht höchstens "limit" Bytes weiter. Eine endlose Antwort endet damit wie eine abgerissene.
class LimitedReader final : public BodyReader {
  public:
    LimitedReader(BodyReader & in, size_t limit)
        : in_(in)
        , left_(limit) {
    }
    int read() override {
        const int c = left_ ? in_.read() : -1;
        left_ -= c >= 0;
        return c;
    }
    size_t readBytes(char * buffer, size_t count) override {
        const size_t n = in_.readBytes(buffer, count < left_ ? count : left_);
        left_ -= n;
        return n;
    }

  private:
    BodyReader & in_;
    size_t       left_;
};

/// HTTP-Schnittstelle. Auf dem ESP32 über den HTTP-Client, in Tests über das simulierte Gateway.
/// Eine Umsetzung darf Weiterleitungen (3xx) nicht folgen, sonst liefe eine Anfrage am Schreibschutz vorbei.
class HttpTransport {
  public:
    virtual ~HttpTransport() = default;

    /// Sendet die Anfrage und liefert den HTTP-Status, oder einen Wert <= 0 bei Netzwerkfehlern.
    virtual int          open(const HttpRequest & request) = 0;
    virtual BodyReader & body()                            = 0; ///< gültig zwischen open() und close()
    virtual void         close()                           = 0;
};

/// Kennzeichnet einen Transport, hinter dem keine echte Heizung hängt.
/// Nur damit lässt sich der Schreibschutz in einem Test-Build lockern (siehe EmsEspRestClient).
/// Niemals für eine Klasse verwenden, die ins Netzwerk sendet.
class SimulatedTransport : public HttpTransport {};

} // namespace core
