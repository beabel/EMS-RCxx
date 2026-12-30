/**
 * @file diagnostics.h
 * Überwacht den Dauerbetrieb: startet nach einem Einfrieren neu, bestätigt eine neue Firmware und schreibt jede
 * Minute eine Zeile über Speicher und Laufzeit. Adressen, Namen und Schlüssel stehen nie darin.
 */
#pragma once

#include "app/device_values.h"

namespace hal {

/// Als Erstes in setup() aufrufen, nach Serial.begin().
void diagnosticsBegin();

/// Am Ende von setup(): Ab jetzt muss loop() regelmäßig laufen.
void watchdogBegin();

/// In loop() aufrufen. "online" = das Gateway antwortet, "display" = die Anzeige läuft. Ohne Anzeige bestätigt sich eine
/// neue Firmware nicht von selbst, dann bringt ein Neustart die alte zurück.
void diagnosticsUpdate(bool online, bool display);

/// Werte für die Systemseite. Nur aus loop().
app::DeviceValues deviceValues();

/// Die laufende Firmware gilt als gut. Vorher führt jeder Neustart nach einem Update zur alten Fassung zurück.
void confirmFirmware();

} // namespace hal
