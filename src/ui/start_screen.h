/**
 * @file start_screen.h
 * Startbildschirm. Er zeigt nur das erkannte Board, bis die Hauptansicht da ist.
 */
#pragma once

#include "hal/board.h"

namespace ui {

void showStartScreen(const hal::BoardCapabilities & board);

} // namespace ui
