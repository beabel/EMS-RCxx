Deutsch | [English](USER_INTERFACE.en.md)

# Bedienoberfläche

Die Oberfläche liegt in `src/ui/` und baut auf LVGL 9 auf. Sie ist für 320×240 entworfen, die 5"-Boards nutzen dieselben Seiten mit größeren Maßen (`metrics()` in `src/ui/widgets.cpp`). Die eigenen Texte des Displays sind bisher nur auf Deutsch vorhanden, Bezeichnungen vom Gateway kommen in dessen Sprache.

## Seiten

| Seite | Inhalt |
| --- | --- |
| Hauptseite | Raum- und Wunschtemperatur, Zustand, Störung, Sprung zu den übrigen Seiten |
| Heizung, Wasser, Urlaub | alles, was das Gateway für den Heizkreis, das Warmwasser und den Urlaub meldet |
| Mehr | Heizkurve, Messwerte, Menü-Tiefe, Helligkeit, Raumsensor, Handy, WLAN und Gateway, Fachmann-PIN, Zurücksetzen |
| Einrichtung | erscheint beim ersten Start: am Handy oder direkt am Display |

## Regeln

- Was bedienbar ist, entscheidet allein das Gateway. `src/ui/logic/entity_rules.cpp` ordnet bekannte Namen in Themen und Menü-Tiefen ein. Unbekannte Einstellungen erscheinen unter „Fachmann“ in „Weitere“.
- Raumtemperaturen lassen sich von 5 bis 30 °C einstellen, Warmwasser von 20 bis 80 °C. Über 60 °C erscheint eine Warnung.
- Zeitprogramme, Grenzen nach `thermostat.cpp` von EMS-ESP:

  | Regler | Plätze | Raster | Besonderheit |
  | --- | --- | --- | --- |
  | RC300, RC310, BC400, UI800 (Heizkreis, Warmwasser, Zirkulation) | 6 je Tag | 15 min | Reihenfolge frei, das Display sortiert |
  | RC200, CW100, CR120, CR50 (Heizkreis) | 6 je Tag | 15 min | Stufen fest, Uhrzeiten müssen aufsteigen |
  | RC35, RC30, RC20 (Heizkreis, je nach Regler Warmwasser und Zirkulation) | 42 je Woche | 10 min | keine Grenze je Tag |

- Die Hauptseite zeigt den heutigen Tag als Leiste mit der aktuellen Uhrzeit. Dafür liest das Display `thermostat/hc<x>/switchprogram` (EMS-ESP ab 3.10, Regler der Reihen RC300 und RC100/CW100). Fehlt das, zeigt es nur die Betriebsart.
- Eine geänderte Wunschtemperatur gilt im Automatikbetrieb bis zum nächsten Schaltpunkt, wenn der Regler `tempautotemp` kennt. In den anderen Betriebsarten gilt sie dauerhaft.
- Ein Urlaubszeitraum lässt sich über das Gateway nicht löschen. „Beenden“ setzt ihn deshalb in die Vergangenheit.
- Die Fachmann-Ebene bleibt nach der PIN fünf Minuten ohne Bedienung offen. Nach fünf falschen Eingaben ist sie eine Minute gesperrt.
- Mit `TEST_SAFE_MODE` meldet das Display bei Änderungen „Testbetrieb“ und sendet nichts an die Heizung.

## Für Entwickler

- `ui::begin()` einmal aus `setup()`, `ui::update()` in jedem Durchlauf von `loop()` vor `lv_timer_handler()`. Nichts in `src/ui/` wartet auf das Netz.
- Nur die oberste Seite besteht aus Widgets. Listen werden geblättert, das hält den Speicher klein.
- `src/ui/logic/` kommt ohne LVGL aus und wird in `test/test_ui/` geprüft.

Der Simulator bringt sechs erfundene Anlagen mit (`--plant 0` bis `--plant 5`), stellt bei Skripten die Uhr auf Dienstag, 29.12.2026, 17:10 und spielt Skripte ab:

```sh
.pio/build/simulator_320x240/program --plant 1
.pio/build/simulator_320x240/program --plant 1 --script lib_standalone/simulator/scripts/rc35.txt --out bilder
```

`--new` startet ohne Einrichtung, `--locked` mit Schreibschutz. Die Skripte in `lib_standalone/simulator/scripts/` sind für 320×240 geschrieben, welche Anlage sie brauchen, steht am Anfang oder im Namen.

## Schriften

`scripts/build_fonts.sh` erzeugt die Dateien in `src/ui/fonts/` aus Montserrat und Font Awesome Free Solid. Beide Schriften stehen unter der SIL Open Font License 1.1.
