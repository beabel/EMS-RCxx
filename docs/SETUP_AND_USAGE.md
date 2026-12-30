Deutsch | [English](SETUP_AND_USAGE.en.md)

# Einrichten und benutzen

## Was gebraucht wird

- ein EMS-ESP32-Gateway mit EMS-ESP ab Version 3.7, das schon mit der Heizung läuft
- dessen Adresse und API-Key (im Gateway unter „Security“ beim Benutzer mit Schlüssel)
- eines der Displays aus der [README](../README.md#boards) und ein USB-Kabel
- ein WLAN mit 2,4 GHz

## Firmware aufspielen

Ohne eigenes Bauen: Aus dem [neuesten Release](https://github.com/beabel/EMS-RCxx/releases/latest) die Datei `-full.bin` für das Board laden und per USB ab Adresse `0x0` schreiben, zum Beispiel mit [esptool-js](https://espressif.github.io/esptool-js/) im Browser. Das setzt die Einstellungen zurück. Aus dem Quellcode:

```sh
pio run -e esp32-2432S028 -t upload
```

Das überträgt auch die Aufteilung des Flash. Einstellungen bleiben erhalten. Spätere Versionen kommen ohne Kabel: am Display unter „Mehr“ > „System“ > „Firmware-Update“ oder über die [Weboberfläche](WEB_INTERFACE.md#firmware-update).

## Erster Start

1. Sprache wählen.
2. Am Handy: mit dem WLAN `EMS-RCxx-XXXX` verbinden. Passwort und Einrichtungscode zeigt das Display. Die Seite öffnet sich von selbst, sonst http://192.168.4.1 aufrufen. Alternativ geht alles direkt am Display.
3. Eigenes WLAN wählen, dann Adresse und API-Key des Gateways eingeben.
4. 2,8"-Display: den Heizkreis wählen, den es bedient. 5"-Displays: wählen, was zu sehen sein soll.

Danach zeigt die Hauptseite Raum- und Wunschtemperatur. Alle Seiten beschreibt [USER_INTERFACE.md](USER_INTERFACE.md).

## Bild steht auf dem Kopf

Manche Displays sind verdreht eingebaut. Der Knopf „↺ 180°“ oben rechts bei der Sprachwahl und in der Einrichtung dreht Bild und Touch um 180°. Später geht es unter „Mehr“ > „Bild drehen“ oder in der Weboberfläche unter „Gerät“. Ist das Bild dagegen gespiegelt oder hat es falsche Farben, hilft beim 2,8"-Display die BOOT-Taste, siehe [Displaymodell](HARDWARE_AND_PINS.md).

## Ohne Gateway ausprobieren

In der Einrichtung „2. Gateway“ > „Ohne Gateway testen“ wählen, oder in der Weboberfläche „Ohne Gateway ausprobieren“. Das Display startet neu und zeigt eine erfundene Anlage: einen RC310 mit drei Heizkreisen und Warmwasser, auf den 5"-Displays dazu Mischer und Solar. WLAN ist dafür nicht nötig.

- Auf der Startseite steht „Simulation“. Alles lässt sich bedienen, auch Änderungen, die der Schreibschutz sonst sperrt. Räume und Speicher werden langsam warm.
- Mit dem echten Gateway spricht das Display dabei nie. Dessen Adresse und Schlüssel bleiben gespeichert, ebenso der gewählte Heizkreis.
- Änderungen an der erfundenen Anlage gelten bis zum Neustart. Die lernende Heizkurve ist in der Simulation aus.
- Mit angeschlossenem Raumsensor lässt sich auch „Für die Heizung nutzen“ ausprobieren. Dafür ist Heizkreis 3 frei, die beiden anderen haben schon ein Raumgerät.
- Zurück geht es an derselben Stelle mit „Simulation beenden“.

## Raumsensor

Ein angeschlossener Sensor wird von selbst erkannt. Pins und Typen stehen in [ROOM_SENSOR.md](ROOM_SENSOR.md). Ab Werk zeigt das Display seine Werte nur an. Soll es sie als Raumgerät an die Heizung geben, wähle Mehr > Raumsensor > „Für die Heizung nutzen“ und schalte im Gateway den Timeout für Raumgeräte ein. Ab Werk ist er aus. Fällt das Display aus, rechnet die Heizung sonst endlos mit der letzten Temperatur.

## Wenn etwas nicht geht

| Anzeige oder Verhalten | Ursache und Abhilfe |
| --- | --- |
| „Testbetrieb“ bei jeder Änderung | Der Schreibschutz ist an, siehe [CORE_LOGIC.md](CORE_LOGIC.md#schreibschutz). |
| Gateway nicht erreichbar | Adresse prüfen. Das Display versucht es alle 5 bis 30 Sekunden erneut. |
| API-Key falsch | Neu eingeben. Nach einer neuen Adresse verlangt ihn das Display immer. |
| WLAN fehlt | Nach 3 Minuten öffnet das Display wieder sein eigenes WLAN. |
| Neue Firmware ist nach einem Neustart wieder weg | Sie hatte sich noch nicht bewährt, siehe [Firmware-Update](WEB_INTERFACE.md#firmware-update). |
| Display startet von selbst neu | Serielle Ausgabe mit 115200 Baud ansehen. Die Zeile „letzter Neustart“ nennt den Grund, siehe [Dauerbetrieb](CONNECTION.md#dauerbetrieb). |
