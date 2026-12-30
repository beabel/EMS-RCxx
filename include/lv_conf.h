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
#define LV_MEM_SIZE (32 * 1024U) /* gemessene Spitze 16 KB */
#endif
#else
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#endif

/* Eigene Schriften mit Umlauten und Symbolen, erzeugt von scripts/build_fonts.sh. */
#define LV_FONT_MONTSERRAT_14 0
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(ui_font_14)
#define LV_FONT_DEFAULT &ui_font_14

/* Ohne Doppelpunkt, sonst bricht "22:00" in zwei Zeilen um. */
#define LV_TXT_BREAK_CHARS " ,.;-_)]}"

/* Farben und Formen setzt src/ui/widgets.cpp. */
#define LV_USE_THEME_DEFAULT 0
#define LV_USE_THEME_SIMPLE 0
#define LV_USE_THEME_MONO 0

#define LV_USE_QRCODE 1

/* Gebraucht werden als Ziel nur RGB565 (Bildschirm) und ARGB8888 (Ebenen). Schrift (A8) und QR-Code (I1) sind Quellen und
   brauchen ihre Schalter nicht. Spart Flash. */
#define LV_DRAW_SW_SUPPORT_RGB565_SWAPPED 0
#define LV_DRAW_SW_SUPPORT_RGB565A8 0
#define LV_DRAW_SW_SUPPORT_RGB888 0
#define LV_DRAW_SW_SUPPORT_XRGB8888 0
#define LV_DRAW_SW_SUPPORT_ARGB8888_PREMULTIPLIED 0
#define LV_DRAW_SW_SUPPORT_L8 0
#define LV_DRAW_SW_SUPPORT_AL88 0
#define LV_DRAW_SW_SUPPORT_I1 0
#define LV_DRAW_SW_SUPPORT_A8 0
#define LV_USE_GRID 0
#define LV_USE_OBSERVER 0
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#if defined(BOARD_SIMULATOR) && !defined(SIMULATOR_HEADLESS)
#define LV_USE_SDL 1
#define LV_SDL_INCLUDE_PATH <SDL2/SDL.h>
#endif

#endif
