/**
 * LVGL-Konfiguration. Hier stehen nur Abweichungen von den LVGL-Vorgaben,
 * alles andere ergänzt lv_conf_internal.h.
 */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

#if defined(BOARD_ESP32_2432S028) || defined(BOARD_SIMULATOR_320X240)
/* Ohne PSRAM: fester Speicherblock, damit LVGL den Heap nicht zerstückelt. */
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#ifdef BOARD_SIMULATOR
#define LV_MEM_SIZE (128 * 1024U) /* am 64-Bit-PC sind Zeiger doppelt so groß */
#else
#define LV_MEM_SIZE (48 * 1024U)
#endif
#else
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#endif

/* Eigene Schriften mit Umlauten und Symbolen, erzeugt von scripts/build_fonts.sh. */
#define LV_FONT_MONTSERRAT_14 0
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(ui_font_14)
#define LV_FONT_DEFAULT &ui_font_14

/* Farben und Formen setzt src/ui/widgets.cpp. */
#define LV_USE_THEME_DEFAULT 0
#define LV_USE_THEME_SIMPLE 0
#define LV_USE_THEME_MONO 0

#define LV_USE_QRCODE 1

#if defined(BOARD_SIMULATOR) && !defined(SIMULATOR_HEADLESS)
#define LV_USE_SDL 1
#define LV_SDL_INCLUDE_PATH <SDL2/SDL.h>
#endif

#endif
