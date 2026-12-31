Deutsch | [English](USER_INTERFACE.en.md)

# Bedienoberfläche

Die Oberfläche liegt in `src/ui/` und baut auf LVGL 9 auf. Beide Größen nutzen denselben Code: Das 2,8"-Display (320×240) zeigt einen Heizkreis, die 5"-Displays (800×480) verwalten die ganze Anlage. Die Maße stehen in `metrics()` in `src/ui/widgets.cpp`, `kLarge` in `src/ui/ui.h` unterscheidet die Aufgaben. Die Texte gibt es in 14 Sprachen, siehe [Sprachen](#sprachen).

Was in welcher Menü-Tiefe zu sehen ist, vergleicht [MENU_LEVELS.md](MENU_LEVELS.md). In „Minimal“ gibt es nur die Startseite, `ui::minimal()` fragt das ab.

## Seiten auf 320×240

| Seite | Inhalt |
| --- | --- |
| Hauptseite | Raum- und Wunschtemperatur, Zustand, Störung, Sprung zu den übrigen Seiten |
| Heizung, Wasser | alles, was das Gateway für den Heizkreis und das Warmwasser meldet, ohne Urlaub |
| Mehr | Heizkurve, Messwerte, Menü-Tiefe, Sprache, Helligkeit, Ruhezustand, Bild drehen, Raumsensor, Handy, WLAN und Gateway, Zeitserver, System, Fachmann-PIN, Zurücksetzen |
| System | Versionen, Verbindung und Werte des Displays, siehe [Verbindung, System und Update](#verbindung-system-und-update) |
| Einrichtung | erscheint beim ersten Start nach der Wahl der Sprache: am Handy oder direkt am Display |

## Seiten auf 800×480

Links steht immer die Leiste mit den Bereichen Start, Wasser, Anlage und Mehr. Ein Bereich erscheint nur, wenn die Anlage ihn hat und er nicht abgewählt ist.

| Seite | Inhalt |
| --- | --- |
| Start | alle Heizkreise mit Raum- und Wunschtemperatur, Betriebsart und Tagesprogramm: bis zu vier je Seite. Darunter Warmwasser, Wärmeerzeuger und Solar |
| Heizkreis, Wasser | Themen links, Einträge rechts |
| Zeitprogramm | die ganze Woche als Leisten, daneben die Heizzeiten der gewählten Tage |
| Anlage | Messwerte von Kessel oder Wärmepumpe, Solar und Regelung. Antippen öffnet alle Werte |
| Verlauf | Kurven über 24 Stunden oder 7 Tage: Anlage (Außen, Vorlauf, Warmwasser, Kollektor) oder ein Heizkreis (Raum, Wunsch) |
| Mehr | wie auf 320×240, dazu „Anzeige“ und „Namen der Heizkreise“ |

- In der Einrichtung und unter „Mehr“ > „Anzeige“ wird gewählt, was das Display zeigt. Gespeichert wird das Abgewählte, deshalb erscheint ein neu eingebautes Gerät von selbst. Ist eine PIN vergeben, schützt sie die Auswahl.
- Auswahl und Namen lassen sich auch in der [Weboberfläche](WEB_INTERFACE.md) ändern.
- Abwählen blendet nur aus. An der Heizung ändert sich nichts.
- Namen der Heizkreise haben höchstens 16 Zeichen und gelten nur auf diesem Display.
- Der Heizkreis aus der Einrichtung ist hier der Raum, in dem das Display hängt. Er zählt für den Raumsensor und die lernende Heizkurve.
- Welche Werte in der Übersicht stehen, hängt an den Namen, die EMS-ESP meldet. Sie sind mit dem Quellcode von EMS-ESP 3.9.1 abgeglichen, aber an keiner Anlage mit Solar geprüft. Alles Übrige steht in der vollständigen Liste.

## Verbindung, System und Update

Auf 320×240 steht der Zustand von WLAN und Gateway oben rechts auf der Hauptseite, auf 800×480 auf jeder Seite unten in der Leiste. Antippen öffnet die Seite „System“.

| Farbe | WLAN-Symbol | „EMS“ (Gateway) |
| --- | --- | --- |
| Grün | verbunden | antwortet |
| Gelb | mit Dreieck: Empfang schwach (ab -78 dBm), mit Punkten: verbindet | verbindet |
| Rot mit Kreuz | nicht erreichbar | nicht erreichbar, Schlüssel falsch oder EMS-ESP zu alt |
| Grau | nicht eingerichtet, in der Simulation nicht nötig | nicht eingerichtet oder ohne WLAN nicht feststellbar |

- „System“ zeigt Firmware- und EMS-ESP-Version, WLAN, Empfang, Adressen, Laufzeit, Grund des letzten Neustarts, freien Speicher (daneben der kleinste Wert seit dem Start), Platz für die Firmware, Prozessor, Board und Display-Chip. Die Werte erneuern sich alle zwei Sekunden.
- „System“ > „Firmware-Update“ sucht beim Öffnen auf GitHub und installiert nach einer Rückfrage. Eine neue Version steht danach auch unter „Mehr“ und „System“. Ist eine PIN vergeben, schützt sie das Installieren. Es gelten dieselben Regeln wie in der [Weboberfläche](WEB_INTERFACE.md#firmware-update).
- Fehlt der Speicher für die Suche, sagt die Seite das. Erst ein Tipp auf „Neu suchen“ startet das Display dafür neu, danach öffnet sich die Seite von selbst mit dem Ergebnis.
- Die Werte liefert `hal::deviceValues()`, den Zustand bestimmt `src/ui/logic/connection.cpp`.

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
- Zeitprogramme bestehen am Display und im Browser aus Heizzeiten „von bis“ und einer Stufe für die übrige Zeit. Gleiche Tage stehen in einer Zeile (Mo–Fr). Die Tage oben lassen sich an- und abwählen, die Änderung gilt für alle gewählten. In Schaltpunkte rechnet erst `src/app/heat_plan.cpp` um, eine Heizzeit darf bis in den nächsten Morgen reichen.
- Steht die Zirkulation auf „Aus“ (`dhw/circmode`, am Regler oder am Wärmeerzeuger), erscheint ihr Zeitprogramm nicht, weder am Display noch im Browser. Die Betriebsart selbst bleibt ab „Erweitert“ sichtbar.
- Laden und Speichern laufen im Hintergrund (`src/app/program_job.cpp`), die Seite darf man dabei verlassen. Gesendet werden nur geänderte Schaltpunkte, jeder als eigener Auftrag. Mehrere Tage dauern deshalb. Lehnt das Gateway weitere Aufträge ab (Schreibbegrenzung), wartet das Display und macht dann weiter.
- Liefert das Gateway die Woche nicht am Stück, liest das Display jeden Schaltpunkt einzeln, beim RC35 sind das 42 Anfragen. Wechselt ein Programm zu oft, um als Heizzeiten zu erscheinen, bleibt es unverändert und lässt sich nur am Regler ändern.
- Störungen meldet EMS-ESP nur als Code, zum Beispiel `A01(816)`. Antippen erklärt häufige Codes und was zu tun ist. Grundlage sind die Servicehandbücher zu Logamatic EMS und EMS plus. Die Zuordnung steht in `src/ui/logic/fault.cpp`. Unbekannte Codes verweisen auf die Anleitung des Geräts.
- Die Verlaufskurven zeichnet das Display selbst auf, je 10 Minuten ein Mittelwert. Sie liegen im RAM (40 KB) und beginnen nach einem Neustart von vorn.
- Nach der Wartezeit („Ruhezustand“, ab Werk 5 Minuten) geht der Bildschirm aus oder zeigt gedimmt die Uhr („Im Ruhezustand“, 5 bis 40 % Helligkeit, ab Werk aus). Die Uhr zeigt dazu Raum- und Außentemperatur und, falls vorhanden, die Störung oder die fehlende Verbindung. Ohne Verbindung bleibt nur die Temperatur eines eigenen Raumsensors stehen. Jede Minute steht alles an einer anderen Stelle, sonst bleibt es auf dem Display danach schwach sichtbar. Heller als im Betrieb wird das Ruhebild nie. Die erste Berührung weckt nur. Auf den 5"-Displays zählt der Raum, in dem das Display hängt.
- Urlaub und Abwesenheit stellt man am Regler ein, das Display bietet sie nicht an. Läuft ein Urlaub, zeigt die Startseite „Urlaub, Programm ruht“, wenn der Regler das meldet.
- Die Fachmann-Ebene bleibt nach der PIN fünf Minuten ohne Bedienung offen. Nach fünf falschen Eingaben ist sie eine Minute gesperrt.
- Gilt eine geänderte Wunschtemperatur nur bis zum nächsten Schaltpunkt, steht ein ✕ davor. Tippen darauf hebt sie auf, dann gilt wieder das Zeitprogramm. Das gibt es bei RC300, RC310 und verwandten Reglern. Beim RC35 ist nicht belegt, wie sich die Temperatur aufheben lässt.
- „Heizt gerade“ gilt für den angezeigten Heizkreis: Er fordert Wärme an (`targetflowtemp`) und der Wärmeerzeuger heizt. Fordert er keine an, steht dort „Heizkreis ruht“. Meldet der Regler das nicht, und auf der Übersicht der 5"-Displays, steht „Wärmeerzeuger heizt“.
- „Aus“ als Wunschtemperatur heißt: Der Regler meldet 0, er heizt den Kreis gerade nicht.

## Für Entwickler

- `ui::begin()` einmal aus `setup()`, `ui::update()` in jedem Durchlauf von `loop()` vor `lv_timer_handler()`. Nichts in `src/ui/` wartet auf das Netz.
- Nur die oberste Seite besteht aus Widgets. Listen werden geblättert, das hält den Speicher klein.
- Feste Texte stehen nie im Code, sondern in `locales/`. `tr(Text::Save)` liefert den Text zum Schlüssel `save`.
- `HeatingService::circuit()`, `plant()` und `circuitProgram()` liefern die Werte der ganzen Anlage. Das 2,8"-Board liest weiterhin nur seinen Heizkreis.
- `src/ui/logic/` kommt ohne LVGL aus und wird in `test/test_ui/` geprüft.

Der Simulator bringt neun erfundene Anlagen mit (`--plant 0` bis `--plant 8`, `--plant -1` ist die Simulation aus der Firmware), stellt bei Skripten die Uhr auf Dienstag, 29.12.2026, 17:10 und spielt Skripte ab:

```sh
.pio/build/simulator_320x240/program --plant 1
.pio/build/simulator_320x240/program --plant 1 --script lib_standalone/simulator/scripts/rc35.txt --out bilder
```

`--new` startet ohne Einrichtung, `--lang fr` in einer anderen Sprache. Die Skripte sind auf Deutsch geschrieben und laufen in jeder Sprache. Bei jedem Bild meldet der Simulator abgeschnittene oder überlappende Texte und Zeichen, die in den Schriften fehlen. Die Skripte in `lib_standalone/simulator/scripts/` sind für 320×240 geschrieben, die mit `gross_` am Anfang für 800×480. Welche Anlage sie brauchen, steht am Anfang oder im Namen.

## Sprachen

Deutsch, Englisch, Niederländisch, Schwedisch, Polnisch, Norwegisch, Französisch, Türkisch, Italienisch, Slowakisch, Tschechisch, Ungarisch, Bulgarisch und Chinesisch, also dieselben wie bei EMS-ESP. Welche davon in der Firmware stecken, bestimmt `custom_locales` in `platformio.ini`. Die erste ist die Vorgabe.

| Board | Sprachen ab Werk | Grund |
| --- | --- | --- |
| 5"-Displays | alle | genug Flash |
| 2,8"-Display | Deutsch und Englisch | Flash fast voll. Andere Auswahl zum Beispiel `custom_locales = pl,en` |

- Das Display fragt beim ersten Start nach der Sprache, später steht sie unter „Mehr“ > „Sprache“. Datum, Dezimaltrennzeichen und Tastatur richten sich danach.
- Namen und Auswahltexte der Heizungswerte kommen vom Gateway in dessen Sprache. Damit alles zusammenpasst, dort dieselbe Sprache einstellen. Ein und Aus zeigt das Display immer in der eigenen Sprache. Eigene Namen haben vier Werte beim Warmwasser, weil EMS-ESP den Zustand `boiler/dhw/charging` und den Schalter `thermostat/dhw/charge` in mehreren Sprachen gleich nennt („Laden“): „Wird gerade erwärmt“, „Einmal aufheizen“ (`onetime`), „Extra-Warmwasser“ (`charge`) und „Dauer Extra-Wasser“ (`chargeduration`).
- Melden Wärmeerzeuger und Regelung dieselbe Einstellung für das Warmwasser, steht das Gerät davor, zum Beispiel „Regelung: Desinfizieren“.
- `locales/<Kürzel>.json` enthält die Texte des Displays (`display`) und der Weboberfläche (`web`). Maßgeblich ist `de.json`: Was dort steht, muss in jeder Sprache vorhanden sein, mit denselben Platzhaltern. `python scripts/generate_locales.py` prüft das, der Build ebenfalls.
- Eine neue Sprache braucht nur eine weitere Datei in `locales/` und ihr Kürzel in `custom_locales`. Andere Schriftzeichen als Latein, Kyrillisch und Chinesisch brauchen eine zusätzliche Schrift.
- Die Übersetzungen sind eigene Texte. Korrekturen sind willkommen.

## Schriften

`scripts/build_fonts.sh` erzeugt die Dateien in `src/ui/fonts/` aus Montserrat, Font Awesome Free Solid und Noto Sans SC. `ui_font_20_ext` ergänzt Buchstaben anderer europäischer Sprachen, `ui_font_28` nutzen nur die 5"-Displays. `ui_font_88` und `ui_font_160` enthalten nur Ziffern und Doppelpunkt für die Uhr im Ruhezustand. Kyrillisch und Chinesisch kommen nur in die Firmware, wenn die Sprache enthalten ist (`fallback.h`). Chinesisch umfasst die Zeichen der eigenen Texte und die in `locales/gateway_letters_zh.txt` für Texte des Gateways. Nach neuen chinesischen Texten die Schriften deshalb neu erzeugen. Alle drei Schriften stehen unter der SIL Open Font License 1.1.
