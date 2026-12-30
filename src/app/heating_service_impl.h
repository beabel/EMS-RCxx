/**
 * @file heating_service_impl.h
 * Fragt das Gateway ab und führt Aufträge aus. tick() läuft im Netzwerk-Task, die übrigen Methoden dürfen aus
 * jedem Task kommen und warten nie auf das Netz. Ohne Arduino-Header, damit alles am PC testbar ist.
 */
#pragma once

#include <atomic>
#include <mutex>

#include "app/heating_service.h"
#include "app/item_list.h"
#include "app/program_service.h"
#include "app/settings.h"
#include "app/wifi_flow.h"

namespace app {

class HeatingServiceImpl final : public HeatingService {
  public:
    static constexpr uint32_t kHomeMs       = 10 * 1000;
    static constexpr uint32_t kListMs       = 30 * 1000;
    static constexpr uint32_t kDiscoverMs   = 5 * 60 * 1000;
    static constexpr uint32_t kProgramMs    = 2 * 60 * 1000;
    static constexpr uint32_t kJobMs        = 1000;
    static constexpr uint32_t kAfterWriteMs = 2000; ///< so lange braucht der Regler, bis er den neuen Wert meldet
    static constexpr uint32_t kFirstRetryMs = 5 * 1000;
    static constexpr uint32_t kMaxRetryMs   = 30 * 1000;
    static constexpr uint32_t kReleaseMs    = 60 * 1000; ///< so lange wartet ein Gatewaywechsel auf die Jobs
    static constexpr size_t   kMaxJobs      = 4;
    static constexpr size_t   kMaxListBytes = core::kBuildSingleCircuit ? 24 * 1024 : 96 * 1024;

    HeatingServiceImpl(core::HttpTransport & transport, SettingsStore & store)
        : store_(store)
        , client_(transport, key_) {
    }
    /// Nur für Simulationen, siehe EmsEspRestClient
    HeatingServiceImpl(core::SimulatedTransport & transport, SettingsStore & store, core::WritePolicy policy, bool singleCircuit = false)
        : store_(store)
        , client_(transport, key_, policy, singleCircuit)
        , singleCircuit_(singleCircuit) {
    }

    /// Nur vor dem ersten tick() aufrufen.
    bool addJob(GatewayJob & job);

    /// Adresse des aktiven Gateways für den Transport. Der Zeiger bleibt gültig, der Inhalt ändert sich nur in tick().
    const char * gatewayHost() const {
        return host_;
    }

    void tick(uint32_t now, WifiPhase wifi);

    /// Uhrzeit des Gateways bei der letzten Erkennung, 0 = unbekannt. Nur im Netzwerk-Task direkt nach tick() lesen.
    uint32_t gatewayClock() const {
        return found_.clock;
    }

    /// Zeitserver des Gateways laut letzter gelungener Erkennung, leer = keiner. Nur im Netzwerk-Task lesen.
    const char * gatewayTimeServer() const {
        return timeServer_;
    }

    Link       link() override;
    HomeValues home() override;
    bool       system(core::SystemInfo & out) override;

    HomeValues  circuit(uint8_t hc) override;
    PlantValues plant() override;

    bool      program(Program which, WeekProgram & out) override;
    bool      circuitProgram(uint8_t hc, WeekProgram & out) override;
    ProgramService * programs() override {
        return &programJob_;
    }
    void      viewCircuit(uint8_t hc) override;
    void      openList(List list) override;
    ListState listState() override;
    uint32_t  listRevision() override;
    size_t    listSize() override;
    bool      item(size_t index, Item & out) override;
    bool      option(size_t index, uint8_t option, char * out, size_t size) override;

    bool            write(const char * device, const char * name, const char * text) override;
    bool            write(const char * device, const char * name, float value) override;
    WriteState      writeState() override;
    core::ApiStatus writeResult() override;

    uint32_t                localTime() override;
    core::CircuitAssignment assignment(uint8_t hc) override;

    void settingsChanged() override {
        reload_ = true;
    }

  private:
    /// Kleine Displays verwalten nur einen Heizkreis und sparen sich den Speicher für die übrigen.
    static constexpr uint8_t kCircuits = core::kBuildSingleCircuit ? 1 : core::kMaxHeatingCircuits;

    /// Einstellbarer Bereich der Wunschtemperatur
    struct TargetRange {
        float min      = NAN;
        float max      = NAN;
        bool  writable = false;
        float endTemporary = NAN; ///< siehe HomeValues::endTemporary
    };
    struct Home {
        HomeValues values;
        bool       known = false;
    };
    struct Order {
        char  device[16];
        char  name[40];
        char  text[80];
        float value;
        bool  isText;
    };
    struct Source {
        const char * device;
        const char * circuit; ///< nullptr = ganzes Gerät
    };

    bool applySettings(uint32_t now, WifiPhase wifi);
    void connect(uint32_t now);
    bool check(core::ApiStatus status, uint32_t now);
    void lose(Link reason, uint32_t now);
    void setLink(Link link);
    void readRange(uint32_t now);
    void pollHome(uint32_t now);
    bool readProgram(uint32_t now);
    void readWeek(const char * circuit, const char * command, WeekProgram & out, bool & known, uint32_t & at, uint32_t now);
    bool managed(uint8_t hc) const;
    void clearHome();
    void readCircuitValues(uint8_t hc, JsonObjectConst circuit, HomeValues & values);
    static size_t slot(uint8_t hc) {
        return kCircuits == 1 ? 0 : hc - 1u;
    }
    void programsWritten(uint32_t now);
    void execute(uint32_t now);
    bool order(const char * device, const char * name, const char * text, float value);
    void stepList(uint32_t now);
    bool listSource(List list, uint8_t step, Source & out) const;
    void readNextAssignment(uint32_t now);
    void runJobs(uint32_t now);

    static void onListEntity(const core::EntityInfo & entity, void * context);
    static bool onListKnown(const char * name, const char * value, void * context);

    // Nur im Netzwerk-Task
    SettingsStore &        store_;
    char                   host_[sizeof(Settings::gatewayHost)] = {};
    char                   key_[sizeof(Settings::gatewayKey)]   = {};
    core::EmsEspRestClient client_;
    const bool             singleCircuit_ = core::kBuildSingleCircuit;
    GatewayJob *           jobs_[kMaxJobs] = {};
    size_t                 jobCount_       = 0;
    Settings               next_;
    bool                   started_        = false;
    bool                   changing_       = false; ///< next_ wartet darauf, dass die Jobs fertig werden
    uint32_t               changingSince_  = 0;
    uint8_t                wantedCircuit_  = 0; ///< laut Einstellungen
    uint8_t                circuit_        = 0; ///< tatsächlich benutzt
    WifiPhase              wifi_           = WifiPhase::NotConfigured;
    uint8_t                failures_       = 0;
    uint32_t               retryMs_        = kFirstRetryMs;
    uint32_t               retryAt_        = 0;
    uint32_t               homeAt_         = 0;
    uint32_t               listAt_         = 0;
    uint32_t               discoverAt_     = 0;
    uint32_t               programAt_[2]   = {}; ///< Warmwasser, Zirkulation
    uint32_t               weekAt_[kCircuits] = {};
    uint32_t               jobAt_          = 0;
    uint8_t                rangeNext_      = 0; ///< nächster Heizkreis, dessen Bereich zu lesen ist, 0 = fertig
    uint8_t                assignmentNext_ = 0; ///< nächster zu prüfender Heizkreis, 0 = fertig
    core::SystemInfo       found_{};
    char                   timeServer_[sizeof(core::SystemInfo::timeServer)] = {};
    TargetRange            ranges_[kCircuits];
    ItemList               building_;
    bool                   buildFull_      = false;
    uint8_t                buildStep_      = 0; ///< 0 = es wird gerade nichts aufgebaut
    uint32_t               buildRequest_   = 0;
    List                   buildList_      = List::None;
    char                   buildCircuit_[4] = {};

    ProgramJob programJob_;

    std::atomic<bool> reload_{true};

    // Ab hier nur unter Sperre
    std::mutex              mutex_;
    Link                    link_ = Link::NotConfigured;
    Home                    homes_[kCircuits];
    HomeValues              common_; ///< Werte, die nicht vom Heizkreis abhängen
    PlantValues             plant_;
    WeekProgram             weeks_[kCircuits];
    bool                    weekKnown_[kCircuits] = {};
    WeekProgram             programs_[2]; ///< Warmwasser, Zirkulation
    bool                    programKnown_[2] = {};
    uint8_t                 mainCircuit_ = 0; ///< circuit_ für andere Tasks
    uint8_t                 view_        = 0; ///< laut viewCircuit()
    uint8_t                 opened_      = 0; ///< Heizkreis der offenen Liste
    core::SystemInfo        system_{};
    bool                    systemKnown_ = false;
    core::CircuitAssignment assignments_[core::kMaxHeatingCircuits] = {};
    List                    list_        = List::None;
    ListState               listState_   = ListState::Empty;
    uint32_t                listRequest_ = 0; ///< zählt openList()
    uint32_t                revision_    = 0;
    ItemList                items_;
    Order                   order_{};
    WriteState              writeState_  = WriteState::Idle;
    core::ApiStatus         writeResult_ = core::ApiStatus::Ok;
};

} // namespace app
