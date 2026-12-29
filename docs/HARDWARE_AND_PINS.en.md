[Deutsch](HARDWARE_AND_PINS.md) | English

# Hardware and pins

None of this has been checked on real hardware yet. Measure the connector before you attach a sensor, and power the sensor with 3.3 V.

## Room sensor

| Board | DHT or DS18B20 | I²C (SDA / SCL) | Connector |
| --- | --- | --- | --- |
| ESP32-2432S028 | GPIO 27 | 27 / 22 | CN1 |
| ESP32-8048S050C | GPIO 17 | 17 / 18 | P4 |
| ES3R50T | GPIO 17 | 17 / 18 | Extended Pins |

- The table shows the usual pinout. The display searches on both pins and also with swapped lines, so a mixed-up pin does no harm. **You must measure supply and ground yourself**, swapping them can destroy the sensor and the board.
- DHT and DS18B20 need a resistor of 4.7 kΩ to 10 kΩ between the data line and 3.3 V. Ready-made modules with three pins usually have it on board. Connect the DS18B20 with all three wires and use only one sensor.
- Do not mount the sensor inside the enclosure behind the display, whose waste heat distorts the measurement.
- GPIO 35 on the ESP32-2432S028 is input only and not suitable for these sensors.
- On the 5" boards the same pins are connected to the audio amplifier. Sensor and sound are mutually exclusive.

## Display and touch

| | ESP32-2432S028 | ESP32-8048S050C | ES3R50T |
| --- | --- | --- | --- |
| Controller | ESP32 | ESP32-S3 | ESP32-S3 |
| Flash / PSRAM | 4 MB / none | 16 MB / 8 MB | 16 MB / 8 MB |
| Space per firmware | 1984 KB (`boards/partitions_4MB.csv`) | 6400 KB | 6400 KB |
| Display | SPI, ILI9341 or ST7789 | RGB, 16 bit | RGB, 16 bit |
| Touch | XPT2046, pins 25/32/39, CS 33 | GT911, SDA 19, SCL 20, reset 38 | XPT2046, CLK 12, MISO 13, MOSI 11, CS 38 |
| Backlight | GPIO 21 | GPIO 2 | GPIO 2 (assumption) |

Both 5" boards use the same 20 lines for the RGB display, see `src/hal/panel.h`.

**Display model of the ESP32-2432S028:** This board is sold with different displays. At startup the firmware reads the ID and selects ST7789 or ILI9341. If the picture stays empty, or its orientation or colours are wrong, hold the BOOT button for 3 seconds while the device is running. The display then restarts with the next model: ST7789, ILI9341, then both again with inverted colours. The choice is stored.

**Assumptions for the ES3R50T:** The manufacturer's documents state neither the backlight pin nor the display timing. Both are taken from the ESP32-8048S050C. The touch must be calibrated on the device.

## Sources

- ESP32-2432S028: [pin list](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md) and board detection in LovyanGFX
- ESP32-8048S050C: [board profile](https://github.com/rzeldent/platformio-espressif32-sunton/blob/main/esp32-8048S050C.json) and LovyanGFX
- ES3R50T: [manufacturer's specification](https://www.lcdwiki.com/res/ES3R50T/5inch_TFT_ESP32-S3_Specification_V1.0.pdf)
