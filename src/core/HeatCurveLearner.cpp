#include "HeatCurveLearner.h"

#include <algorithm>
#include <cmath>

namespace core {
namespace {

using std::isnan;

constexpr uint32_t kDay = 24 * 60 * 60;

// Nur Stunden ohne Sonne zählen, sie würde den Raum am Regler vorbei erwärmen.
constexpr uint32_t kNightFrom = 21;
constexpr uint32_t kNightTo   = 6;

// So lange muss der Raum ruhig sein, bevor gezählt wird. Fußboden speichert viel länger nach.
constexpr uint8_t kSteadyRadiator = 36; // 3 Stunden
constexpr uint8_t kSteadyFloor    = 72; // 6 Stunden
constexpr float   kSteadyRange    = 0.3f;

constexpr uint32_t kCoolingSec    = 36 * 60 * 60; // länger als ein Tag, sonst zählte jede Nacht einer täglichen Absenkung
constexpr uint16_t kMinSamples    = 12;    // 1 Stunde je Nacht
constexpr uint16_t kMaxAgeDays    = 28;
constexpr float    kMaxOutdoor    = 14.0f; // darüber sagt eine Abweichung kaum etwas über die Kurve
constexpr float    kTolerance     = 0.3f;  // K im Raum
constexpr float    kMinSpread     = 5.0f;  // K außen, um Steilheit und Verschiebung zu unterscheiden
constexpr uint8_t  kVotes         = 3;
constexpr float    kFlowPerRoom   = 2.0f;  // grob: 1 K im Raum braucht 2 K im Vorlauf

// Raumgeführt: passende Kurve für eine Umstellung
constexpr float kNormRoom       = 21.0f; // für dieses Raum-Soll gilt die Auslegungstemperatur
constexpr float kFlowTolerance  = 3.0f;  // K im Vorlauf
constexpr float kMinColdPart    = 0.5f;  // so nah muss die kälteste Nacht dem kältesten Tag der Kurve kommen
constexpr float kMinRoomOutdoor = 5.0f;

constexpr float kStep          = 1.0f;
constexpr float kMaxOffsetDiff = 3.0f;
constexpr float kMaxDesignDiff = 5.0f;

bool same(float a, float b) {
    return (isnan(a) && isnan(b)) || std::fabs(a - b) < 0.25f;
}

float median(float * values, size_t count) {
    std::sort(values, values + count);
    return count % 2 ? values[count / 2] : (values[count / 2 - 1] + values[count / 2]) / 2;
}

bool within(float value, float low, float high) {
    return value >= low - 0.01f && value <= high + 0.01f;
}

/// Krümmung der Kurve. Schätzung aus docs/Heat-Curve.md von EMS-ESP, der Hersteller nennt die Formel nicht:
/// Vorlauf = Raum + (Auslegung - 21) * ((Raum - Außen) / (21 - kälteste Außentemperatur)) ^ (1 / n)
float bend(float difference, bool floor) {
    return std::pow(difference, 1.0f / (floor ? 1.1f : 1.15f));
}

} // namespace

void HeatCurveLearner::restore(const State & state) {
    if (state.version == State::kVersion && state.count <= kMaxNights) {
        state_ = state;
    }
}

bool HeatCurveLearner::takeChanged() {
    const bool changed = changed_;
    changed_           = false;
    return changed;
}

// Gelernt wird immer für genau eine Kurve. Ändert sie jemand, beginnt das Sammeln neu.
bool HeatCurveLearner::followSettings(const HeatCurveReading & reading, uint16_t day) {
    if (state_.known && state_.mode == reading.mode && state_.floor == reading.floor && same(state_.design, reading.design)
        && same(state_.offset, reading.offset)) {
        settingsVotes_ = 0;
        return true;
    }
    // Nach einem Neustart meldet das Gateway kurz falsche oder keine Werte. Erst mehrmals dasselbe gilt.
    if (settingsVotes_ == 0 || !same(voteDesign_, reading.design) || !same(voteOffset_, reading.offset)) {
        settingsVotes_ = 0;
        voteDesign_    = reading.design;
        voteOffset_    = reading.offset;
    }
    if (++settingsVotes_ < kVotes) {
        return false;
    }
    settingsVotes_ = 0;

    // Wurde genau unser Vorschlag eingestellt, bleibt der alte Bezug, sonst wüchsen die Grenzen mit jedem Schritt mit.
    const CurveAdvice given    = advice();
    const bool        offset   = given.value == CurveAdvice::Value::Offset;
    const bool        followed = given.status == CurveAdvice::Status::Suggest && state_.mode == reading.mode
                          && same(reading.offset, offset ? given.proposed : state_.offset) && same(reading.design, offset ? state_.design : given.proposed);
    const bool first = !state_.known;
    if (!followed) {
        state_.baseDesign = reading.design;
        state_.baseOffset = reading.offset;
    }
    state_.known     = true;
    state_.mode      = reading.mode;
    state_.floor     = reading.floor;
    state_.design    = reading.design;
    state_.offset    = reading.offset;
    state_.count     = 0;
    state_.skipUntil = first ? 0 : static_cast<uint16_t>(day + (reading.floor ? 1 : 0));
    nightCount_      = 0;
    windowCount_     = 0;
    changed_         = true;
    return true;
}

void HeatCurveLearner::closeNight() {
    if (nightCount_ >= kMinSamples && nightDay_ > state_.skipUntil) {
        if (state_.count == kMaxNights) {
            std::copy(state_.nights + 1, state_.nights + kMaxNights, state_.nights);
            state_.count--;
        }
        state_.nights[state_.count++] = {nightDay_,
                                         static_cast<int16_t>(std::lround(nightNeed_ / nightCount_ * 100)),
                                         static_cast<int16_t>(std::lround(nightOutdoor_ / nightCount_ * 10))};
        changed_ = true;
    }
    nightCount_   = 0;
    nightNeed_    = 0;
    nightOutdoor_ = 0;
}

void HeatCurveLearner::prune(uint16_t day) {
    // Auch Nächte aus der Zukunft fallen heraus, sie stammen von einer falsch gestellten Uhr.
    Night * end = std::remove_if(state_.nights, state_.nights + state_.count, [day](const Night & night) {
        return night.day > day || day - night.day > kMaxAgeDays;
    });
    const auto count = static_cast<uint8_t>(end - state_.nights);
    if (count != state_.count) {
        state_.count = count;
        changed_     = true;
    }
    if (state_.skipUntil > day + 1) {
        state_.skipUntil = day;
    }
}

/// Kühlt der Raum nach einer Absenkung noch aus? Gut gedämmte Häuser verlieren so langsam Wärme, dass die Temperatur
/// ruhig aussieht. Der Raum ist dann wärmer als das Soll, obwohl die Kurve stimmt.
bool HeatCurveLearner::isCooling(uint32_t localTime, float room, float target) {
    if (!(target > 0)) {
        return true;
    }
    if (!coolingKnown_ || target < lastTarget_ - 0.25f) { // nach einem Neustart ist unbekannt, was vorher galt
        coolingKnown_ = true;
        coolingUntil_ = localTime + kCoolingSec;
    } else if (target > lastTarget_ + 0.25f) {
        coolingUntil_ = localTime;
    }
    lastTarget_ = target;
    if (coolingUntil_ > localTime + kCoolingSec) { // die Uhr wurde zurückgestellt
        coolingUntil_ = localTime + kCoolingSec;
    }
    if (room > 0 && room <= target + kTolerance) { // angekommen
        coolingUntil_ = localTime;
    }
    return coolingUntil_ > localTime;
}

void HeatCurveLearner::update(uint32_t localTime, float room, const HeatCurveReading & reading) {
    if (localTime < kDay) {
        return;
    }
    // Sekunden zurück oder nach vorn (Zeitabgleich, Sommerzeit) unterbrechen nur die Ruhephase.
    const uint32_t elapsed = localTime - lastSample_;
    if (localTime >= lastSample_ && elapsed < kIntervalSec - 10) {
        return;
    }
    if (localTime < lastSample_ || elapsed > 3 * kIntervalSec) {
        windowCount_ = 0;
    }
    lastSample_ = localTime;
    last_       = reading;

    const auto     day  = static_cast<uint16_t>((localTime - kDay / 2) / kDay);
    const uint32_t hour = localTime % kDay / 3600;
    const bool     dark = hour >= kNightFrom || hour < kNightTo;
    if (nightCount_ > 0 && (day != nightDay_ || !dark)) {
        closeNight();
    }
    prune(day);

    const bool cooling = isCooling(localTime, room, reading.roomTarget);
    if (!followSettings(reading, day)) {
        windowCount_ = 0;
        return;
    }

    // Ein Vergleich mit NAN ist immer falsch: Fehlt ein Messwert, wird nicht gelernt, eine fehlende Grenze stört nicht.
    const bool heating = reading.flowTarget > 0 && !(reading.flowTarget >= reading.maxFlow) && !(reading.flowTarget <= reading.minFlow);
    const bool usable  = heating && !cooling && !reading.boost && room > 0 && room < 50 && reading.roomTarget > 0 && reading.outdoor < kMaxOutdoor;
    const auto target  = static_cast<int16_t>(usable ? std::lround(reading.roomTarget * 10) : 0);
    if (!usable || target != windowTarget_) {
        windowCount_  = 0;
        windowTarget_ = target;
        if (!usable) {
            return;
        }
    }
    window_[windowNext_] = static_cast<int16_t>(std::lround(room * 100));
    windowNext_          = static_cast<uint8_t>((windowNext_ + 1) % kWindow);
    windowCount_         = std::min<uint8_t>(windowCount_ + 1, kWindow);

    const uint8_t steady = reading.floor ? kSteadyFloor : kSteadyRadiator;
    if (!dark || windowCount_ < steady) {
        return;
    }
    int16_t low = INT16_MAX, high = INT16_MIN;
    for (uint8_t i = 1; i <= steady; i++) {
        const int16_t value = window_[(windowNext_ + kWindow - i) % kWindow];
        low                 = std::min(low, value);
        high                = std::max(high, value);
    }
    if (high - low > std::lround(kSteadyRange * 100)) {
        return;
    }

    float need;
    if (reading.mode == CurveMode::Room) {
        // Der Regler findet den nötigen Vorlauf selbst. Gemerkt wird die Steilheit der Kurve durch diesen Punkt.
        const float difference = reading.roomTarget - reading.outdoor;
        if (difference < kMinRoomOutdoor) {
            return;
        }
        const float flow = reading.flowTarget + (reading.roomTarget - room) * kFlowPerRoom;
        need             = std::fmin(std::fmax((flow - reading.roomTarget) / bend(difference, reading.floor), 0.0f), 30.0f) * 10;
    } else {
        // Hält der Regler den Raum nur mit einer Korrektur am Vorlauf, fehlt diese der Kurve.
        const float corrected = isnan(reading.roomControl) ? 0 : reading.roomControl / kFlowPerRoom;
        need                  = reading.roomTarget - room + corrected;
    }
    nightDay_ = day;
    nightCount_++;
    nightNeed_ += need;
    nightOutdoor_ += reading.outdoor;
}

CurveAdvice HeatCurveLearner::switchAdvice() const {
    using Status = CurveAdvice::Status;

    CurveAdvice out;
    out.nights        = state_.count;
    out.reason        = CurveAdvice::Reason::RoomControlled;
    const float range = kNormRoom - last_.minOutdoor;
    if (isnan(state_.design) || !(range >= 10)) { // ohne diese Werte lässt sich keine Kurve angeben
        out.status = Status::Resting;
        return out;
    }
    const uint8_t n = state_.count;
    if (n < kMinNights) {
        return out;
    }
    float work[kMaxNights], coldest = kMaxOutdoor;
    for (uint8_t i = 0; i < n; i++) {
        work[i] = state_.nights[i].need / 1000.0f;
        coldest = std::fmin(coldest, state_.nights[i].outdoor / 10.0f);
    }
    if (kNormRoom - coldest < range * kMinColdPart) {
        out.status = Status::NeedsCold;
        return out;
    }
    const float steepness = median(work, n);
    uint8_t     agreeing  = 0;
    for (uint8_t i = 0; i < n; i++) {
        const float error = (state_.nights[i].need / 1000.0f - steepness) * bend(kNormRoom - state_.nights[i].outdoor / 10.0f, state_.floor);
        agreeing += std::fabs(error) <= kFlowTolerance;
    }
    if (agreeing * 3 < n * 2) {
        out.status = Status::Unclear;
        return out;
    }
    out.value        = CurveAdvice::Value::Design;
    out.current      = state_.design;
    out.proposed     = std::round(kNormRoom + steepness * bend(range, state_.floor));
    out.offset       = isnan(state_.offset) ? NAN : 0.0f;
    const float low  = std::fmax(30.0f, last_.designMin);
    const float high = std::fmin(std::fmin(state_.floor ? 60.0f : 90.0f, last_.designMax), last_.maxFlow);
    out.status       = within(out.proposed, low, high) ? Status::SwitchCurve : Status::LimitReached;
    return out;
}

CurveAdvice HeatCurveLearner::advice() const {
    using Status = CurveAdvice::Status;
    using Reason = CurveAdvice::Reason;
    using Value  = CurveAdvice::Value;

    CurveAdvice out;
    out.nights = state_.count;
    if (!state_.known) {
        return out;
    }
    if (state_.mode == CurveMode::Room) {
        return switchAdvice();
    }
    const bool hasDesign = !isnan(state_.design);
    const bool hasOffset = !isnan(state_.offset);
    out.reason           = state_.mode == CurveMode::Other ? Reason::OtherControlMode
                           : state_.mode == CurveMode::Off ? Reason::HeatingOff
                           : !hasDesign && !hasOffset      ? Reason::NoCurveValues
                                                           : Reason::None;
    if (out.reason != Reason::None) {
        out.status = Status::Resting;
        return out;
    }
    const uint8_t n = state_.count;
    if (n < kMinNights) {
        return out;
    }

    // Gerade durch die Nächte: fehlende Wärme über der Außentemperatur. Mediane statt Mittelwerte,
    // damit einzelne Ausreißer wie ein Sturm oder ein offenes Fenster nichts verschieben.
    float need[kMaxNights], outdoor[kMaxNights], work[kMaxNights * (kMaxNights - 1) / 2];
    for (uint8_t i = 0; i < n; i++) {
        need[i]    = state_.nights[i].need / 100.0f;
        outdoor[i] = state_.nights[i].outdoor / 10.0f;
    }
    const float coldest = *std::min_element(outdoor, outdoor + n);
    const float mildest = *std::max_element(outdoor, outdoor + n);
    const bool  spread  = mildest - coldest >= kMinSpread;
    float       slope   = 0;
    if (spread) {
        size_t pairs = 0;
        for (uint8_t i = 0; i < n; i++) {
            for (uint8_t j = i + 1; j < n; j++) {
                if (std::fabs(outdoor[i] - outdoor[j]) >= 1.0f) {
                    work[pairs++] = (need[i] - need[j]) / (outdoor[i] - outdoor[j]);
                }
            }
        }
        slope = median(work, pairs);
    }
    for (uint8_t i = 0; i < n; i++) {
        work[i] = need[i] - slope * outdoor[i];
    }
    const float base = median(work, n);
    out.needCold     = base + slope * coldest;
    out.needMild     = base + slope * mildest;

    uint8_t agreeing = 0;
    for (uint8_t i = 0; i < n; i++) {
        agreeing += std::fabs(need[i] - slope * outdoor[i] - base) <= kTolerance;
    }
    if (agreeing * 3 < n * 2) {
        out.status = Status::Unclear;
        return out;
    }
    const bool coldOff = std::fabs(out.needCold) >= kTolerance;
    const bool mildOff = std::fabs(out.needMild) >= kTolerance;
    if (!coldOff && !mildOff) {
        out.status = Status::Fits;
        return out;
    }

    // Wächst der Fehler mit der Kälte, ist die Kurve zu flach oder zu steil. Sonst liegt sie insgesamt falsch.
    const bool steeper = spread && std::fabs(out.needCold) - std::fabs(out.needMild) >= kTolerance;
    out.value          = steeper ? Value::Design : Value::Offset;
    if (out.value == Value::Design && !hasDesign && mildOff && out.needCold * out.needMild > 0) {
        out.value = Value::Offset;
    }
    if (out.value == Value::Offset && !hasOffset && coldOff) {
        out.value = Value::Design;
    }
    const bool design = out.value == Value::Design;
    if (design ? !hasDesign : !hasOffset) {
        out.status = Status::NotAdjustable;
        out.value  = Value::None;
        return out;
    }

    const bool  useCold   = design || std::fabs(out.needCold) > std::fabs(out.needMild);
    const float direction = useCold ? out.needCold : out.needMild;
    out.current           = design ? state_.design : state_.offset;
    out.proposed          = out.current + std::copysign(kStep, direction);
    const float base0     = design ? state_.baseDesign : state_.baseOffset;
    const float diff      = design ? kMaxDesignDiff : kMaxOffsetDiff;
    // Grenzen des Reglers laut Anleitung RC310. Das Gateway meldet für RC300 nur den Zahlenbereich des Bytes.
    // fmax und fmin übergehen NAN, eine unbekannte Grenze schränkt also nicht ein.
    float low  = std::fmax(design ? 30.0f : -10.0f, design ? last_.designMin : last_.offsetMin);
    float high = std::fmin(design ? (state_.floor ? 60.0f : 90.0f) : 10.0f, design ? last_.designMax : last_.offsetMax);
    if (design) {
        high = std::fmin(high, last_.maxFlow);
    }
    low        = std::fmax(low, base0 - diff);
    high       = std::fmin(high, base0 + diff);
    out.status = within(out.proposed, low, high) ? Status::Suggest : Status::LimitReached;
    return out;
}

} // namespace core
