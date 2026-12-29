#include "app/display_model.h"

namespace app {

DisplayModel detectDisplay(uint32_t id, uint32_t chipId) {
    if ((chipId & 0xFFFF) == 0x9341) {
        return DisplayModel::Ili9341;
    }
    // Eine unbekannte Kennung ist eher ein neuer Nachbau des ST7789, so waren es bisher alle.
    return (id >> 16 & 0xFF) == 0 ? DisplayModel::Ili9341 : DisplayModel::St7789;
}

DisplayModel nextDisplayModel(DisplayModel model) {
    return static_cast<DisplayModel>((static_cast<uint8_t>(model) + 1) % kDisplayModels);
}

const char * displayModelName(DisplayModel model) {
    switch (model) {
    case DisplayModel::St7789:
        return "ST7789";
    case DisplayModel::Ili9341:
        return "ILI9341";
    case DisplayModel::St7789Inverted:
        return "ST7789, Farben umgekehrt";
    case DisplayModel::Ili9341Inverted:
        return "ILI9341, Farben umgekehrt";
    }
    return "";
}

} // namespace app
