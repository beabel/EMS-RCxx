/**
 * Zeigt die 5"-Oberfläche in einem Fenster am PC.
 * Mit "--frames N" endet das Programm nach N Durchläufen, z. B. für automatische Prüfungen.
 */
#include <SDL2/SDL.h>
#include <cstdlib>
#include <cstring>
#include <lvgl.h>

#include "hal/board.h"
#include "ui/start_screen.h"

int main(int argc, char ** argv) {
    const long frames = argc == 3 && std::strcmp(argv[1], "--frames") == 0 ? std::atol(argv[2]) : -1;

    lv_init();
    lv_sdl_window_create(hal::BOARD.width, hal::BOARD.height);
    lv_sdl_mouse_create();
    ui::showStartScreen(hal::BOARD);

    for (long i = 0; frames < 0 || i < frames; ++i) {
        lv_timer_handler();
        SDL_Delay(5);
    }
    return 0;
}
