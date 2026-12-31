#pragma once

#include "EmsEspRestClient.h"

namespace core {

enum class EntityType { Number, Boolean, Enum, Text, Command };

/// Eine Einstellung oder ein Messwert, so wie ihn das Gateway beschreibt.
struct EntityInfo {
    char       name[40];  ///< z. B. "holidays", bei Kreisen mit Präfix: "hc2.holidays"
    char       label[80]; ///< Bezeichnung in der Sprache des Gateways
    char       unit[12];
    char       value[80]; ///< aktueller Wert als Text in der Sprache des Gateways. Leer = kein Wert bekannt,
                          ///< die Einstellung kann trotzdem änderbar sein (z. B. "absent" beim RC300)
    EntityType type;
    bool       writable;
    bool       readable;
    bool       hasRange;
    float      min;
    float      max;

    JsonArrayConst options; ///< Auswahl bei Enum. Nur während des Handler-Aufrufs gültig!
};

using EntityHandler = void (*)(const EntityInfo & entity, void * context);

/// Fragt vor dem einzelnen Nachlesen, ob das nötig ist. Jede Entität kostet dann bis zu acht Anfragen.
/// true = nicht nachlesen, weil der Aufrufer die Beschreibung schon hat (nur der Wert ist neu) oder sie nicht braucht.
using EntityKnown = bool (*)(const char * name, const char * value, void * context);

/// Liest alle Entitäten eines Gerätetyps, z. B. "thermostat" oder "mixer", und meldet sie einzeln.
/// Es liegt immer nur eine im RAM, die ganze Liste kann über 50 KB groß sein.
///
/// Gibt es mehrere Geräte eines Typs (drei Mischer, Regler und Raumgeräte), liefert das Gateway in seinen Listen
/// jeweils nur das erste. Deshalb wird jeder Kreis einzeln gelesen und mit den vorhandenen Werten abgeglichen.
/// Was in der Liste fehlt, wird einzeln nachgelesen.
///
/// Daraus entsteht, was das Display anzeigt und ändern lässt: alles, was "writable" ist, auch
/// Zeitprogramme, ohne Urlaub (heating_service_impl.cpp), auf jedem Heizkreis, den dieses Display verwaltet. Das Fernthermostat spielt dafür keine Rolle, es liefert nur den Messwert.
[[nodiscard]] ApiStatus readEntities(EmsEspRestClient & client, const char * device, EntityHandler handler, void * context, EntityKnown known = nullptr);

/// Wie readEntities(), aber nur für einen Kreis, z. B. "hc2" oder "dhw". Für das kleine Display.
[[nodiscard]] ApiStatus readCircuitEntities(EmsEspRestClient & client, const char * device, const char * circuit, EntityHandler handler, void * context,
                                            EntityKnown known = nullptr);

/// Baut den Schreibpfad, z. B. ("thermostat", "dhw.holidays") -> "/api/thermostat/dhw/holidays".
bool entityPath(const char * device, const char * name, char * out, size_t size);

/// Ein- und Ausschalter meldet das Gateway je nach Einstellung als true, 1, "on" oder "ON", die beiden letzten in
/// seiner Sprache. isOff() gilt auch für die Betriebsart "aus". Ein unbekannter Text ist keines von beiden.
bool isOn(const char * value);
bool isOff(const char * value);

} // namespace core
