/**
 * @file display.h
 * Verbindet LVGL mit Display und Touch des Boards.
 */
#pragma once

#include <cstdint>

namespace hal {

/**
 * Startet Display, Touch, Beleuchtung und LVGL. "flipped" dreht wie displayFlip().
 * @return false, wenn das Display nicht startet oder der Speicher nicht reicht
 */
bool displayBegin(bool flipped);

/// In jedem Durchlauf von loop() aufrufen. Am ESP32-2432S028 wechselt die BOOT-Taste, 3 s gehalten, das Displaymodell
/// und startet neu. Das hilft, wenn das Bild leer, gespiegelt oder in falschen Farben erscheint.
void displayButton();

/// Name des erkannten Display-Chips, leer auf Boards, die es nur mit einem gibt
const char * displayPanel();

/// Dreht Bild und Touch um 180°, für Displays, die kopfüber eingebaut sind. Nur aus loop() aufrufen.
void displayFlip(bool flipped);

/// Helligkeit in Prozent, 0 schaltet die Beleuchtung aus.
void displayBrightness(uint8_t percent);

} // namespace hal
