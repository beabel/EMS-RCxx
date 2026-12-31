Deutsch | [English](README.en.md)

# EMS-RCxx

Touch-Display zur Bedienung einer Heizung über die REST-API eines vorhandenen [EMS-ESP32](https://github.com/emsesp/EMS-ESP32)-Gateways.

Mit einem Temperatursensor wird das Display zum günstigen Raumgerät anstelle eines RC200, ohne Buskabel zur Heizung. Es meldet die Raumtemperatur über WLAN und das Gateway an den Regler und kann mehr als das Original: farbige Touch-Bedienung, Weboberfläche im Browser, Updates über WLAN, dazu Zeitprogramme und Warmwasser am selben Gerät. Strom braucht das Display weiterhin, zum Beispiel über ein USB-Netzteil. An einer echten Anlage geprüft ist das bisher als RC200 an einem RC300, je nach Regler werden auch andere Raumgeräte angeboten.

**Stand:** Die Firmware läuft auf dem 2,8"-Display, die 5"-Boards sind noch nicht am Gerät erprobt. Änderungen am Display wirken sofort auf die Heizung. An einer echten Anlage geprüft sind bisher ein RC300 mit Betriebsart, Zeitprogramm, Warmwasser und dem Raumsensor als RC200, andere Regler nur in der Simulation.

Fertige Firmware steht unter [Releases](https://github.com/beabel/EMS-RCxx/releases), Anleitung mit Bildern und Live-Demo unter [beabel.github.io/EMS-RCxx](https://beabel.github.io/EMS-RCxx/de/).

## Boards

| Umgebung | Gerät | Rolle |
| --- | --- | --- |
| `esp32-2432S028` | 2,8", 320×240, ohne PSRAM | Raum-Bedieneinheit für einen Heizkreis |
| `esp32-8048S050C` | 5", 800×480, kapazitiver Touch | System-Bedieneinheit |
| `es3r50t` | 5", 800×480, resistiver Touch | System-Bedieneinheit |

Pins und Stecker stehen in [docs/HARDWARE_AND_PINS.md](docs/HARDWARE_AND_PINS.md), der Raumsensor in [docs/ROOM_SENSOR.md](docs/ROOM_SENSOR.md).

## Bauen

[PlatformIO](https://platformio.org/install) und Node.js ab Version 22 werden gebraucht.

```sh
pio run -e esp32-2432S028             # Firmware bauen
pio run -e esp32-2432S028 -t upload   # auf das Board laden
pio test -e native                    # Unit-Tests am PC
pio run -e simulator_800x480          # 5"-Oberfläche für den PC, braucht SDL2
pio run -e simulator_320x240          # dasselbe für das 2,8"-Display

cd interface
npm ci
npm run dev                           # Weboberfläche im Browser, siehe docs/WEB_INTERFACE.md
```

Die Live-Demo für den Browser baut `python scripts/build_demo.py`, dafür wird zusätzlich [Emscripten](https://emscripten.org/docs/getting_started/downloads.html) gebraucht. Danach läuft `website/demo/index.html` per Doppelklick oder auf jedem Webspace. Display und Weboberfläche sind die echten, nur die Anlage ist simuliert. GitHub Pages veröffentlicht `website/` bei jeder Änderung auf `dev` (`.github/workflows/website.yml`), Anleitung und Demo zeigen also immer den Entwicklungsstand. Was es in der stabilen Version noch nicht gibt, trägt in der Anleitung die Kennzeichnung „Dev“ (`class="dev"`). Mit dem nächsten stabilen Release fällt sie weg. Dafür muss unter „Settings“ > „Pages“ als Quelle „GitHub Actions“ gewählt sein.

Der Simulator liegt unter `.pio/build/<Umgebung>/program`.

Einrichtung, Ausprobieren ohne Gateway und Hilfe bei Problemen stehen in [docs/SETUP_AND_USAGE.md](docs/SETUP_AND_USAGE.md).

WLAN und Verbindung zum Gateway beschreibt [docs/CONNECTION.md](docs/CONNECTION.md), die Weboberfläche [docs/WEB_INTERFACE.md](docs/WEB_INTERFACE.md), die Bedienung am Display [docs/USER_INTERFACE.md](docs/USER_INTERFACE.md), den Unterschied der Menü-Tiefen [docs/MENU_LEVELS.md](docs/MENU_LEVELS.md), die lernende Heizkurve [docs/HEAT_CURVE.md](docs/HEAT_CURVE.md).

## Zugangsdaten

Adresse und API-Key des Gateways stehen nur in der lokalen Datei `test/live_gateway_safe_test/.env`. Vorlage ist die `.env.example` im selben Ordner. Git ignoriert die `.env`, eigene PlatformIO-Einstellungen in `pio_local.ini` und Sicherungen des Displays.

Das Skript `gateway_auslesen.py` im selben Ordner liest damit das echte Gateway aus, ohne etwas zu ändern. Es braucht Python ab 3.9. Der Bericht `letzter_lauf.log` enthält Daten der eigenen Anlage und wird ebenfalls ignoriert.

## Verzeichnisse

| Ordner | Inhalt |
| --- | --- |
| `boards/` | Board-Definitionen für PlatformIO |
| `include/` | LVGL-Konfiguration |
| `src/app/` | Einstellungen und Verbindung zwischen Oberfläche und Gateway |
| `src/core/` | Kernlogik ohne Hardware, siehe [docs/CORE_LOGIC.md](docs/CORE_LOGIC.md) |
| `src/hal/` | alles, was die Hardware braucht: Display, Touch, WLAN, Sensor, Speicher, Board-Eigenschaften |
| `src/ui/` | Oberfläche mit LVGL |
| `src/web/` | Webserver, Einrichtung und Firmware-Update |
| `interface/` | Weboberfläche mit React und TypeScript |
| `locales/` | Texte aller Sprachen für Display und Weboberfläche, siehe [docs/USER_INTERFACE.md](docs/USER_INTERFACE.md#sprachen) |
| `scripts/` | baut die Weboberfläche und die Texte aller Sprachen vor der Firmware, erzeugt die Schriften, stellt die Dateien für einen Release zusammen |
| `lib_standalone/` | Simulator und Nachbildungen für den PC |
| `website/` | Webseite: Anleitung mit Bildern auf Deutsch und Englisch, Live-Demo. Läuft auf jedem Webspace. `scripts/build_guide_images.py` erzeugt die Bilder aus dem Simulator |
| `test/` | Unit-Tests und Live-Test |

## Dokumentation in zwei Sprachen

Jedes Dokument gibt es auf Deutsch (`NAME.md`) und auf Englisch (`NAME.en.md`). Änderungen kommen immer in beide Fassungen, im selben Commit. Links zeigen auf die Fassung in derselben Sprache.

## Projekt unterstützen

Wenn dir EMS-RCxx gefällt, freue ich mich über eine Spende:

[![Buy Me a Coffee](.github/images/buy-me-a-coffee.svg)](https://buymeacoffee.com/kunigunde) [![PayPal](.github/images/paypal.svg)](https://paypal.me/pleissa) [![thanks.dev](.github/images/thanks-dev.svg)](https://thanks.dev/u/gh/beabel)

## Lizenzen

EMS-RCxx steht wie EMS-ESP32 unter der [GNU General Public License, Version 3](LICENSE) (GPL-3.0). Wer die Firmware weitergibt, auch verändert, muss den Quellcode unter derselben Lizenz mitliefern oder anbieten.

Lizenzen der verwendeten Bibliotheken und Schriften: [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)
