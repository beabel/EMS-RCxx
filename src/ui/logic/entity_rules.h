/**
 * @file entity_rules.h
 * Entscheidet, wie die Oberfläche eine Entität des Gateways zeigt. Ohne LVGL, damit es am PC testbar ist.
 *
 * Grundlage ist immer, was das Gateway meldet. Die Tabelle der Namen ordnet nur ein. Eine unbekannte Entität
 * geht nicht verloren, sie steht in der Ebene "Fachmann" unter "Weitere".
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "app/heating_service.h"

namespace ui {

enum class Group : uint8_t { Operation, Temperatures, Schedule, Curve, Summer, Cooling, Circulation, Disinfection, Values, Other };
constexpr uint8_t kGroupCount = 10;

/// Menü-Tiefe, Zahlenwerte wie app::Settings::menuLevel. Minimal kennt nur die Startseite und kam später dazu, daher die 3.
enum Level : uint8_t { Standard = 0, Advanced = 1, Expert = 2, Minimal = 3 };

struct Rule {
    Group group;
    Level level;
};

enum class Editor : uint8_t { None, Number, Choice, Schedule, Text };

struct Range {
    float low;
    float high;
    float step;
};

/// Name ohne Kreis: "hc2.seltemp" -> "seltemp"
const char * entityKey(const app::Item & item);

Rule   classify(const app::Item & item);
bool   isVisible(const app::Item & item, uint8_t level);
Editor editorFor(const app::Item & item);

/// Einstellbarer Bereich. Das Gateway meldet oft nur den technischen Bereich (z. B. 0 bis 254 °C Warmwasser),
/// bei Raum- und Warmwassertemperaturen wird er auf sinnvolle Werte eingeengt.
Range rangeFor(const app::Item & item);

/// Manche Temperaturen haben einen Wert für "aus", z. B. -1 bei tempautotemp des RC300.
bool offValue(const app::Item & item, float & out);

bool parseNumber(const char * text, float & out); ///< false bei leerem Text oder Text mit Resten

/// Erster Buchstabe groß, auch Umlaute. Nur für die Anzeige, an das Gateway geht der gemeldete Text.
void capitalize(char * text);
void formatLabel(const app::Item & item, char * out, size_t size); ///< ohne vorangestellten Kreis ("HK2 "), teils eigener Name
void formatValue(const app::Item & item, char * out, size_t size);
/// Zahl mit dem Dezimalzeichen der Sprache und Einheit. Ganze Schritte erscheinen ohne Nachkommastelle.
void formatNumber(float value, float step, const char * unit, char * out, size_t size);

} // namespace ui
