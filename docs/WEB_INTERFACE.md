Deutsch | [English](WEB_INTERFACE.en.md)

# Weboberfläche

Die Seite im Display dient der Einrichtung, dem Status und der Wartung. An der Heizung ändert sie nur die Zeitprogramme, alles andere geht am Display.

| Teil | Aufgabe |
| --- | --- |
| `interface/` | Seite in React und TypeScript, Sprache nach dem Browser, sonst Englisch. Texte in `locales/`, siehe [Sprachen](USER_INTERFACE.md#sprachen) |
| `scripts/build_web.py` | baut die Seite vor der Firmware und legt sie komprimiert in `.pio/web/<Sprachen>/web_page.h` ab, braucht npm |
| `src/web/web_api.*` | Endpunkte und Anmeldung, ohne Arduino-Code |
| `src/web/web_server.*` | HTTP-Server auf dem ESP32, Umleitung im Einrichtungsmodus, Firmware-Update |
| `src/app/firmware_check.*`, `firmware_receiver.*` | prüfen, ob eine Firmware vollständig ist und zum Board passt |
| `src/app/updater.*` | sucht und lädt Versionen von GitHub, ohne Arduino-Code |
| `src/hal/firmware_update.*` | HTTPS und Schreiben in den Flash |
| `src/app/heat_curve_job.*` | versorgt die lernende Heizkurve mit Werten, liest nur |
| `lib_standalone/web/` | Server für den PC mit den echten Endpunkten und einer ausgedachten Anlage |

Unter jeder Seite stehen nach der Einrichtung Links zum Spenden. Es sind reine Links, die Seite lädt nichts von fremden Servern. Dieselben Ziele stehen in `.github/FUNDING.yml` und in der README.

In breiten Fenstern stehen die Karten nebeneinander, am Handy untereinander.

Im Bündel steckt Preact statt React, der Quellcode bleibt React.

## Am PC ausprobieren

```sh
pio run -e simulator_web
.pio/build/simulator_web/program 8080 --neu
```

Danach http://localhost:8080 öffnen, der Einrichtungscode ist `TESTCODE`. Das WLAN „Falsch“ und das Gateway `falsch` schlagen absichtlich fehl. Ohne `--neu` ist alles schon eingerichtet. Für Änderungen an der Seite zusätzlich `npm run dev` in `interface/` starten.

`simulator_web_800x480` zeigt dieselbe Seite für die 5"-Displays.

Nach dem Speichern des Gateways steht direkt am Formular, ob es antwortet und den API-Key annimmt. In der Simulation ist die ganze Seite ohne Einrichtung erreichbar. Beginnt oder endet sie, startet das Display neu, die Seite kündigt das an und verlangt danach eine neue Anmeldung. Eine Firmware-Datei lässt sich auch während der Einrichtung hochladen.

Der Webserver hat 8 KB Stapel. Kopien von `Settings` gehören deshalb in den Endpunkten auf den Heap (`loadSettings()`), sonst startet das Display beim Speichern neu. Jeden neuen Tiefststand meldet die serielle Ausgabe als „Webserver: Stapelreserve“.

## Displays für die ganze Anlage

Auf den 5"-Displays steht unter „Verbindung“ statt der Wahl eines Heizkreises die Karte „Anzeige“: was das Display zeigt, eigene Namen der Heizkreise und der Raum, in dem das Display hängt. In der Einrichtung ist sie der letzte Schritt. Die Regeln dazu stehen in [USER_INTERFACE.md](USER_INTERFACE.md).

Die Übersicht zeigt dort alle Heizkreise, Warmwasser, Wärmeerzeuger und Solar, ohne das unter „Anzeige“ Abgewählte. Die Werte stehen in `/api/status` unter `overview`. Das 2,8"-Display zeigt nur seinen Heizkreis.

- `hiddenCircuits` und `hiddenParts` sind Bitmasken des Abgewählten, `circuitNames` enthält immer alle acht Namen mit je höchstens 16 Byte.
- Auf dem 2,8"-Display gibt es diese Felder nicht, Schreiben lehnt es ab.
- Die PIN schützt nur die Bedienung am Display. Hier gilt das Passwort der Weboberfläche.

## Zeitprogramme

- Zur Auswahl stehen die Zeitprogramme aller Heizkreise, von Warmwasser und Zirkulation, ohne das unter „Anzeige“ Abgewählte. Das 2,8"-Display zeigt nur seinen Heizkreis.
- Griffe an den Tagesleisten und die Auswahlfelder daneben ändern dasselbe. Umgerechnet, geprüft und geschrieben wird im Display, mit demselben Schreibschutz wie dort.
- Im Speicher liegt immer nur ein Programm. Ist am Display inzwischen ein anderes offen, lädt die Seite ihres vor dem Speichern neu. Wurde es zwischendurch geändert, lehnt sie das Speichern ab.
- Es genügt das Passwort der Weboberfläche, die PIN gilt nur am Display.

## Zugang

- Erstes Passwort ist der Einrichtungscode, den das Display zeigt. Unter „Gerät“ lässt sich ein eigenes festlegen.
- Nach 5 falschen Versuchen ist die Anmeldung eine Minute gesperrt. Ohne Anfrage endet eine Sitzung nach einer Stunde, bei einem Neustart sofort.
- „Angemeldet bleiben“ gilt bis zu ein Jahr und übersteht Neustarts. Das Display merkt sich die drei neuesten solchen Anmeldungen. Sie enden beim Abmelden, wenn das Passwort geändert wird (außer im eigenen Browser) und wenn am Display der Webzugang zurückgesetzt wird.
- WLAN-Passwort, API-Key, PIN, Einrichtungscode und Webpasswort gibt kein Endpunkt aus. Ein leeres Feld lässt den Wert unverändert, `null` löscht ihn.
- Wird die Adresse des Gateways geändert, muss der API-Key neu eingegeben werden. Sonst ließe er sich an eine fremde Adresse schicken.
- Ändernde Anfragen brauchen eine Kopfzeile `Origin`, die zur Adresse des Displays passt. Das hält fremde Webseiten ab.
- Die Verbindung ist unverschlüsselt (HTTP). Wer im selben Netz mitliest, kann das Passwort sehen.

## Firmware-Update

Unter „Gerät“ gibt es zwei Wege, den ersten auch am Display unter „Mehr“ > „System“ > „Firmware-Update“:

- **Von GitHub:** Das Display liest `firmware.json` aus den Releases dieses Repositorys und bietet nur die Datei für das eigene Board an. Es sucht erst, wenn jemand die Seite öffnet, und installiert nur auf Klick. Das Repository muss öffentlich sein, ein Zugangstoken gibt es nicht.
- **Eigene Datei:** `.bin` hochladen, auf Wunsch zusammen mit der `.md5`. Eigene Builds liegen unter `.pio/build/<Umgebung>/firmware.bin`.

Umgeschaltet wird erst, wenn Größe, Board-Kennung, Prüfsumme der Firmware und MD5-Summe stimmen. Sonst bleibt die alte Version aktiv. Die neue muss sich erst bewähren: 1 Minute Verbindung zum Gateway, 5 Minuten Laufzeit oder ein Neustart über die Weboberfläche. Vorher bringt jeder Neustart die alte zurück, auch ein Absturz oder ein gezogener Stecker. Läuft die Anzeige nicht, bestätigt sich die neue Version nicht von selbst. Die Einstellungen bleiben erhalten.

Suche und Download belegen am 2,8"-Display rund 70 KB für HTTPS. Im normalen Betrieb beginnen sie deshalb nur mit mindestens 100 KB freiem Speicher. Fehlt er wie auf dem 2,8"-Display, startet es in einen Update-Modus: Dort laufen nur WLAN, ein Hinweis auf dem Display und der Auftrag. Danach startet es noch einmal und zeigt das Ergebnis am Display und in der Weboberfläche. Das passiert nur nach einem Klick, das Öffnen der Seite allein löst keinen Neustart aus. Klappt etwas nicht, startet das Display nach spätestens 15 Minuten normal.

Die MD5-Summe erkennt beschädigte Dateien, aber keine gefälschten. Beim Weg über GitHub prüft das Display deshalb das HTTPS-Zertifikat und lädt nur von `github.com` und `*.githubusercontent.com`. Signiert ist die Firmware nicht: Wer Releases im Repository anlegen darf, bestimmt, was angeboten wird.

### Release anlegen

1. Version in `src/version.h` setzen, alle drei Boards bauen.
2. `python scripts/build_release.py` legt die Dateien in `.pio/release/` ab. Die `-full.bin` ist für die erste Installation per USB ab Adresse `0x0`, das Display bietet sie nicht als Update an.
3. Release auf GitHub mit allen Dateien aus diesem Ordner anlegen:

| Kanal | Version | Tag | Art |
| --- | --- | --- | --- |
| Stabil | `0.2.0` | `v0.2.0` | normaler Release, als neuester markiert |
| Entwicklung | `0.2.0-dev.2` | immer `dev`, Dateien ersetzen | Vorabversion |

Eine Entwicklungsversion trägt die Nummer der stabilen Version, auf der sie aufbaut: `0.2.0-dev.2` ist neuer als `0.2.0` und älter als `0.3.0`. Bis 0.1.0 war es umgekehrt, `0.2.0-dev.1` erschien noch vor 0.2.0.

## Endpunkte

| Pfad | Methode | Inhalt |
| --- | --- | --- |
| `/api/session` | GET | angemeldet ja oder nein, ohne Anmeldung erreichbar |
| `/api/login`, `/api/logout` | POST | `password` |
| `/api/password` | POST | `current`, `password` |
| `/api/status` | GET | Verbindung, Anlage, Messwerte, Heizkurve |
| `/api/settings` | GET, POST | Einstellungen, beim Schreiben genügen die geänderten Felder |
| `/api/networks` | GET, POST | Ergebnis der WLAN-Suche, Suche starten |
| `/api/programs` | GET | Liste der Zeitprogramme, das zuletzt geöffnete mit Heizzeiten, Fortschritt beim Laden und Speichern |
| `/api/programs/open` | POST | `id` |
| `/api/programs/save` | POST | `id`, `revision`, `days` (Bit 0 = Montag), `day` mit `rest` und `periods` |
| `/api/update` | GET | installierte Version, gefundene Versionen, Fortschritt |
| `/api/update/check` | POST | auf GitHub nach Versionen suchen, `automatic: true` verhindert dafür einen Neustart |
| `/api/update/install` | POST | `channel`: `stable` oder `dev` |
| `/api/firmware` | POST | Firmware-Datei als reiner Inhalt, MD5-Summe wahlweise in der Kopfzeile `X-MD5` |
| `/api/restart` | POST | Neustart |

Fehler kommen als `{"error":"Kennung"}`.
