Deutsch | [English](HARDWARE_AND_PINS.en.md)

# Hardware und Pins

Nichts davon ist bisher an echter Hardware geprüft. Miss den Stecker nach, bevor du einen Sensor anschließt, und versorge den Sensor mit 3,3 V.

## Raumsensor

| Board | DHT oder DS18B20 | I²C (SDA / SCL) | Stecker |
| --- | --- | --- | --- |
| ESP32-2432S028 | GPIO 27 | 27 / 22 | CN1 |
| ESP32-8048S050C | GPIO 17 | 17 / 18 | P4 |
| ES3R50T | GPIO 17 | 17 / 18 | Extended Pins |

- Die Tabelle ist die übliche Belegung. Das Display sucht an beiden Pins und auch mit vertauschten Leitungen, ein Pinfehler schadet also nicht. **Plus und Masse musst du nachmessen**, vertauscht können sie Sensor und Board zerstören.
- DHT und DS18B20 brauchen einen Widerstand von 4,7 kΩ bis 10 kΩ zwischen Datenleitung und 3,3 V. Auf fertigen Modulen mit drei Anschlüssen ist er meist schon drauf. Den DS18B20 mit allen drei Leitungen anschließen und nur einen verwenden.
- Den Sensor nicht im Gehäuse hinter dem Display montieren, dessen Abwärme verfälscht die Messung.
- GPIO 35 am ESP32-2432S028 ist nur ein Eingang und taugt nicht für diese Sensoren.
- An den 5"-Boards liegen dieselben Pins am Audioverstärker. Sensor und Ton schließen sich aus.

## Display und Touch

| | ESP32-2432S028 | ESP32-8048S050C | ES3R50T |
| --- | --- | --- | --- |
| Controller | ESP32 | ESP32-S3 | ESP32-S3 |
| Flash / PSRAM | 4 MB / keiner | 16 MB / 8 MB | 16 MB / 8 MB |
| Platz je Firmware | 1984 KB (`boards/partitions_4MB.csv`) | 6400 KB | 6400 KB |
| Display | SPI, ILI9341 oder ST7789 | RGB, 16 Bit | RGB, 16 Bit |
| Touch | XPT2046, Pins 25/32/39, CS 33 | GT911, SDA 19, SCL 20, Reset 38 | XPT2046, CLK 12, MISO 13, MOSI 11, CS 38 |
| Beleuchtung | GPIO 21 | GPIO 2 | GPIO 2 (Annahme) |

Beide 5"-Boards nutzen dieselben 20 Leitungen für das RGB-Display, siehe `src/hal/panel.h`.

**Displaymodell beim ESP32-2432S028:** Das Board gibt es mit verschiedenen Displays. Die Firmware liest beim Start die Kennung und wählt ST7789 oder ILI9341. Bleibt das Bild leer oder sind Ausrichtung oder Farben falsch, die BOOT-Taste im Betrieb 3 Sekunden halten. Das Display startet dann mit dem nächsten Modell neu: ST7789, ILI9341, beide noch einmal mit umgekehrten Farben. Die Wahl bleibt gespeichert.

**Annahmen beim ES3R50T:** Die Herstellerangaben nennen weder den Pin der Beleuchtung noch das Bildtiming. Beides ist vom ESP32-8048S050C übernommen. Der Touch muss am Gerät kalibriert werden.

## Quellen

- ESP32-2432S028: [Pinliste](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md) und Board-Erkennung in LovyanGFX
- ESP32-8048S050C: [Board-Profil](https://github.com/rzeldent/platformio-espressif32-sunton/blob/main/esp32-8048S050C.json) und LovyanGFX
- ES3R50T: [Hersteller-Spezifikation](https://www.lcdwiki.com/res/ES3R50T/5inch_TFT_ESP32-S3_Specification_V1.0.pdf)
