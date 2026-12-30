/**
 * @file web_api.h
 * Endpunkte der Weboberfläche samt Anmeldung. Ohne Arduino- und Netzwerkcode, damit alles am PC testbar ist.
 *
 * WLAN-Passwort, API-Key, Einrichtungscode, Webpasswort und PIN verlassen das Gerät nie, es gibt nur "gesetzt" ja oder nein.
 */
#pragma once

#include <ArduinoJson.h>

#include <atomic>
#include <memory>
#include <string>

#include "app/curve_service.h"
#include "app/heating_service.h"
#include "app/network.h"
#include "app/remote_service.h"
#include "app/settings.h"
#include "app/updater.h"
#include "hal/board.h"

namespace web {

/// Was die Endpunkte vom Gerät brauchen
class Platform {
  public:
    static constexpr size_t   kHashSize      = 32;

    virtual ~Platform() = default;

    virtual void     random(uint8_t * out, size_t size) = 0; ///< kryptografisch brauchbarer Zufall
    /// Langsame Prüfsumme (PBKDF2) eines Passworts
    virtual bool     hash(const char * password, const char * salt, uint8_t (&out)[kHashSize]) = 0;
    virtual uint32_t now()                              = 0; ///< Millisekunden seit dem Start
    virtual uint32_t freeHeap()                         = 0;
    virtual void     restart()                          = 0; ///< darf erst nach der Antwort neu starten
};

/// Zustand des eigenen Raumsensors
struct RoomReading {
    float        temperature = NAN; ///< °C, NAN = kein gültiger Wert
    float        humidity    = NAN; ///< %, NAN = kein gültiger Wert oder Sensor ohne Feuchte
    const char * health      = "off"; ///< off, notFound, ok, failed oder implausible
    const char * model       = ""; ///< erkannte Bauart
    const char * use         = "display"; ///< display (nur Anzeige), heating (meldet als profile), checking (Regler hat es noch nicht angenommen), failed (endete von selbst) oder busy
    char         profile[16] = {}; ///< Raumgerät, als das sich das Display meldet, z. B. "RC100H"
};
/// Trägt use und profile ein. nullptr: kein Fernthermostat
void addSensorUse(RoomReading & out, app::RemoteService * remote);
using RoomSource = RoomReading (*)(); ///< aus jedem Task erlaubt

struct Request {
    bool         post;
    const char * path;   ///< ohne Abfrageteil, z. B. "/api/status"
    const char * host;   ///< Kopfzeile Host, "" wenn sie fehlt
    const char * origin; ///< Kopfzeile Origin, "" wenn sie fehlt
    const char * cookie; ///< Kopfzeile Cookie, "" wenn sie fehlt
    const char * body;   ///< "" ohne Inhalt
};

struct Response {
    int         status = 200;
    std::string body; ///< JSON
    std::string cookie; ///< Kopfzeile Set-Cookie, leer = keine
};

/// Kennung für die Weboberfläche, "" bei None
const char * firmwareErrorName(app::FirmwareError error);

class WebApi {
  public:
    static constexpr size_t   kMaxBody       = 1024;
    static constexpr size_t   kMinPassword   = 8;
    static constexpr size_t   kMaxPassword   = 64;
    static constexpr uint8_t  kSessions      = 3;
    static constexpr uint32_t kSessionMs     = 60 * 60 * 1000; ///< Abmeldung nach einer Stunde ohne Anfrage
    static constexpr uint8_t  kLoginAttempts = 5;
    static constexpr uint32_t kLoginLockMs   = 60 * 1000;

    WebApi(app::SettingsStore & settings, app::HeatingService & heating, app::NetworkService & network, app::CurveService & curve,
           app::Updater & updater, RoomSource room, Platform & platform, const hal::BoardCapabilities & board)
        : settings_(settings)
        , heating_(heating)
        , network_(network)
        , curve_(curve)
        , updater_(updater)
        , room_(room)
        , platform_(platform)
        , board_(board) {
    }

    /// Nur aus dem Task des Webservers
    void handle(const Request & request, Response & response);

    /// Prüft Herkunft und Anmeldung einer ändernden Anfrage, deren Inhalt nicht über handle() läuft (Firmware).
    /// @return 200, 401 oder 403
    int authorizeUpload(const Request & request);

    /// Aus loop(): meldet gespeicherte Einstellungen weiter. true, wenn sich etwas geändert hat.
    bool update();

  private:
    struct Session {
        char     token[33] = {};
        uint32_t usedAt    = 0;
    };

    bool sameOrigin(const Request & request) const;
    bool loggedIn(const char * cookie);
    int  sessionIndex(const char * cookie);
    int  checkPassword(const app::Settings & settings, const char * password, JsonDocument & out);
    bool passwordMatches(const app::Settings & settings, const char * password);

    std::unique_ptr<app::Settings> loadSettings();

    void   startSession(bool stay, std::string & cookie);
    Session & addSession(const char * token);
    void   dropStaleSessions(const app::Settings & settings);
    int login(JsonDocument & in, JsonDocument & out, std::string & cookie);
    int logout(const Request & request, JsonDocument & out, std::string & cookie);
    int changePassword(const Request & request, JsonDocument & in, JsonDocument & out);
    int status(JsonDocument & out);
    void writeOverview(JsonObject out, const core::SystemInfo & info, const app::Settings & settings);
    int readSettings(JsonDocument & out);
    int writeSettings(JsonDocument & in, JsonDocument & out);
    int readNetworks(JsonDocument & out);
    int readUpdate(JsonDocument & out);
    int installUpdate(JsonDocument & in, JsonDocument & out);

    app::SettingsStore &           settings_;
    app::HeatingService &          heating_;
    app::NetworkService &          network_;
    app::CurveService &            curve_;
    app::Updater &                 updater_;
    const RoomSource               room_;
    Platform &                     platform_;
    const hal::BoardCapabilities & board_;

    // Nur im Task des Webservers
    Session  sessions_[kSessions];
    char     access_[sizeof(app::Settings::setupCode) + sizeof(app::Settings::webPassword)] = {}; ///< Zugangsdaten, zu denen sessions_ gehört
    uint8_t  failedLogins_ = 0;
    uint32_t lockedAt_     = 0;

    std::atomic<bool> settingsChanged_{false};
};

} // namespace web
