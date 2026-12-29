/**
 * @file fallback.h
 * Welche Schrift einspringt, wenn ein Zeichen fehlt: Latein, dann Kyrillisch, dann Chinesisch. Die beiden letzten
 * sind nur dabei, wenn Bulgarisch oder Chinesisch in custom_locales steht (platformio.ini).
 */
#pragma once

#include <lvgl.h>

#if LOCALE_CYRILLIC
LV_FONT_DECLARE(ui_font_14_cyrillic)
LV_FONT_DECLARE(ui_font_20_cyrillic)
LV_FONT_DECLARE(ui_font_28_cyrillic)
#endif
#if LOCALE_CHINESE
LV_FONT_DECLARE(ui_font_14_chinese)
LV_FONT_DECLARE(ui_font_20_chinese)
LV_FONT_DECLARE(ui_font_28_chinese)
#define AFTER_CYRILLIC(size) &ui_font_##size##_chinese
#else
#define AFTER_CYRILLIC(size) NULL
#endif

#if LOCALE_CYRILLIC
#define AFTER_LATIN(size) &ui_font_##size##_cyrillic
#else
#define AFTER_LATIN(size) AFTER_CYRILLIC(size)
#endif
