Deutsch | [English](CONNECTION.en.md)

# WLAN und Gateway-Verbindung

Alle Netzwerkzugriffe laufen in einem eigenen Task (`src/hal/network_task`), die Oberfläche wartet nie darauf.

| Datei | Aufgabe |
| --- | --- |
| `src/hal/settings_store` | Einstellungen im NVS, Namensraum `settings` |
| `src/app/wifi_flow` | Ablauf: verbinden, neu verbinden, Zugangspunkt öffnen und schließen |
| `src/hal/wifi` | Funkmodul, Netzwerksuche, Uhrzeit |
| `src/app/time_server` | Auswahl des Zeitservers |
| `src/hal/http_transport` | HTTP-Anfragen an das Gateway |
| `src/app/heating_service_impl` | Anlage erkennen, Werte abfragen, Listen laden, Aufträge ausführen, Jobs aufrufen |
| `src/app/item_list` | kompakter Speicher für eine geöffnete Liste |

Die Dateien in `src/app/` kommen ohne Arduino aus und laufen in den Tests am PC.

## WLAN

- Ohne Zugangsdaten öffnet das Display den Zugangspunkt `EMS-RCxx-XXXX`. Er ist immer mit WPA2 geschützt, das Passwort (`setupCode`) zeigt nur das Display.
- Nach neuen Zugangsdaten bleibt er offen, bis 2 Minuten nach der ersten Verbindung.
- Fehlt das WLAN 3 Minuten lang, geht er wieder auf. Das Display versucht währenddessen weiter, sich zu verbinden, mit 5 bis 60 Sekunden Pause.
- Hat das WLAN mehrere Sender mit demselben Namen (Mesh, Repeater), nimmt das Display beim Verbinden den stärksten. Dafür sucht es alle Kanäle ab, das dauert wenige Sekunden.
- Bleibt der Empfang 3 Minuten lang schwach (-75 dBm oder weniger), sucht es nach einem Sender, der mindestens 10 dB stärker ist, und wechselt dorthin. Danach sucht es frühestens nach 15 Minuten wieder. Während eines Schreibauftrags, eines Updates oder der Einrichtung wechselt es nicht. Beim Wechsel ist die Verbindung wenige Sekunden weg, neue Aufträge warten so lange. In Netzen mit verstecktem Namen gibt es keinen Wechsel.
- Die Uhrzeit kommt von einem Zeitserver. Ohne eigene Angabe nimmt das Display den, der im Gateway eingetragen und dort eingeschaltet ist (`ntp` in `/api/system/info`), und fragt `pool.ntp.org`, wenn er nicht antwortet. Ein eigener Zeitserver gilt allein. Einstellbar unter „Mehr“ > „Zeitserver“ und in der Weboberfläche unter „Gerät“ > „Anzeige“.
- Die Zeitzone wird im Display eingestellt. Das Gateway nennt in dieser Antwort nur ihren Namen, nicht die Regel für die Sommerzeit.
- Antwortet kein Zeitserver, übernimmt das Display die Uhrzeit des Gateways, wenn dessen Uhr gestellt ist. Sonst bleibt `localTime()` 0.

## Gateway

| Zustand (`Link`) | Bedeutung | Nächster Versuch |
| --- | --- | --- |
| `NotConfigured` | WLAN oder Gateway-Adresse fehlt oder die Adresse ist ungültig | nach Eingabe |
| `WifiConnecting` | WLAN verbindet, oder das Ergebnis des ersten Gatewayzugriffs steht noch aus | |
| `WifiFailed` | WLAN nicht gefunden oder Passwort falsch | 5 bis 60 s |
| `GatewayUnreachable` | keine oder unlesbare Antwort, zweimal hintereinander | 5 bis 30 s |
| `Unauthorized` | API-Key fehlt oder ist falsch | 5 bis 30 s |
| `UnsupportedFirmware` | EMS-ESP älter als 3.7 | 5 bis 30 s |
| `Online` | Werte sind aktuell | |

- Hauptwerte alle 10 s, offene Liste alle 30 s, Zeitprogramme alle 2 Minuten, Anlage alle 5 Minuten. 2 s nach einem Schreibauftrag wird neu gelesen.
- Beim Auffrischen einer Liste kommen nur die Werte neu. Bezeichnung, Grenzen und Auswahl bleiben, bis die Liste neu geöffnet wird. Das spart bei Anlagen mit mehreren Reglern Hunderte Anfragen je Minute.
- Eine Antwort darf höchstens 256 KB groß sein und 20 s dauern, sonst gilt sie als unlesbar.
- Ohne Verbindung sind die Hauptwerte leer. Ein alter Wert soll nicht wie ein aktueller aussehen.
- Ohne Verbindung wird ein Schreibauftrag sofort abgelehnt und nie später nachgeholt.
- Meldet ein Auftrag `TransportError`, kann er trotzdem angekommen sein.
- Als Gateway-Adresse gilt nur Name oder IP-Adresse, wahlweise mit Port. Pfade werden abgelehnt, sie kämen an der Prüfung in `SafetyGuard` vorbei. Weiterleitungen werden nicht verfolgt.
- Bei einem Wechsel von Heizkreis oder Gateway ruft der Dienst erst `GatewayJob::release()` auf. Ein Kreiswechsel wartet, bis alle Jobs fertig sind, ein Gatewaywechsel höchstens 60 s.

## Speicher

| | |
| --- | --- |
| Stapel des Netzwerk-Tasks | 8 KB |
| Stapel der Anzeige (`loop()`) | 10 KB |
| Offene Liste auf dem 2,8"-Display | höchstens 24 KB, beim Auffrischen kurz doppelt |
| LVGL auf dem 2,8"-Display | fester Block von 32 KB, gemessene Spitze 16 KB |
| HTTP-Puffer | 1 KB Empfang, 640 Byte Senden, 512 Byte Lesepuffer |

Bei jedem Zustandswechsel stehen freier Heap und Stapelreserve auf der seriellen Schnittstelle, aber keine Adressen oder Zugangsdaten.

## Dauerbetrieb

`src/hal/diagnostics` schreibt beim Start den Grund des letzten Neustarts und jede Minute eine Zeile mit Laufzeit, freiem Heap, dessen Minimum, dem größten freien Block, den Stapelreserven und dem Speicherbedarf der Oberfläche.

Das Display startet neu, wenn

- die Oberfläche 20 s lang nicht weiterläuft,
- der Netzwerk-Task Kern 0 so lange nicht freigibt,
- der Netzwerk-Task 3 Minuten lang kein Lebenszeichen gibt.

## Grenzen

- WLAN-Passwort und API-Key liegen unverschlüsselt im NVS. Wer das Gerät in der Hand hat, kann sie auslesen.
- Das Gateway spricht nur HTTP. Der API-Key geht unverschlüsselt durch das Heimnetz.
- Funkmodul, NVS und HTTP-Client sind bisher nur gebaut, nicht auf einem Display gelaufen.
