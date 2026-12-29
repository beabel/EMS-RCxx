#pragma once

#include "EmsEspRestClient.h"

namespace core {

enum class EntityType { Number, Boolean, Enum, Text, Command };

/// Eine Einstellung oder ein Messwert, so wie ihn das Gateway beschreibt.
struct EntityInfo {
    char       name[40];  ///< z. B. "holidays", ohne Heizkreis in der Abfrage auch "dhw.holidays"
    char       label[80]; ///< Bezeichnung in der Sprache des Gateways
    char       unit[12];
    char       value[80]; ///< aktueller Wert als Text, leer = noch keiner
    EntityType type;
    bool       writable;
    bool       readable;
    bool       hasRange;
    float      min;
    float      max;

    JsonArrayConst options; ///< Auswahl bei Enum. Nur während des Handler-Aufrufs gültig!
};

using EntityHandler = void (*)(const EntityInfo & entity, void * context);

/// Liest alle Entitäten unter einem Pfad, z. B. "/api/thermostat/entities" oder "/api/thermostat/hc2/entities",
/// und meldet sie einzeln. Es liegt immer nur eine im RAM, die ganze Liste kann über 50 KB groß sein.
///
/// Daraus entsteht, was das Display anzeigt und ändern lässt: alles, was "writable" ist, auch Urlaub und
/// Zeitprogramme, auf jedem Heizkreis. Das Fernthermostat spielt dafür keine Rolle, es liefert nur den Messwert.
[[nodiscard]] ApiStatus readEntities(EmsEspRestClient & client, const char * path, EntityHandler handler, void * context);

/// Baut den Schreibpfad, z. B. ("thermostat", "dhw.holidays") -> "/api/thermostat/dhw/holidays".
/// Bei Namen aus der Abfrage eines einzelnen Kreises gehört dieser zum Gerät: ("thermostat/hc2", "holidays").
bool entityPath(const char * device, const char * name, char * out, size_t size);

} // namespace core
