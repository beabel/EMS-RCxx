/**
 * LVGL-Konfiguration. Hier stehen nur Abweichungen von den LVGL-Vorgaben,
 * alles andere ergänzt lv_conf_internal.h.
 */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

#ifdef BOARD_ESP32_2432S028
/* Ohne PSRAM: fester Speicherblock, damit LVGL den Heap nicht zerstückelt. */
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (48 * 1024U)
#else
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#endif

#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_28 1

#ifdef BOARD_SIMULATOR_800X480
#define LV_USE_SDL 1
#define LV_SDL_INCLUDE_PATH <SDL2/SDL.h>
#endif

#endif
