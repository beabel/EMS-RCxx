/**
 * @file display.h
 * Verbindet LVGL mit Display und Touch des Boards.
 */
#pragma once

#include <cstdint>

namespace hal {

/**
 * Startet Display, Touch, Beleuchtung und LVGL.
 * @return false, wenn das Display nicht startet oder der Speicher nicht reicht
 */
bool displayBegin();

/// Helligkeit in Prozent, 0 schaltet die Beleuchtung aus.
void displayBrightness(uint8_t percent);

} // namespace hal
