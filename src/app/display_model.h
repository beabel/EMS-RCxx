/**
 * @file display_model.h
 * Welches Display am ESP32-2432S028 sitzt. Das Board wird mit verschiedenen Displays verkauft. Ohne Arduino-Header,
 * damit alles am PC testbar ist.
 */
#pragma once

#include <cstdint>

namespace app {

/// Die Werte stehen im NVS, Reihenfolge nicht ändern.
enum class DisplayModel : uint8_t { St7789, Ili9341, St7789Inverted, Ili9341Inverted };

constexpr uint8_t kDisplayModels = 4;

constexpr bool isIli9341(DisplayModel model) {
    return model == DisplayModel::Ili9341 || model == DisplayModel::Ili9341Inverted;
}

constexpr bool isInverted(DisplayModel model) {
    return model == DisplayModel::St7789Inverted || model == DisplayModel::Ili9341Inverted;
}

/**
 * Bestimmt das Display aus seinen Antworten.
 * @param id      Befehl 0x04: 24 Bit nach einem Leertakt. Bekannt: 85 xx xx und 81 81 B3 sind ST7789, 00 xx xx ist ILI9341.
 * @param chipId  Befehl 0xD3: 32 Bit. Ein ILI9341 antwortet mit 93 41 am Ende.
 */
DisplayModel detectDisplay(uint32_t id, uint32_t chipId);

/// Nächstes Modell für die Auswahl von Hand mit der BOOT-Taste
DisplayModel nextDisplayModel(DisplayModel model);

const char * displayModelName(DisplayModel model);

} // namespace app
