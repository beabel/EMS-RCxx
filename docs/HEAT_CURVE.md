# Lernende Heizkurve (Stufe 1)

Das Modul liest nur und macht Vorschläge. Es sendet keinen Schreibbefehl.

- `HeatCurveReader`: liest die Kurvenwerte eines Heizkreises über `readCircuitEntities()`. Der Regler wird an den gemeldeten Entitäten erkannt, nicht am Namen.
- `HeatCurveLearner`: sammelt Nachtwerte und liefert mit `advice()` einen Vorschlag samt Grund. Ein Objekt je Heizkreis.

## Einbinden

1. Beim Start `restore()` mit dem gespeicherten `State` aufrufen (höchstens 128 Byte, zum Beispiel aus dem NVS).
2. Alle 5 Minuten `readHeatCurve()` und danach `update(Ortszeit, Raumtemperatur, Werte)` aufrufen. Ohne gestellte Uhr 0 übergeben. Solange die Uhr fehlt, wird nichts gelernt.
3. Meldet `takeChanged()` wahr, `state()` speichern. Das passiert höchstens wenige Male am Tag.
4. In `test/test_core/test_main.cpp` `run_heat_curve_tests()` deklarieren und aufrufen.

## Wann eine Nacht zählt

- Zwischen 21 und 6 Uhr, mindestens eine Stunde lang.
- Raumtemperatur seit 3 Stunden (Fußboden 6 Stunden) innerhalb von 0,3 K, Raum-Soll unverändert.
- Es wird geheizt, der Vorlauf ist nicht an seiner Grenze, kein Boost, außen unter 14 °C.

## Vorschlag

Ab 5 Nächten, höchstens 28 Tage alt. Schritte von 1 K. Höchstens ±3 K Verschiebung und ±5 K Auslegungstemperatur gegenüber der von Hand gewählten Einstellung. Nach einer Änderung am Regler beginnt das Sammeln neu.

## Raumgeführte Regelung

Dort wirkt die Heizkurve nicht. Das Modul ermittelt dann aus Außentemperatur und Vorlauf-Soll, welche Auslegungstemperatur bei einer Umstellung auf außentemperaturgeführt passen würde (Status `SwitchCurve`, Verschiebung 0). `reason` ist immer `RoomControlled`. Die Oberfläche muss deutlich zeigen, dass die Anlage raumgeführt läuft und die Kurve nur für eine Umstellung gilt.

- Der Kreis muss nachts durchgehend heizen (Heizkörper 3 Stunden, Fußboden 6 Stunden). Schaltet der Regler den Kreis oft ab, dauert das Sammeln lange oder kommt nicht zustande.
- Mindestens eine Nacht muss kalt genug sein, sonst `NeedsCold`. Bei -14 °C kältester Außentemperatur heißt das 3,5 °C oder kälter.
- Gerechnet wird mit der geschätzten Kurvenform aus EMS-ESP. Nach einer Umstellung prüft das normale Lernen den Wert nach.

## Annahmen, am Gerät noch nicht geprüft

- 1 K im Raum entspricht grob 2 K im Vorlauf.
- `curroominfl` ist eine Vorlaufkorrektur in K.
