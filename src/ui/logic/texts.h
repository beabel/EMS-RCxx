/**
 * @file texts.h
 * Texte der Oberfläche in der gewählten Sprache. Sie stehen in locales/, scripts/generate_locales.py macht
 * daraus vor jedem Build locales.h. Ohne LVGL.
 *
 * Bezeichnungen und Werte der Heizung gehören nicht dazu, die liefert das Gateway in seiner eigenen Sprache.
 */
#pragma once

#include <cstddef>

#include "locales.h"

namespace ui {

constexpr size_t kLanguageCount = sizeof(kLanguages) / sizeof(kLanguages[0]);

/// Stellt die Sprache um. Leer oder in dieser Firmware nicht enthalten = die erste.
void setLanguage(const char * code);
/// Stelle der gewählten Sprache in kLanguages
size_t language();

/// Der Text gilt bis zum Neustart, auch wenn die Sprache wechselt.
const char * tr(Text text);

/// Für Texte, die in locales/de.json direkt hintereinander stehen, etwa Text::DayMonday und day = 0 bis 6
inline const char * tr(Text first, size_t offset) {
    return tr(static_cast<Text>(static_cast<size_t>(first) + offset));
}

} // namespace ui
