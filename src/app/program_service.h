/**
 * @file program_service.h
 * Zeitprogramme laden und speichern, für Display und Weboberfläche. Läuft im Hintergrund: Jeder Schaltpunkt ist ein eigener
 * Auftrag an das Gateway, und manche Regler zeigen ihr Programm nur Punkt für Punkt. Keine Methode wartet auf das Netz.
 */
#pragma once

#include <mutex>

#include "EmsEspRestClient.h"
#include "app/heat_plan.h"

namespace app {

/// Ist der Zeitpunkt erreicht? Der Überlauf des Millisekundenzählers nach 49 Tagen stört nicht.
inline bool due(uint32_t now, uint32_t at) {
    return static_cast<int32_t>(now - at) >= 0;
}

struct ProgramId {
    enum class Kind : uint8_t {
        Main,
        Second,      ///< RC35 und Verwandte: "Eigen 2"
        Circulation, ///< nur bei hc = 0
    };
    static constexpr uint8_t kCount = 18;

    uint8_t hc   = 0; ///< 0 = Warmwasser
    Kind    kind = Kind::Main;

    bool operator==(const ProgramId & other) const {
        return hc == other.hc && kind == other.kind;
    }
    uint8_t index() const { ///< 0 bis 15: Heizkreise, danach Warmwasser und Zirkulation
        return static_cast<uint8_t>(hc ? (hc - 1) * 2 + (kind == Kind::Second) : 16 + (kind == Kind::Circulation));
    }
    static ProgramId at(uint8_t index);
};

/// Programm zum Namen einer Entität, z. B. "hc2.switchtime1". false, wenn es keines ist.
bool programOf(const char * entity, ProgramId & out);

struct ProgramState {
    enum class Load : uint8_t { None, Loading, Ready, Failed };
    enum class Save : uint8_t { None, Running, Done, Failed };

    ProgramId       id;
    Load            load  = Load::None;
    Save            save  = Save::None;
    uint8_t         done  = 0; ///< Fortschritt beim Laden oder Speichern
    uint8_t         total = 0; ///< 0 = unbekannt
    core::ApiStatus error = core::ApiStatus::Ok; ///< Grund bei Failed
    uint32_t        revision = 0; ///< ändert sich mit jedem neu gelesenen oder gespeicherten Programm
    uint32_t        saves    = 0; ///< zählt beendete Speichervorgänge
};

enum class SaveResult : uint8_t { Started, Unchanged, Busy, NotLoaded, ReadOnly, Invalid, TooMany };

class ProgramService {
  public:
    virtual ~ProgramService() = default;

    /// Bit je Programm, das der Regler hat, siehe ProgramId::index(). Ohne Zirkulation, wenn sie auf "Aus" steht. 0, solange es niemand gelesen hat.
    virtual uint32_t available() = 0;

    /// Lädt ein Programm. Es liegt immer nur eines im RAM. false, solange ein anderes gespeichert wird.
    virtual bool         open(ProgramId id)          = 0;
    virtual ProgramState state()                     = 0;
    virtual bool         points(ProgramPoints & out) = 0; ///< false, solange nichts geladen ist

    /// Speichert die Unterschiede zum geladenen Programm.
    virtual SaveResult save(ProgramId id, const HeatPlan & plan) = 0;
};

class ProgramJob final : public ProgramService {
  public:
    static constexpr uint32_t kRetryMs    = 1000;
    static constexpr uint32_t kPauseMs    = 20 * 1000; ///< Das Gateway zählt Änderungen je Minute
    static constexpr uint32_t kFreshMs    = 10 * 1000;
    static constexpr uint32_t kFreshSlowMs = 10 * 60 * 1000; ///< Punkt für Punkt gelesen, das dauert
    static constexpr uint32_t kStaleMs    = 60 * 1000; ///< so lange nach einer Unterbrechung wird nicht weitergeschrieben
    static constexpr uint32_t kScanMs     = 5 * 60 * 1000;
    static constexpr uint8_t  kMaxWaits   = 6;  ///< Pausen ohne einen einzigen Erfolg dazwischen
    static constexpr uint8_t  kMaxTries   = 20;

    uint32_t     available() override;
    bool         open(ProgramId id) override;
    ProgramState state() override;
    bool         points(ProgramPoints & out) override;
    SaveResult   save(ProgramId id, const HeatPlan & plan) override;

    // --- Netzwerk-Task ---

    /// Höchstens ein Auftrag. false, wenn nichts zu tun war. saved: Ein Schaltpunkt wurde gerade geschrieben.
    bool step(core::EmsEspRestClient & client, uint32_t now, bool & saved);
    /// Anderes Gateway oder anderer Heizkreis: alles vergessen
    void reset();
    /// Die Zirkulation wurde umgestellt: available() bald auffrischen
    void rescan(uint32_t at) {
        scanAt_ = at;
    }

  private:
    enum class Step : uint8_t { Idle, Week, First, Select, Read };

    void path(const char * command, char * out, size_t size) const;
    const char * entity() const;
    void scan(core::EmsEspRestClient & client, uint32_t now);
    void load(core::EmsEspRestClient & client, uint32_t now);
    void loadWeek(core::EmsEspRestClient & client, uint32_t now);
    void write(core::EmsEspRestClient & client, uint32_t now, bool & saved);
    void again(core::ApiStatus status, uint32_t now); ///< später noch einmal, nach zu vielen Versuchen nicht mehr
    void fail(core::ApiStatus status);
    void finish(ProgramPoints & points, bool slow, uint32_t now);

    // Nur im Netzwerk-Task
    Step          step_   = Step::Idle;
    ProgramId     id_;
    ProgramPoints reading_;
    uint8_t       next_   = 0;
    uint8_t       tries_  = 0;
    uint8_t       waits_  = 0;
    uint32_t      at_     = 0; ///< nächster Versuch
    uint32_t      ranAt_  = 0;
    uint32_t      scanAt_ = 0;

    // Ab hier nur unter Sperre
    std::mutex    mutex_;
    bool          request_   = false; ///< open() wartet auf den Netzwerk-Task
    bool          wantScan_  = false;
    uint32_t      available_ = 0;
    uint32_t      first_     = 0; ///< Bit je Programm, dessen Entität "switchtime1" heißt
    ProgramState  state_;
    ProgramPoints stored_;
    ProgramPoints target_;
    bool          slow_     = false;
    uint32_t      loadedAt_ = 0;
    uint32_t      now_      = 0;
    uint8_t       order_[ProgramPoints::kPoints] = {};
};

} // namespace app
