#pragma once

#include <cstdint>

#include "HeatCurveReader.h"

namespace core {

/// Vorschlag für die Oberfläche. Das Display schreibt ihn nicht, eingestellt wird am Regler.
struct CurveAdvice {
    enum class Status : uint8_t {
        Collecting,    ///< noch zu wenige brauchbare Nächte, siehe nights
        Fits,          ///< Kurve passt
        Suggest,       ///< "value" von "current" auf "proposed" ändern
        Unclear,       ///< die Nächte widersprechen sich
        LimitReached,  ///< weitere Änderung nur nach Prüfung von Hand
        NotAdjustable, ///< Abweichung erkannt, aber der passende Wert fehlt bei diesem Regler
        Resting,       ///< Lernen nicht möglich, siehe reason
        NeedsCold,     ///< raumgeführt: Es war noch nicht kalt genug, um auf den kältesten Tag zu schließen
        SwitchCurve,   ///< raumgeführt: Diese Kurve passt, falls jemand auf außentemperaturgeführt umstellt
    };
    /// Bei raumgeführter Regelung steht immer RoomControlled darin, auch während gesammelt wird. Die Oberfläche
    /// muss dann zeigen, dass die Kurve im Moment nicht wirkt.
    enum class Reason : uint8_t { None, RoomControlled, OtherControlMode, HeatingOff, NoCurveValues };
    enum class Value : uint8_t { None, Offset, Design };

    Status  status   = Status::Collecting;
    Reason  reason   = Reason::None;
    Value   value    = Value::None;
    float   current  = NAN;
    float   proposed = NAN;
    float   offset   = NAN; ///< nur bei SwitchCurve: Verschiebung, zu der "proposed" gehört
    uint8_t nights   = 0;   ///< ausgewertete Nächte
    float   needCold = NAN; ///< fehlende Raumwärme in der kältesten Nacht in K, negativ = zu warm
    float   needMild = NAN; ///< dasselbe in der mildesten Nacht
};

/// Lernt aus ruhigen Nachtstunden, ob die Heizkurve des Reglers zum Haus passt. Rechnet nur, sendet nichts.
/// Ein Objekt je Heizkreis.
class HeatCurveLearner {
  public:
    static constexpr uint8_t  kMaxNights   = 14;
    static constexpr uint8_t  kMinNights   = 5;
    static constexpr uint32_t kIntervalSec = 5 * 60;

    struct Night {
        uint16_t day;      ///< Tage seit 1970, gezählt von Mittag bis Mittag
        int16_t  need;     ///< fehlende Raumwärme in 1/100 K, raumgeführt die Steilheit in 1/1000
        int16_t  outdoor;  ///< in 1/10 °C
    };

    /// Alles, was einen Neustart überdauern muss. Die Oberfläche speichert es, wenn takeChanged() true liefert.
    struct State {
        static constexpr uint16_t kVersion = 1;

        uint16_t  version    = kVersion;
        bool      known      = false; ///< false, solange noch keine Kurve gelesen wurde
        bool      floor      = false;
        CurveMode mode       = CurveMode::Unknown;
        uint8_t   count      = 0;
        uint16_t  skipUntil  = 0;   ///< bis zu diesem Tag wirkt eine Änderung noch nach
        float     design     = NAN; ///< Kurve, zu der die Nächte gehören
        float     offset     = NAN;
        float     baseDesign = NAN; ///< zuletzt von Hand gewählte Kurve, Bezug für die Grenzen
        float     baseOffset = NAN;
        Night     nights[kMaxNights]{};
    };

    /// Vor dem ersten update() aufrufen. Ein fremder oder beschädigter Stand wird verworfen.
    void restore(const State & state);

    const State & state() const {
        return state_;
    }
    /// true, wenn sich state() seit dem letzten Aufruf geändert hat, höchstens etwa einmal am Tag.
    bool takeChanged();

    /// Nach jedem Lesen aufrufen, am besten alle 5 Minuten. "localTime" ist die Ortszeit in Sekunden seit 1970,
    /// 0 solange die Uhr nicht gestellt ist. "room" ist der eigene Sensor oder reading.room.
    void update(uint32_t localTime, float room, const HeatCurveReading & reading);

    CurveAdvice advice() const;

  private:
    static constexpr uint8_t kWindow = 72; // 6 Stunden

    CurveAdvice switchAdvice() const;

    bool followSettings(const HeatCurveReading & reading, uint16_t day);
    void closeNight();
    bool isCooling(uint32_t localTime, float room, float target);
    void prune(uint16_t day);

    State            state_;
    HeatCurveReading last_;
    bool             changed_ = false;

    int16_t  window_[kWindow]{}; // Raumtemperatur in 1/100 °C
    uint8_t  windowCount_   = 0;
    uint8_t  windowNext_    = 0;
    int16_t  windowTarget_  = 0;
    uint32_t lastSample_    = 0;
    float    lastTarget_    = NAN;
    uint32_t coolingUntil_  = 0; // bis dahin kühlt der Raum nach einer Absenkung womöglich noch aus
    bool     coolingKnown_  = false;
    uint8_t  settingsVotes_ = 0;
    float    voteDesign_    = NAN;
    float    voteOffset_    = NAN;

    uint16_t nightDay_     = 0; // laufende Nacht
    uint16_t nightCount_   = 0;
    float    nightNeed_    = 0;
    float    nightOutdoor_ = 0;
};

} // namespace core
