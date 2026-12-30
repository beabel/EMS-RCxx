/**
 * @file history.h
 * Zeichnet Temperaturen für die Verlaufskurven der 5"-Displays auf: Mittelwerte je 10 Minuten über 7 Tage.
 *
 * Liegt nur im RAM (40 KB). Laufend in den Flash zu schreiben, würde ihn abnutzen.
 * Nur aus loop() benutzen. Ohne Arduino-Header, damit alles am PC testbar ist.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "app/heating_service.h"

namespace app {

class History {
  public:
    static constexpr uint32_t kSampleMs = 60 * 1000;
    static constexpr uint32_t kStepMs   = 10 * kSampleMs;
    static constexpr size_t   kPerDay   = 24 * 60 * 60 * 1000 / kStepMs;
    static constexpr size_t   kPoints   = 7 * kPerDay;

    enum Series : uint8_t {
        Outdoor,
        HotWater,
        Flow,
        Collector,
        Room, ///< Room + 0 ist Heizkreis 1
        Target = Room + core::kMaxHeatingCircuits,
        kSeries = Target + core::kMaxHeatingCircuits,
    };

    /// Liest höchstens einmal je Minute. In jedem Durchlauf von loop() aufrufen.
    void tick(uint32_t now, HeatingService & heating);

    /// Schließt einen Zeitabschnitt mit fertigen Werten ab. NAN = Lücke.
    void push(const float (&values)[kSeries]);

    size_t   size() const { ///< abgeschlossene Abschnitte
        return count_;
    }
    float    at(uint8_t series, size_t age) const; ///< age 0 = jüngster Abschnitt. NAN bei einer Lücke
    uint32_t sinceLast(uint32_t now) const {       ///< Zeit seit dem Ende des jüngsten Abschnitts
        return now - stepAt_;
    }
    uint32_t revision() const { ///< ändert sich mit jedem Abschnitt
        return revision_;
    }

  private:
    static constexpr int16_t kGap = INT16_MIN;

    void sample(HeatingService & heating);
    void closeStep();

    int16_t  values_[kPoints][kSeries];
    size_t   next_     = 0;
    size_t   count_    = 0;
    uint32_t revision_ = 0;
    bool     started_  = false;
    uint32_t stepAt_   = 0;
    uint32_t sampleAt_ = 0;
    float    sums_[kSeries]    = {};
    uint8_t  samples_[kSeries] = {};
};

} // namespace app
