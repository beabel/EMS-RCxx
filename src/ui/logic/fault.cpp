#include "ui/logic/fault.h"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "ui/logic/texts.h"

namespace ui {
namespace {

struct Range {
    uint16_t first;
    uint16_t last;
    Text     help;
};

// Zusatzcodes der EMS-Geräte nach den Servicehandbüchern zu Logamatic EMS und EMS plus. Aufgenommen ist nur, was
// dort eindeutig ist und wobei der Benutzer selbst etwas tun oder dem Fachbetrieb sagen kann.
// 3073 und 3113 sind an einem RC300 mit simuliertem Raumgerät in hc3 beobachtet, 3111 ist aus EMS-ESP-Berichten für hc1 bekannt. Die übrigen Heizkreise sind daraus abgeleitet.
constexpr Range kRanges[] = {
    {207, 207, Text::FaultPressure},      {227, 227, Text::FaultBurner},          {229, 229, Text::FaultBurner},
    {333, 333, Text::FaultPressure},      {338, 338, Text::FaultBurner},          {504, 504, Text::FaultBurner},
    {512, 518, Text::FaultBurner},        {548, 548, Text::FaultBurner},          {577, 578, Text::FaultBurner},
    {800, 800, Text::FaultOutdoor},       {802, 803, Text::FaultClock},           {808, 809, Text::FaultWaterSensor},
    {810, 810, Text::FaultWaterCold},     {811, 811, Text::FaultHygiene},         {816, 816, Text::FaultBus},
    {1001, 1001, Text::FaultRemote},      {1004, 1005, Text::FaultSetup},         {1010, 1010, Text::FaultBus},
    {1037, 1037, Text::FaultOutdoor},     {1038, 1038, Text::FaultClock},         {3021, 3024, Text::FaultFlowSensor},
    {3061, 3064, Text::FaultModule},      {3071, 3074, Text::FaultRemote},      {3111, 3114, Text::FaultRemoteType},
    {3091, 3094, Text::FaultRoomSensor},    {6004, 6004, Text::FaultModule},
    {6021, 6022, Text::FaultSolarSensor},
};

bool isDigit(char c) {
    return isdigit(static_cast<unsigned char>(c)) != 0;
}

} // namespace

unsigned faultNumber(const char * fault) {
    const char * number = strchr(fault, '(');
    if (number == nullptr) {
        number = strchr(fault, ' ');
    }
    return number && isDigit(number[1]) ? static_cast<unsigned>(strtoul(number + 1, nullptr, 10)) : 0;
}

const char * faultHelp(const char * fault) {
    const unsigned number = faultNumber(fault);
    for (const Range & range : kRanges) {
        if (number >= range.first && number <= range.last) {
            return tr(range.help);
        }
    }
    if (fault[0] == 'H' && isDigit(fault[1])) { // Wartungsmeldungen, die Anlage läuft weiter
        return tr(strtoul(fault + 1, nullptr, 10) == 7 ? Text::FaultPressure : Text::FaultService);
    }
    return tr(Text::FaultUnknown);
}

} // namespace ui
