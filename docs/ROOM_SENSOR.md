Deutsch | [English](ROOM_SENSOR.en.md)

# Raumsensor

Der Sensor ist optional. Ohne ihn ist das Display eine reine Bedieneinheit. Mit ihm zeigt es die Raumwerte an und kann sie auf ausdrücklichen Wunsch als Fernthermostat an die Heizung geben, siehe [CORE_LOGIC.md](CORE_LOGIC.md).

An echter Hardware liefen bisher DHT11 und DHT22 am 2,8"-Board. Alle anderen Sensoren sind nur am PC mit simulierten Antworten getestet.

## Unterstützte Sensoren

| Sensor | Anschluss | Feuchte |
| --- | --- | --- |
| DHT11, DHT22, AM2302 | Datenleitung | ja |
| DS18B20 | Datenleitung | nein |
| SHT30, SHT31, SHT35 | I²C, Adresse 0x44 oder 0x45 | ja |
| BME280 | I²C, Adresse 0x76 oder 0x77 | ja |
| BMP280 | I²C, Adresse 0x76 oder 0x77 | nein |

Anschluss: [HARDWARE_AND_PINS.md](HARDWARE_AND_PINS.md)

## Erkennung

Vorgabe ist die automatische Suche. Sie probiert alle Bauarten an beiden Sensorpins, auch vertauscht. Andere Pins werden nie angesteuert. Bauart und Datenpin lassen sich festlegen, und "kein Sensor" lässt die Pins unberührt. Ein Sensor kann im Betrieb angesteckt oder getauscht werden, nach etwa einer Minute ohne Antwort wird neu gesucht.

Ob der Sensor Feuchte misst, entscheidet mit, welche Raumgeräte als Fernthermostat zur Auswahl stehen.

## Nur Anzeige oder für die Heizung

Ab Werk zeigt das Display die Werte nur an. Umgestellt wird unter Mehr > Raumsensor > "Für die Heizung nutzen". Beides ist jederzeit änderbar. Was gerade gilt, steht hier:

| Ort | Nur Anzeige | Meldet an die Heizung |
| --- | --- | --- |
| Seite "Raumsensor" und die Zeile dorthin unter Mehr | "Nur Anzeige" (auf 5"-Displays unter Mehr ohne Zusatz) | "als RC100H" (oder das gewählte Raumgerät) |
| Startseite, über der Raumtemperatur | "Im Raum": Wert der Heizung. "Nur Anzeige": Wert des eigenen Sensors, weil die Heizung keinen meldet | "als RC100H" in Grün, dazu der Wert direkt vom eigenen Sensor. Über die Heizung käme er bis zu anderthalb Minuten später zurück |
| Weboberfläche | Übersicht und Seite "Sensor" | Übersicht und Seite "Sensor" |

Nach dem Start steht dort zuerst "Wird geprüft ...". Ob der Hauptregler das gewählte Raumgerät behält, zeigt sich erst nach bis zu zwei Minuten. Lehnt er es ab, stellt jemand den Regler um oder fällt der Sensor aus, steht überall "Nicht genutzt", und die Startseite, das Ruhebild und die Weboberfläche warnen. Die Warnung bleibt auch nach einem Neustart, bis sie auf der Startseite bestätigt oder ein Raumgerät neu gestartet wird. Der Grund erscheint beim Antippen.

Auf 5"-Displays mit mehr als drei Heizkreisen fehlt die Zeile auf der Startseite aus Platzgründen. Nach einem Neustart zeigt das Display sofort den gespeicherten Stand, auch wenn das Gateway noch nicht erreichbar ist.

## Messung

- Gemessen wird alle 10 Sekunden in einem eigenen Task (`src/hal/room_sensor.cpp`). Das Display stockt dabei nicht.
- Die Pulse des DHT misst die RMT-Einheit des ESP32 in Hardware. WLAN und Anzeige verfälschen die Zeiten so nicht.
- Nach einem Fehlversuch folgt die nächste Messung schon nach rund 3 Sekunden.
- Antworten mit falscher Prüfsumme zählen nicht.
- Temperaturen außerhalb von 0 bis 50 °C zählen nicht. Damit fallen auch die Fehlerwerte des DS18B20 (85 und -127 °C) weg.
- Ein Sprung um mehr als 3 K gilt erst, wenn die nächste Messung ihn bestätigt.
- Abgleich: höchstens ±5 K und ±20 Prozentpunkte.

## Ausfall

| Zustand | Bedeutung |
| --- | --- |
| `Off` | in den Einstellungen abgeschaltet |
| `NotFound` | kein Sensor hat sich gemeldet |
| `Ok` | gültige Messung in den letzten 30 Sekunden, einzelne Fehlversuche zählen nicht als Ausfall |
| `Failed` | war da, antwortet aber seit 30 Sekunden nicht mehr oder nur fehlerhaft |
| `Implausible` | antwortet, die Werte sind aber unglaubwürdig |

Der letzte gültige Wert bleibt höchstens 4 Minuten stehen, danach gibt es keinen mehr. An das Gateway gehen nur neue Messungen.

Auf der seriellen Schnittstelle steht jede Minute, wie viele Messungen gelungen und gescheitert sind. Scheitern viele, helfen beim DHT meist ein Pull-up von 4,7 bis 10 kΩ zwischen Datenleitung und 3,3 V und ein kurzes Kabel.
