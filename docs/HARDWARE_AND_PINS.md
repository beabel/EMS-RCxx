# Hardware und Pins

Nichts davon ist bisher an echter Hardware geprüft. Miss den Stecker nach, bevor du einen Sensor anschließt, und versorge den Sensor mit 3,3 V.

## Raumsensor

| Board | DHT oder DS18B20 | I²C (SDA / SCL) | Stecker |
| --- | --- | --- | --- |
| ESP32-2432S028 | GPIO 27 | 27 / 22 | CN1 |
| ESP32-8048S050C | GPIO 17 | 17 / 18 | P4 |
| ES3R50T | GPIO 17 | 17 / 18 | Extended Pins |

- GPIO 35 am ESP32-2432S028 ist nur ein Eingang und taugt nicht für diese Sensoren.
- An den 5"-Boards liegen dieselben Pins am Audioverstärker. Sensor und Ton schließen sich aus.

## Display und Touch

| | ESP32-2432S028 | ESP32-8048S050C | ES3R50T |
| --- | --- | --- | --- |
| Controller | ESP32 | ESP32-S3 | ESP32-S3 |
| Flash / PSRAM | 4 MB / keiner | 16 MB / 8 MB | 16 MB / 8 MB |
| Display | SPI, ILI9341 oder ST7789 | RGB, 16 Bit | RGB, 16 Bit |
| Touch | XPT2046, Pins 25/32/39, CS 33 | GT911, SDA 19, SCL 20, Reset 38 | XPT2046, CLK 12, MISO 13, MOSI 11, CS 38 |
| Beleuchtung | GPIO 21 | GPIO 2 | GPIO 2 (Annahme) |

Beide 5"-Boards nutzen dieselben 20 Leitungen für das RGB-Display, siehe `src/hal/panel.h`.

**Annahmen beim ES3R50T:** Die Herstellerangaben nennen weder den Pin der Beleuchtung noch das Bildtiming. Beides ist vom ESP32-8048S050C übernommen. Der Touch muss am Gerät kalibriert werden.

## Quellen

- ESP32-2432S028: [Pinliste](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md) und Board-Erkennung in LovyanGFX
- ESP32-8048S050C: [Board-Profil](https://github.com/rzeldent/platformio-espressif32-sunton/blob/main/esp32-8048S050C.json) und LovyanGFX
- ES3R50T: [Hersteller-Spezifikation](https://www.lcdwiki.com/res/ES3R50T/5inch_TFT_ESP32-S3_Specification_V1.0.pdf)
