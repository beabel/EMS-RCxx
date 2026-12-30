/**
 * @file updater.h
 * Update aus den Releases auf GitHub. Ohne Arduino-Header, damit alles am PC testbar ist.
 *
 * Jeder Release enthält die Datei firmware.json (erzeugt scripts/build_release.py). Sie nennt je Board Datei, Größe
 * und MD5. Zwei Kanäle: die neueste reguläre Version und die Vorabversion im Release mit dem Tag "dev".
 */
#pragma once

#include <atomic>
#include <mutex>

#include "HttpTransport.h"
#include "app/firmware_receiver.h"

namespace app {

/// Holt eine Adresse per HTTPS mit geprüftem Zertifikat und folgt Weiterleitungen, die isUpdateUrl() erlaubt.
class Downloader {
  public:
    virtual ~Downloader()                            = default;
    virtual int                open(const char * url) = 0; ///< HTTP-Status oder <= 0 bei Netzwerkfehlern
    virtual size_t             size()                 = 0; ///< Content-Length, 0 = unbekannt
    virtual core::BodyReader & body()                 = 0; ///< gültig zwischen open() und close()
    virtual void               close()                = 0;
};

/// Nur https und nur Rechner von GitHub, auch nach einer Weiterleitung
bool isUpdateUrl(const char * url);

enum class Channel : uint8_t { Stable, Dev };
constexpr size_t kChannels = 2;

struct Release {
    char     version[24] = {}; ///< leer = kein Release für dieses Board
    char     date[11]    = {}; ///< JJJJ-MM-TT
    char     file[72]    = {};
    char     md5[33]     = {};
    uint32_t size        = 0;
};

enum class UpdatePhase : uint8_t {
    Idle,
    Checking,
    Downloading,
    Restarting,
    Preparing, ///< startet neu, um den Auftrag mit mehr freiem Speicher auszuführen
};
enum class UpdateJob : uint8_t { None, Check, Stable, Dev };
enum class UpdateError : uint8_t { None, Offline, NoRelease, Memory, Firmware };

struct UpdateState {
    UpdatePhase   phase    = UpdatePhase::Idle;
    UpdateError   error    = UpdateError::None;
    FirmwareError firmware = FirmwareError::None; ///< Grund bei UpdateError::Firmware
    bool          checked  = false;               ///< seit dem Start schon einmal nachgesehen
    uint8_t       percent  = 0;
    Release       releases[kChannels];
};

/// Ist Version a neuer als b? Eine Entwicklungsversion wie 0.2.0-dev.2 baut auf 0.2.0 auf und ist neuer als 0.2.0. Wie isNewer() in interface/src/version.ts
bool isNewer(const char * a, const char * b);

/// Kanal, der zur installierten Version gehört
Channel channelOf(const char * installed);

/// Gibt es etwas Neueres? Wer eine Vorabversion nutzt, bekommt auch eine neuere stabile angeboten, umgekehrt nicht.
bool findNewer(const UpdateState & state, const char * installed, Channel & out);

class Updater {
  public:
    /// @param repository "Besitzer/Name" auf GitHub
    Updater(Downloader & downloader, FirmwareTarget & target, const char * repository)
        : downloader_(downloader)
        , target_(target)
        , repository_(repository) {
    }
    virtual ~Updater() = default;

    // Aus jedem Task
    UpdateState state();
    /// false, wenn schon etwas läuft. "mayRestart" = bei zu wenig Speicher neu starten, statt Memory zu melden
    bool        requestCheck(bool mayRestart = true);
    bool        requestInstall(Channel channel);

    /// Nach einem Neustart weitermachen: erst den Stand von vorher übernehmen, dann den Auftrag wiederholen.
    void restore(const UpdateState & state);
    bool repeat(UpdateJob job);

    /// Nur eine Firmware auf einmal: Das Hochladen von Hand reserviert den Bereich ebenfalls.
    bool reserve();
    void release();
    bool busy() const {
        return busy_;
    }

    /// Arbeitet einen Auftrag ab und wartet dabei auf das Netz. Nur im eigenen Task.
    /// @return true, wenn die neue Firmware bereitliegt und neu gestartet werden soll
    bool run();

    const char * repository() const {
        return repository_;
    }

  protected:
    /// Startet den Task, der run() aufruft, oder ruft postpone() auf. false, wenn der Speicher nicht reicht.
    virtual bool launch() = 0;

    /// Der Auftrag läuft erst nach einem Neustart. Bis dahin ist alles Weitere gesperrt.
    void      postpone();
    bool      mayRestart() const {
        return mayRestart_;
    }
    UpdateJob job() const {
        return job_;
    }

  private:
    using Job = UpdateJob;

    bool        request(Job job, bool mayRestart = true);
    void        finish(UpdateError error, FirmwareError firmware = FirmwareError::None);
    UpdateError readRelease(Channel channel, Release & out);
    bool        install(Channel channel);

    Downloader &      downloader_;
    FirmwareTarget &  target_;
    const char *      repository_;
    std::atomic<bool> busy_{false};
    Job               job_        = Job::None; ///< gesetzt, bevor der Task startet
    bool              mayRestart_ = true;      ///< ebenso

    std::mutex  mutex_; ///< schützt state_
    UpdateState state_;
};

} // namespace app
