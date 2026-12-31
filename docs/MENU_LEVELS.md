Deutsch | [English](MENU_LEVELS.en.md)

# Menü-Tiefen im Vergleich

Die Menü-Tiefe bestimmt, was das Display zeigt und was sich dort ändern lässt. Ab Werk gilt „Standard“. Einstellen lässt sie sich am Display unter „Mehr“ > „Menü-Tiefe“ oder in der [Weboberfläche](WEB_INTERFACE.md) unter „Gerät“.

| Was | Minimal | Standard | Erweitert | Fachmann |
| --- | --- | --- | --- | --- |
| Gedacht für | vermietete Räume, Gäste | Alltag | wer die Heizung genauer einstellen will | Einrichtung und Service |
| Raumtemperatur, Uhrzeit, Tagesprogramm, Störung mit Erklärung | ja | ja | ja | ja |
| Wunschtemperatur | nur bis zum nächsten Schaltpunkt | ja | ja | ja |
| Warmwasser | Temperatur und „Einmal aufheizen“ | dazu Solltemperatur und Betriebsart | dazu Zirkulation, Desinfektion, Sparstufen | alles |
| Betriebsart, Party, Pause | – | ja | ja | ja |
| Zeitprogramme | nur der heutige Tag als Leiste | ja | ja | ja |
| Temperaturen je Stufe (Komfort, Absenken, Hand) | – | – | ja | ja |
| Heizkurve, Sommerbetrieb, Kühltemperatur | – | – | ja | ja |
| Regelungsart, Frostschutz, Vorlaufgrenzen, Raumeinfluss, unbekannte Einstellungen | – | – | – | ja |
| Messwerte | Raum, Außen, Warmwasser | die wichtigsten | mehr | alle |
| 5"-Display: Wärmeerzeuger, Solar, „Anlage“, „Verlauf“ | – | ja | ja | ja |
| Seite „Mehr“ mit WLAN, Sprache, Raumsensor, System, Update | – | ja | ja | ja |
| Fachmann-PIN, falls vergeben | nötig zum Einschalten am Display | – | – | nötig, gilt 5 Minuten |
| Zu einer anderen Menü-Tiefe wechseln | nur im Browser | am Display und im Browser | am Display und im Browser | am Display und im Browser |

Was davon wirklich erscheint, hängt am Regler: Das Display zeigt nur, was das Gateway meldet. Die Weboberfläche bleibt in jeder Menü-Tiefe gleich.

## Minimal

- Es gibt nur die Startseite. Auf dem 2,8"-Display steht dort der eigene Heizkreis, auf den 5"-Displays stehen alle Heizkreise, die unter „Anzeige“ nicht abgewählt sind. Für einen vermieteten Raum dort die übrigen abwählen.
- Die Wunschtemperatur lässt sich nur ändern, wenn sie danach von selbst wieder dem Zeitprogramm folgt: im Automatikbetrieb und bei Reglern, die `tempautotemp` kennen. Sonst sind − und + gesperrt, denn die Änderung wäre dauerhaft. Bei Reglern, die eine vorübergehende Temperatur aufheben können, geht das weiter mit dem ✕.
- „Einmal aufheizen“ erscheint, wenn der Wärmeerzeuger `boiler/dhw/onetime` meldet.
- Vor dem Einschalten zeigt das Display die Adresse der Weboberfläche und das Passwort. Beides notieren. Ohne WLAN lässt sich Minimal am Display nicht einschalten.
- Zurück geht es nur im Browser: „Gerät“ > „Umfang der Menüs am Display“. Das Display wechselt dann sofort.

### Vor dem Vermieten

1. Fachmann-PIN vergeben. Hat das Display kein WLAN mehr, etwa nach einem neuen Router, führt die Statuszeile nur mit der PIN zur Einrichtung.
2. In der Weboberfläche ein eigenes Passwort festlegen und gut aufheben. In Minimal lässt es sich am Display nicht zurücksetzen. Ist es verloren, hilft nur die Datei `-full.bin` per USB, sie löscht alle Einstellungen.
3. Im Router dem Display eine feste Adresse geben, damit die Weboberfläche erreichbar bleibt.
4. Sprache, Helligkeit und Ruhezustand einstellen. Die Sprache lässt sich nur am Display ändern, also nicht mehr in Minimal.

Ohne PIN hilft bei fehlendem WLAN der eigene Zugangspunkt, den das Display nach 3 Minuten öffnet. Sein Passwort ist der Einrichtungscode, den es in Minimal nicht mehr zeigt.

Die Zuordnung der einzelnen Werte steht in `src/ui/logic/entity_rules.cpp`.
