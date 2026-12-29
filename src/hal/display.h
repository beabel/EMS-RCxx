/**
 * @file display.h
 * Verbindet LVGL mit Display und Touch des Boards.
 */
#pragma once

namespace hal {

/**
 * Startet Display, Touch, Beleuchtung und LVGL.
 * @return false, wenn das Display nicht startet oder der Speicher nicht reicht
 */
bool displayBegin();

} // namespace hal
