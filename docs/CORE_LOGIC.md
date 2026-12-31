Deutsch | [English](CORE_LOGIC.en.md)

# Kernlogik und Schreibschutz

`src/core/` enthält die Logik ohne Arduino-, Display- oder Netzwerkcode. Sie läuft deshalb unverändert auf dem ESP32 und in den Tests am PC.

| Datei | Aufgabe |
| --- | --- |
| `HttpTransport.h` | Schnittstelle zum HTTP-Client |
| `SafetyGuard` | entscheidet, welche Anfragen das Gerät verlassen dürfen |
| `EmsEspRestClient` | liest und schreibt über die REST-API, immer durch den Schreibschutz |
| `SystemDiscovery` | erkennt Geräte, Hauptthermostat und Heizkreise |
| `EntityCatalog` | liest alle Einstellungen mit Typ, Grenzen, Auswahl und Schreibrecht aus |
| `HeatCurveReader`, `HeatCurveLearner` | lernende Heizkurve, siehe [HEAT_CURVE.md](HEAT_CURVE.md) |
| `RoomSensorDriver` | findet den Raumsensor und liest ihn aus |
| `SensorManager` | prüft und korrigiert die Werte des Raumsensors |
| `RemoteThermostatController` | startet, betreibt und beendet die Fernthermostat-Simulation |

## Schreibschutz

`TEST_SAFE_MODE` ist an, solange der Build nicht ausdrücklich `-DTEST_SAFE_MODE=0` setzt. Dann gilt:

1. Geschrieben wird nur mit POST auf `/api/custom/test_*`.
2. Vor jedem Schreiben fragt der Client den Speicherort der Entität ab. Nur `ram` und `nvs` sind erlaubt. Eine Custom Entity mit Speicherort `ems` schreibt auf den Heizungsbus, auch wenn sie `test_*` heißt, und wird blockiert.
3. Auch GET ist auf eine feste Liste begrenzt, weil EMS-ESP über GET Befehle ausführt, zum Beispiel `/api/system/restart` oder `/api?device=...&data=...`. Als einzige Befehle sind `switchprogram` und `circswitchprogram` erlaubt, sie liefern nur das Wochenprogramm.
4. Blockierte Anfragen liefern `ApiStatus::BlockedBySafetyGuard`. Es geht nichts ins Netz.

Für einen ersten Schreibversuch an einer echten Anlage gibt es `-DTEST_SAFE_MODE=2`: Dann geht nur die Solltemperatur eines Heizkreises (`seltemp`, zum Aufheben auch `tempautotemp`) hinaus, auf dem 2,8"-Display nur die des eigenen Heizkreises. `-DTEST_SAFE_MODE=3` lässt zusätzlich das simulierte Raumgerät zu (`control`, `remotetemp`, `remotehum`). Alles andere bleibt gesperrt. Veröffentlichte Versionen werden nicht so gebaut.

Zur Laufzeit lässt sich der Schutz nicht abschalten. Nur mit einem `SimulatedTransport`, also ohne echtes Gateway, ist die Regel frei wählbar. Das brauchen der Test des Fernthermostats und die [Simulation im Display](SETUP_AND_USAGE.md#ohne-gateway-ausprobieren) (`src/app/demo_gateway.*`). Ein Transport, der ins Netzwerk sendet, darf nie von `SimulatedTransport` erben und darf Weiterleitungen nicht folgen.

Systembefehle bleiben auch in der Produktiv-Firmware gesperrt.

Lege die Testentitäten im Gateway mit Speicherort **RAM** an.

## Was das Display verwalten kann

Angezeigt und änderbar ist alles, was das Gateway als Entität meldet und als änderbar kennzeichnet, auf jedem Heizkreis und beim Warmwasser. Dazu gehören Urlaub, Feiertage und Zeitprogramme. `EntityCatalog` liest das zur Laufzeit aus, es gibt keine feste Liste je Regler. Meldet das Gateway für einen Regler keine änderbare Urlaubs-Entität, kann auch das Display keine anbieten.

Gibt es mehrere Geräte eines Typs, etwa Regler und Raumgeräte oder drei Mischermodule, nennt das Gateway in seinen Listen nur das erste passende Gerät. `readEntities()` liest deshalb jeden Kreis einzeln, vergleicht mit den vorhandenen Werten und holt Fehlendes einzeln nach. Für nur einen Kreis gibt es `readCircuitEntities()`.

Manche Einstellungen sind änderbar, haben aber noch keinen Wert, beim RC300 zum Beispiel `absent`. Sie werden mit leerem `value` gemeldet. Die Oberfläche zeigt dann "unbekannt" und nicht "aus". Auswahltexte kommen in der Sprache des Gateways, also nie im Code mit festen Texten vergleichen.

Ausnahme ist das kleine 2,8"-Display. Mit `-DDEVICE_ROLE_SINGLE_ZONE_RC2XX=1` ändert es nur den einen Heizkreis, der ihm mit `assignCircuit()` zugewiesen ist, dazu Warmwasser (`dhw`) und Urlaub. Andere Heizkreise und Kesseleinstellungen lehnt der Client mit `OutsideCircuit` ab. Lesen darf es alles.

`thermostat/absent` und `thermostat/vacations` gehören zu keinem Heizkreis und können die ganze Anlage betreffen. `isSystemWideHoliday()` erkennt sie, die Oberfläche muss darauf hinweisen. Ihre Wirkung ist an einer echten Anlage noch ungeprüft.

Das Fernthermostat schränkt das nicht ein. Es ist nur der Weg, auf dem der Messwert des Sensors zum Regler kommt.

## Fernthermostat

- Welche Raumgeräte angeboten werden, folgt aus der Auswahlliste, die das Gateway für `control` meldet, und aus dem Sensor. Feuchtefähige Geräte erscheinen nur, wenn der Sensor Feuchte liefert. Der erste Eintrag ist der Vorschlag.

  | Hauptthermostat | mit Feuchte | nur Temperatur |
  | --- | --- | --- |
  | RC100, RC200, RC300, RC310 mit Kühlung | RC100H, RC200, RC100 | RC200, RC100 |
  | RC100, RC200, RC300, RC310 ohne Kühlung | RC200, RC100 | RC200, RC100 |
  | BC400 | RC100H, RC120RF, RC220, RC100 | RC100 |
  | UI800 | CR10H, CR20RF, RT800, CR10 | CR10 |
  | RC30, RC35 | RC20 | RC20 |
  | FW120 und ähnliche | FB10 | FB10 |

- RC100H ist für Anlagen gedacht, die kühlen. An einem Gaskessel stellte ein RC300 ihn nach wenigen Sekunden auf RC310 zurück. Angeboten wird er deshalb nur, wenn `hpmode` des Heizkreises nicht auf Heizen steht. Fehlt der Wert, fehlt auch RC100H. Die Feuchte zeigt das Display trotzdem an, sie geht dann nur nicht an die Heizung.
- Ein simulierter RC100 wurde an einem RC300 angenommen, nach vier Minuten kam aber die Störung A11(3113). Mit RC200 blieb sie aus, deshalb ist RC200 der Vorschlag.
- Bei RC200 ist `restrictsMaster` gesetzt: Der RC300/RC310 schränkt dann seine eigenen Einstellungen für den Heizkreis ein. Die Oberfläche muss darauf hinweisen.
- `readAssignment()` erkennt aus den EMS-Werten, wer im Raum eines Heizkreises misst. Ein Raumgerät am Bus oder in `control` ergibt `RoomDevice`. Ist keines da und es gibt trotzdem eine gemessene Raumtemperatur (`currtemp`), sitzt der Hauptregler dort: `Master`. Meldet er keine, hängt er am Kessel oder in einem anderen Kreis: `Free`.

  | Hauptregler | Grundlage |
  | --- | --- |
  | RC300, RC310 | Antworten eines echten Gateways gelesen; ohne Raumtemperatur nur aus Beispieltelegrammen im EMS-ESP-Quellcode |
  | RC35 | im EMS-ESP-Quellcode beschrieben ("0x7D00 if thermostat is mounted on boiler") |
  | BC400, UI800, Junkers/Bosch FW, RC30 | gleiche Regel, aus dem Quellcode abgeleitet, an keiner Anlage geprüft |

- Bei `Master`, `RoomDevice` ohne erreichbares Gerät und `Unknown` liefert `options()` das Ergebnis `ConfirmationRequired`, und `start()` braucht `confirmed = true`. `Unknown` kommt vor, wenn das Gateway noch keine Werte empfangen hat oder eine unbekannte Einstellung meldet. Anzeigen und Bedienen des Kreises ist davon unabhängig.
- Der Start wird verweigert bei Nur-Lese-Modus, fehlendem Hauptthermostat, echtem Raumgerät im selben Heizkreis oder wenn schon eine andere Quelle `remotetemp` liefert.
- Ein Raumgerät, das EMS-ESP selbst simuliert hat, kann bis zum Neustart des Gateways in dessen Geräteliste stehen bleiben. Solche Einträge sind an Adresse, Produktnummer und Versionsstand erkennbar. Dann ist der Start mit Bestätigung möglich, sofern `remotetemp` lesbar ist und niemand mehr sendet. Ein echtes Gerät kann zufällig denselben Stand haben, deshalb die Bestätigung.
- Der Ausgangswert von `control` wird vor dem ersten Schreiben dauerhaft gesichert.
- Die Feuchte wird erst 90 Sekunden nach dem Start gesendet, wenn der Hauptregler das Raumgerät behalten hat, und beim Beenden vor der Temperatur zurückgenommen. Fällt der Regler auf ein Raumgerät ohne Feuchte zurück, behält EMS-ESP sie sonst: Laut Quellcode bestätigt das simulierte Gerät dann keine Abfrage mehr am Bus.
- Nach dem Start dauert es einige Minuten, bis der Kessel das simulierte Raumgerät am Bus findet. So lange kann der Hauptregler melden, dass die Fernbedienung fehlt (an einem RC300 gesehen: A11 mit 3073 für Heizkreis 3). Dort verschwand die Meldung nach rund vier Minuten von selbst.
- In den ersten 90 Sekunden nach dem Start wird `control` alle 10 Sekunden geprüft. Hat der Hauptregler das Raumgerät nicht behalten, endet die Simulation mit `NotAccepted`, und der Ausgangswert wird wiederhergestellt. An einem RC300 hielt nur RC200, RC100 und RC100H fielen auf RC310 zurück. Ein abgelehntes Raumgerät fehlt danach bis zum Neustart des Displays in der Auswahl, außer es bliebe sonst keines übrig.
- Vor jedem Senden wird `control` zurückgelesen. Nennt es zweimal hintereinander ein anderes Raumgerät, benutzt der Hauptregler die Temperatur nicht. Das Display setzt `control` dann einmal neu, etwa nach einem Neustart des Reglers. Wird es innerhalb von 10 Minuten wieder verstellt, endet die Simulation mit `Replaced`, und die fremde Einstellung bleibt stehen.
- Gesendet wird alle 60 Sekunden. EMS-ESP verwirft gleiche Werte, die innerhalb von 55 Sekunden kommen.
- Ohne neue Messung wird nichts gesendet. Liefert der Sensor 4 Minuten lang nichts, wird sauber beendet und danach nicht von selbst neu gestartet.
- Beenden heißt: `remotetemp = -1`, danach `control` zurück auf den Ausgangswert. Das wird wiederholt, bis beides gelungen ist.

Der Zeitablauf für Fernthermostate im Gateway (`remote_timeout_en`) ist ab Werk aus. Fällt das Display ganz aus, regelt die Heizung sonst mit dem letzten Wert weiter. Vor dem echten Einsatz einschalten.

## Tests

`pio test -e native` führt alle Tests am PC aus. `test/test_core/` prüft diese Logik gegen `lib_standalone/mocks/`. Das simulierte Gateway führt auch gefährliche Anfragen aus und protokolliert sie, damit ein Loch im Schreibschutz auffällt.

## Annahmen und Grenzen

- Regler, Heizkreise, Raumgeräte und die Auswahl für `control` werden immer am Gateway abgefragt. Keine bestimmte Anlage wird vorausgesetzt.
- Pfade und Verhalten sind am Quellcode von EMS-ESP32 3.10.0-dev.41 geprüft, die benutzten Antwortfelder auch an 3.7.0, 3.7.2, 3.8.0 und 3.9.1. Mit einem RC300 wurden nur die Antworten gelesen, der Code selbst lief dort noch nicht.
- Hat das Gateway ein Raumgerät vor dem Regler erkannt, stehen Einstellungen ohne Wert für diesen Heizkreis (und die ohne Kreis) nicht in seinen Listen. Sie erscheinen dann erst, wenn sie einen Wert haben.
- Bis 3.6 ist die Antwort anders aufgebaut. Das wird als `UnsupportedFirmware` gemeldet.
- Vor 3.10 ist `remotetemp` nicht lesbar. Ob schon eine Hausautomation Werte liefert, lässt sich dann nicht erkennen (`otherSourceUnknown`). Die Oberfläche muss danach fragen.
- Das Fernthermostat ist nur für die Heizkreise 1 bis 4 möglich, das ist die Grenze von EMS-ESP. Erkannt werden bis zu 8 Heizkreise.
- Bei Junkers/Bosch simuliert EMS-ESP immer ein FB10. FB100 wird deshalb nicht angeboten.
- Der Rego 2000/3000 steht nicht in der Vorgabe, bekommt aber dieselbe Auswahl wie der RC310, weil das Gateway dieselbe Liste meldet.
