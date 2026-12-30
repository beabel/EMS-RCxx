Deutsch | [English](SETUP_AND_USAGE.en.md)

# Einrichten und benutzen

## Was gebraucht wird

- ein EMS-ESP32-Gateway mit EMS-ESP ab Version 3.7, das schon mit der Heizung läuft
- dessen Adresse und API-Key (im Gateway unter „Security“ beim Benutzer mit Schlüssel)
- eines der Displays aus der [README](../README.md#boards) und ein USB-Kabel
- ein WLAN mit 2,4 GHz

## Firmware aufspielen

```sh
pio run -e esp32-2432S028 -t upload
```

Das überträgt auch die Aufteilung des Flash. Einstellungen bleiben erhalten. Spätere Versionen kommen ohne Kabel über die [Weboberfläche](WEB_INTERFACE.md#firmware-update).

## Erster Start

1. Sprache wählen.
2. Am Handy: mit dem WLAN `EMS-RCxx-XXXX` verbinden. Passwort und Einrichtungscode zeigt das Display. Die Seite öffnet sich von selbst, sonst http://192.168.4.1 aufrufen. Alternativ geht alles direkt am Display.
3. Eigenes WLAN wählen, dann Adresse und API-Key des Gateways eingeben.
4. 2,8"-Display: den Heizkreis wählen, den es bedient. 5"-Displays: wählen, was zu sehen sein soll.

Danach zeigt die Hauptseite Raum- und Wunschtemperatur. Alle Seiten beschreibt [USER_INTERFACE.md](USER_INTERFACE.md).

## Raumsensor

Ein angeschlossener Sensor wird von selbst erkannt. Pins und Typen stehen in [ROOM_SENSOR.md](ROOM_SENSOR.md). Soll das Display seine Werte als Raumgerät an die Heizung geben, schalte im Gateway den Timeout für Raumgeräte ein. Ab Werk ist er aus. Fällt das Display aus, rechnet die Heizung sonst endlos mit der letzten Temperatur.

## Wenn etwas nicht geht

| Anzeige oder Verhalten | Ursache und Abhilfe |
| --- | --- |
| „Testbetrieb“ bei jeder Änderung | Der Schreibschutz ist an, siehe [CORE_LOGIC.md](CORE_LOGIC.md#schreibschutz). |
| Gateway nicht erreichbar | Adresse prüfen. Das Display versucht es alle 5 bis 30 Sekunden erneut. |
| API-Key falsch | Neu eingeben. Nach einer neuen Adresse verlangt ihn das Display immer. |
| WLAN fehlt | Nach 3 Minuten öffnet das Display wieder sein eigenes WLAN. |
| Neue Firmware ist nach einem Neustart wieder weg | Sie hatte sich noch nicht bewährt, siehe [Firmware-Update](WEB_INTERFACE.md#firmware-update). |
| Display startet von selbst neu | Serielle Ausgabe mit 115200 Baud ansehen. Die Zeile „letzter Neustart“ nennt den Grund, siehe [Dauerbetrieb](CONNECTION.md#dauerbetrieb). |
