#include "app/heat_plan.h"

#include <algorithm>
#include <cstring>

namespace app {
namespace {

using Kind  = ProgramPoints::Kind;
using Point = ProgramPoints::Point;

constexpr uint16_t kDay = HeatPlan::kDay;

/// Schaltpunkte eines Tages, nach Uhrzeit sortiert
struct Points {
    static constexpr uint8_t kMax = 2 * DayPlan::kMax + 1;

    Point   list[kMax];
    uint8_t count = 0;

    bool add(uint16_t minutes, uint8_t day, uint8_t level) {
        if (count == kMax) {
            return false;
        }
        list[count++] = {minutes, day, level};
        return true;
    }
    bool operator==(const Points & other) const {
        return count == other.count && std::equal(list, list + count, other.list);
    }
};

/// Der Regler erlaubt auch 24:00. Das ist dasselbe wie 0 Uhr am nächsten Tag.
Point normalized(Point point) {
    if (point.minutes == kDay) {
        point.minutes = 0;
        point.day     = (point.day + 1) % 7;
    }
    return point;
}

/// asStored: 24:00 beim alten Tag lassen
bool pointsOf(const ProgramPoints & program, uint8_t day, Points & out, bool asStored = false) {
    for (const Point & stored : program.points) {
        const Point point = asStored ? stored : normalized(stored);
        if (point.minutes != ProgramPoints::kEmpty && point.day == day && !out.add(point.minutes, day, point.level)) {
            return false;
        }
    }
    for (uint8_t i = 1; i < out.count; i++) { // std::stable_sort würde Heap belegen
        for (uint8_t k = i; k > 0 && out.list[k].minutes < out.list[k - 1].minutes; k--) {
            std::swap(out.list[k], out.list[k - 1]);
        }
    }
    return true;
}

/// Übliche Stufe außerhalb der Heizzeiten
uint8_t coldLevel(const ProgramPoints & program, uint8_t level) {
    if (program.absolute) {
        return level;
    }
    return program.switches || level == WeekProgram::On ? WeekProgram::Off : level >= WeekProgram::T1 ? WeekProgram::T1 : WeekProgram::Eco;
}

bool isWarm(const ProgramPoints & program, uint8_t level) {
    return !program.absolute && (level == WeekProgram::Comfort || level == WeekProgram::On || level > WeekProgram::T1);
}

/// Schaltpunkte, die ein Tag des Plans braucht
PlanError generate(const HeatPlan & plan, uint8_t day, Points & out) {
    const DayPlan & today     = plan.days[day];
    const DayPlan & yesterday = plan.days[(day + 6) % 7];
    const uint16_t  spill     = yesterday.count ? yesterday.periods[yesterday.count - 1].end : 0;
    const uint16_t  first     = today.count ? today.periods[0].start : ProgramPoints::kEmpty;
    bool            fits      = true;
    if (spill >= kDay) { // die letzte Heizzeit von gestern endet erst heute
        if (spill - kDay > first || spill >= 2 * kDay) {
            return PlanError::Overlap;
        }
        if (spill - kDay != first) {
            fits = out.add(spill - kDay, day, today.rest);
        }
    } else if (today.count == 0 && today.rest != yesterday.rest) {
        fits = out.add(0, day, today.rest);
    }
    for (uint8_t i = 0; i < today.count; i++) {
        const HeatPeriod & period = today.periods[i];
        const bool         last   = i + 1 == today.count;
        if (period.start >= kDay || period.end <= period.start) {
            return PlanError::Invalid;
        }
        if (!last && period.end > today.periods[i + 1].start) {
            return PlanError::Overlap;
        }
        fits = fits && out.add(period.start, day, period.level);
        if (period.end < kDay && (last || today.periods[i + 1].start != period.end)) {
            fits = fits && out.add(period.end, day, today.rest);
        }
    }
    return fits ? PlanError::None : PlanError::TooMany;
}

/// Verteilt die Punkte eines Tages auf seine sechs Plätze
bool place(const Points & from, Kind kind, Point * slots) {
    uint8_t slot = 0;
    for (uint8_t i = 0; i < from.count; i++, slot++) {
        if (kind == Kind::Fixed) { // gerade Plätze heizen, ungerade senken ab
            const uint8_t level = from.list[i].level;
            if (level != WeekProgram::Comfort && level != WeekProgram::Eco) {
                return false;
            }
            slot += slot % 2 != (level == WeekProgram::Eco);
        }
        if (slot >= ProgramPoints::kSlots) {
            return false;
        }
        slots[slot] = from.list[i];
    }
    return true;
}

/// Die Liste gilt für die ganze Woche. War sie sortiert, bleibt sie es, sonst behalten gleiche Punkte ihren Platz.
bool placeList(const ProgramPoints & stored, const Points (&days)[7], ProgramPoints & out) {
    constexpr uint8_t n = ProgramPoints::kPoints;

    Point   wanted[n];
    uint8_t count = 0;
    for (const Points & day : days) {
        for (uint8_t i = 0; i < day.count; i++) {
            if (count == n) {
                return false;
            }
            wanted[count++] = day.list[i];
        }
    }
    bool     sorted = true;
    uint32_t before = 0;
    for (const Point & point : stored.points) {
        const uint32_t at = point.minutes == ProgramPoints::kEmpty ? UINT32_MAX : point.day * 1441u + point.minutes;
        sorted            = sorted && at >= before;
        before            = at;
    }
    if (sorted) {
        for (uint8_t i = 0; i < n; i++) {
            out.points[i] = i < count ? wanted[i] : Point{};
        }
        return true;
    }
    bool placed[n] = {};
    for (Point & slot : out.points) {
        bool keep = false;
        for (uint8_t i = 0; i < count && !keep; i++) {
            if (!placed[i] && slot == wanted[i]) {
                placed[i] = keep = true;
            }
        }
        slot = keep ? slot : Point{};
    }
    uint8_t next = 0;
    for (uint8_t i = 0; i < count; i++) {
        if (!placed[i]) {
            while (out.points[next].minutes != ProgramPoints::kEmpty) {
                next++;
            }
            out.points[next] = wanted[i];
        }
    }
    return true;
}

} // namespace

bool DayPlan::operator==(const DayPlan & other) const {
    return count == other.count && rest == other.rest && std::equal(periods, periods + count, other.periods);
}

uint8_t HeatPlan::before(uint8_t day) const {
    const DayPlan & yesterday = days[(day + 6) % 7];
    return yesterday.count && yesterday.periods[yesterday.count - 1].end > kDay ? yesterday.periods[yesterday.count - 1].level : yesterday.rest;
}

bool planFromPoints(const ProgramPoints & program, HeatPlan & out) {
    out = HeatPlan{};
    // Zuerst nur die Uhrzeiten zählen, Points für alle Tage zugleich wäre auf dem ESP32 viel Stapel.
    uint16_t first[7];
    uint8_t  start = 7; // ein Tag mit Schaltpunkten
    for (uint8_t day = 0; day < 7; day++) {
        first[day] = ProgramPoints::kEmpty;
        for (const Point & stored : program.points) {
            const Point point = normalized(stored);
            if (point.minutes != ProgramPoints::kEmpty && point.day == day) {
                first[day] = std::min(first[day], point.minutes);
                start      = day;
            }
        }
    }
    if (start == 7) {
        const uint8_t rest = coldLevel(program, program.absolute ? 34 : program.kind == Kind::List ? WeekProgram::On : WeekProgram::Eco);
        for (DayPlan & day : out.days) {
            day.rest = rest;
        }
        return true;
    }

    // Beim Tag nach "start" beginnen, dann ist immer bekannt, was vom Vortag noch gilt.
    uint8_t carry     = WeekProgram::Other; // Stufe am Ende des Vortags
    uint8_t carryRest = 0;
    {
        Points day;
        if (!pointsOf(program, start, day)) {
            return false;
        }
        carry     = day.list[day.count - 1].level;
        carryRest = std::min_element(day.list, day.list + day.count, [](const Point & a, const Point & b) { return a.level < b.level; })->level;
        carryRest = isWarm(program, carryRest) ? coldLevel(program, carryRest) : carryRest;
    }
    for (uint8_t n = 1; n <= 14; n++) { // zweimal herum: Erst dann stimmt auch, was der Starttag von seinem Vortag übernimmt
        const uint8_t day      = (start + n) % 7;
        const uint8_t tomorrow = (day + 1) % 7;
        DayPlan &     plan     = out.days[day];
        Points        points;
        if (!pointsOf(program, day, points)) {
            return false;
        }
        plan                   = DayPlan{};
        const uint16_t follows = first[tomorrow] == ProgramPoints::kEmpty ? kDay : kDay + first[tomorrow];
        if (points.count == 0) { // die Stufe vom Vortag gilt den ganzen Tag weiter
            plan.rest = carryRest;
            if (carry != carryRest) {
                plan.periods[plan.count++] = {0, follows, carry};
            }
            continue;
        }
        uint8_t low  = points.list[0].level;
        uint8_t high = low;
        for (uint8_t i = 1; i < points.count; i++) {
            low  = std::min(low, points.list[i].level);
            high = std::max(high, points.list[i].level);
        }
        const bool closed = carry == carryRest; // der Vortag ließ keine Heizzeit offen
        if (low == high && carryRest < low) {
            plan.rest = points.count == 1 && points.list[0].minutes == 0 && !isWarm(program, low) ? low : carryRest;
        } else {
            plan.rest = isWarm(program, low) ? coldLevel(program, low) : low;
        }
        uint8_t running = carry;
        for (uint8_t i = 0; i < points.count; i++) {
            const Point &  point = points.list[i];
            const uint16_t until = i + 1 < points.count ? points.list[i + 1].minutes : follows;
            const bool     lead  = i == 0 && point.level == plan.rest; // beendet nur, was gestern begann
            const bool     whole = lead && points.count == 1 && point.minutes == 0;
            const bool     heats = point.level != plan.rest || (lead && closed && point.level != running && !whole);
            HeatPeriod *   last  = plan.count ? &plan.periods[plan.count - 1] : nullptr;
            if (heats && last && last->level == point.level && last->end == point.minutes) {
                last->end = until;
            } else if (heats && until > point.minutes) {
                if (plan.count == DayPlan::kMax) {
                    return false;
                }
                plan.periods[plan.count++] = {point.minutes, until, point.level};
            }
            running = point.level;
        }
        carry     = running;
        carryRest = plan.rest;
    }
    return true;
}

PlanError pointsFromPlan(const ProgramPoints & stored, const HeatPlan & plan, ProgramPoints & out) {
    HeatPlan before;
    if (!planFromPoints(stored, before)) {
        return PlanError::Invalid;
    }
    out          = stored;
    bool changed = false;
    for (uint8_t day = 0; day < 7; day++) {
        Points          now;
        Points          was;
        const PlanError error = generate(plan, day, now);
        if (error != PlanError::None) {
            return error;
        }
        changed = changed || generate(before, day, was) != PlanError::None || !(now == was);
    }
    if (!changed) {
        return PlanError::None;
    }
    Points days[7];
    for (uint8_t day = 0; day < 7; day++) {
        // Was schon so im Regler steht, bleibt. Alles andere wird neu geschrieben, auch wenn es nur anders ausgedrückt ist.
        Points was;
        generate(plan, day, days[day]);
        if (!pointsOf(stored, day, was, true)) {
            return PlanError::Invalid;
        }
        if (stored.kind == Kind::List || days[day] == was) {
            continue;
        }
        Point * slots = &out.points[day * ProgramPoints::kSlots];
        for (uint8_t i = 0; i < ProgramPoints::kSlots; i++) {
            slots[i]     = Point{};
            slots[i].day = day;
        }
        if (!place(days[day], stored.kind, slots)) {
            return PlanError::TooMany;
        }
    }
    return stored.kind != Kind::List || placeList(stored, days, out) ? PlanError::None : PlanError::TooMany;
}

void applyDay(HeatPlan & plan, uint8_t mask, const DayPlan & day) {
    for (uint8_t i = 0; i < 7; i++) {
        if (mask >> i & 1) {
            plan.days[i] = day;
        }
    }
}

uint8_t sameDays(const HeatPlan & plan, uint8_t day) {
    uint8_t mask = 0;
    for (uint8_t i = 0; i < 7; i++) {
        mask |= static_cast<uint8_t>((plan.days[i] == plan.days[day]) << i);
    }
    return mask;
}

void periodRange(const HeatPlan & plan, uint8_t mask, const DayPlan & draft, uint8_t index, bool end, uint8_t step, uint16_t & low, uint16_t & high) {
    const HeatPeriod & period = draft.periods[index];
    low                       = 0;
    high                      = 2 * kDay - step;
    if (end) {
        low = static_cast<uint16_t>(period.start + step);
        if (index + 1 < draft.count) {
            high = draft.periods[index + 1].start;
            return;
        }
        for (uint8_t day = 0; day < 7; day++) { // spätestens bis zur ersten Heizzeit am nächsten Tag
            const uint8_t   tomorrow = (day + 1) % 7;
            const DayPlan & next     = mask >> tomorrow & 1 ? draft : plan.days[tomorrow];
            if ((mask >> day & 1) && next.count) {
                high = std::min<uint16_t>(high, kDay + next.periods[0].start);
            }
        }
        return;
    }
    high = static_cast<uint16_t>(std::min<int>(period.end, kDay) - step);
    if (index > 0) {
        low = draft.periods[index - 1].end;
        return;
    }
    for (uint8_t day = 0; day < 7; day++) {
        const uint8_t   yesterday = (day + 6) % 7;
        const DayPlan & last      = mask >> yesterday & 1 ? draft : plan.days[yesterday];
        if ((mask >> day & 1) && last.count && last.periods[last.count - 1].end > kDay) {
            low = std::max<uint16_t>(low, last.periods[last.count - 1].end - kDay);
        }
    }
}

int addPeriod(const ProgramPoints & stored, const HeatPlan & plan, uint8_t mask, DayPlan & draft) {
    const int step = stored.step();
    if (draft.count == DayPlan::kMax) {
        return -1;
    }
    int from = 0; // größte Lücke
    int size = 0;
    int at   = 0;
    for (int i = 0; i <= draft.count; i++) {
        uint16_t begin = i ? draft.periods[i - 1].end : 0;
        uint16_t end   = i < draft.count ? draft.periods[i].start : kDay;
        uint16_t unused;
        if (i == 0 && draft.count) {
            periodRange(plan, mask, draft, 0, false, stored.step(), begin, unused);
        }
        if (end - begin > size && begin < kDay) {
            from = begin;
            size = end - begin;
            at   = i;
        }
    }
    if (size < 3 * step) {
        return -1;
    }
    const int  length = std::min(120, size - 2 * step) / step * step;
    HeatPeriod added;
    added.start = static_cast<uint16_t>((from + (size - length) / 2 + step - 1) / step * step);
    if (draft.count == 0) {
        added.start = 6 * 60;
    }
    added.end   = static_cast<uint16_t>(added.start + length);
    added.level = stored.absolute ? 42 : stored.switches || (stored.kind == Kind::List && draft.rest < WeekProgram::T1) ? WeekProgram::On
                                    : draft.rest >= WeekProgram::T1 ? WeekProgram::T4 : WeekProgram::Comfort;
    if (added.level <= draft.rest && stored.absolute) {
        added.level = static_cast<uint8_t>(std::min(60, draft.rest + 4));
    }

    DayPlan next = draft;
    std::copy_backward(next.periods + at, next.periods + next.count, next.periods + next.count + 1);
    next.periods[at] = added;
    next.count++;
    HeatPlan      all = plan;
    ProgramPoints points;
    applyDay(all, mask, next);
    if (pointsFromPlan(stored, all, points) != PlanError::None) {
        return -1;
    }
    draft = next;
    return at;
}

void removePeriod(DayPlan & draft, uint8_t index) {
    std::copy(draft.periods + index + 1, draft.periods + draft.count, draft.periods + index);
    draft.count--;
}

uint8_t daySegments(const HeatPlan & plan, uint8_t day, DaySegment (&out)[kMaxSegments]) {
    const DayPlan & today = plan.days[day];
    uint8_t         count = 0;
    uint16_t        from  = 0;
    const auto      until = [&](uint16_t end, uint8_t level) {
        end = std::min(end, kDay);
        if (end > from) {
            out[count++] = {from, end, level};
            from         = end;
        }
    };
    const DayPlan & yesterday = plan.days[(day + 6) % 7];
    uint8_t         rest      = today.count ? yesterday.rest : today.rest;
    if (yesterday.count && yesterday.periods[yesterday.count - 1].end >= kDay) {
        const HeatPeriod & last = yesterday.periods[yesterday.count - 1];
        until(static_cast<uint16_t>(last.end - kDay), last.level);
        rest = today.rest;
    }
    for (uint8_t i = 0; i < today.count; i++) {
        until(today.periods[i].start, rest);
        until(today.periods[i].end, today.periods[i].level);
        rest = today.rest;
    }
    until(kDay, rest);
    return count;
}

uint8_t programLevels(const ProgramPoints & program, uint8_t (&out)[WeekProgram::Other]) {
    uint8_t    count = 0;
    const auto add   = [&](uint8_t level) { out[count++] = level; };
    if (program.absolute || program.kind == Kind::Fixed) {
        return 0;
    }
    bool steps = false;
    bool plus  = false;
    for (const Point & point : program.points) {
        const bool used = point.minutes != ProgramPoints::kEmpty;
        steps           = steps || (used && point.level >= WeekProgram::T1);
        plus            = plus || (used && point.level == WeekProgram::EcoPlus);
    }
    if (steps) {
        for (uint8_t level = WeekProgram::T1; level <= WeekProgram::T4; level++) {
            add(level);
        }
    } else if (program.switches || program.kind == Kind::List) {
        add(WeekProgram::Off);
        add(WeekProgram::On);
    } else {
        add(WeekProgram::Off);
        add(WeekProgram::Eco);
        if (plus) { // nur zeigen, wenn der Regler sie schon benutzt
            add(WeekProgram::EcoPlus);
        }
        add(WeekProgram::Comfort);
    }
    return count;
}

} // namespace app
