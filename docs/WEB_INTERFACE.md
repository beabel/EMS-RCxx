# Weboberfläche

Die Seite im Display dient der Einrichtung, dem Status und der Wartung. Heizungswerte lassen sich nur am Display ändern.

| Teil | Aufgabe |
| --- | --- |
| `interface/` | Seite in React und TypeScript, Deutsch und Englisch nach Browsersprache |
| `scripts/build_web.py` | baut die Seite vor der Firmware und legt sie komprimiert in `.pio/web/web_page.h` ab, braucht npm |
| `src/web/web_api.*` | Endpunkte und Anmeldung, ohne Arduino-Code |
| `src/web/web_server.*` | HTTP-Server auf dem ESP32, Umleitung im Einrichtungsmodus, Firmware-Update |
| `src/web/firmware_check.*` | prüft, ob eine Firmware zum Board passt |
| `src/app/heat_curve_job.*` | versorgt die lernende Heizkurve mit Werten, liest nur |
| `lib_standalone/web/` | Server für den PC mit den echten Endpunkten und einer ausgedachten Anlage |

Im Bündel steckt Preact statt React, der Quellcode bleibt React.

## Am PC ausprobieren

```sh
pio run -e simulator_web
.pio/build/simulator_web/program 8080 --neu
```

Danach http://localhost:8080 öffnen, der Einrichtungscode ist `TESTCODE`. Das WLAN „Falsch“ und das Gateway `falsch` schlagen absichtlich fehl. Ohne `--neu` ist alles schon eingerichtet. Für Änderungen an der Seite zusätzlich `npm run dev` in `interface/` starten.

## Zugang

- Erstes Passwort ist der Einrichtungscode, den das Display zeigt. Unter „Gerät“ lässt sich ein eigenes festlegen.
- Nach 5 falschen Versuchen ist die Anmeldung eine Minute gesperrt. Ohne Anfrage endet eine Sitzung nach einer Stunde, bei einem Neustart sofort.
- WLAN-Passwort, API-Key, PIN, Einrichtungscode und Webpasswort gibt kein Endpunkt aus. Ein leeres Feld lässt den Wert unverändert, `null` löscht ihn.
- Wird die Adresse des Gateways geändert, muss der API-Key neu eingegeben werden. Sonst ließe er sich an eine fremde Adresse schicken.
- Ändernde Anfragen brauchen eine Kopfzeile `Origin`, die zur Adresse des Displays passt. Das hält fremde Webseiten ab.
- Die Verbindung ist unverschlüsselt (HTTP). Wer im selben Netz mitliest, kann das Passwort sehen.

## Firmware-Update

Die Datei ist `.pio/build/<Umgebung>/firmware.bin`. Angenommen wird sie nur mit passender Board-Kennung und richtiger Prüfsumme. Läuft die neue Version nicht mindestens 30 Sekunden, startet beim nächsten Neustart wieder die alte.

## Endpunkte

| Pfad | Methode | Inhalt |
| --- | --- | --- |
| `/api/session` | GET | angemeldet ja oder nein, ohne Anmeldung erreichbar |
| `/api/login`, `/api/logout` | POST | `password` |
| `/api/password` | POST | `current`, `password` |
| `/api/status` | GET | Verbindung, Anlage, Messwerte, Heizkurve |
| `/api/settings` | GET, POST | Einstellungen, beim Schreiben genügen die geänderten Felder |
| `/api/networks` | GET, POST | Ergebnis der WLAN-Suche, Suche starten |
| `/api/firmware` | POST | Firmware-Datei als reiner Inhalt |
| `/api/restart` | POST | Neustart |

Fehler kommen als `{"error":"Kennung"}`.
