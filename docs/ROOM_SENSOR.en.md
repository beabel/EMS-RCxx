[Deutsch](ROOM_SENSOR.md) | English

# Room sensor

The sensor is optional. Without it the display is purely a control unit. With it the display shows the room values and, only if explicitly requested, can pass them to the heating system as a remote thermostat, see [CORE_LOGIC.en.md](CORE_LOGIC.en.md).

On real hardware, DHT11 and DHT22 have run on the 2.8" board so far. All other sensors have only been tested on the PC with simulated answers.

## Supported sensors

| Sensor | Connection | Humidity |
| --- | --- | --- |
| DHT11, DHT22, AM2302 | data line | yes |
| DS18B20 | data line | no |
| SHT30, SHT31, SHT35 | I²C, address 0x44 or 0x45 | yes |
| BME280 | I²C, address 0x76 or 0x77 | yes |
| BMP280 | I²C, address 0x76 or 0x77 | no |

Wiring: [HARDWARE_AND_PINS.en.md](HARDWARE_AND_PINS.en.md)

## Detection

The default is the automatic search. It tries all types on both sensor pins, also swapped. Other pins are never driven. Type and data pin can be set by hand, and "no sensor" leaves the pins untouched. A sensor can be plugged in or replaced during operation. After about one minute without an answer the search starts again.

Whether the sensor measures humidity helps decide which room units are offered for the remote thermostat.

## Display only or for the heating system

By default the display only shows the readings. Change this under More > Room sensor > "Use for the heating", at any time and in both directions. The current state is shown here:

| Place | Display only | Reports to the heating system |
| --- | --- | --- |
| "Room sensor" page and its line under More | "Display only" (on 5" displays without a note under More) | "as RC100H" (or the selected room unit) |
| Start page, above the room temperature | "In the room": reading of the heating system. "Display only": reading of the sensor of the display, because the heating system reports none | "as RC100H" in green, plus the value directly from its own sensor. Through the heating system it would come back up to a minute and a half later |
| Web interface | overview and "Sensor" page | overview and "Sensor" page |

After the start it first says "Checking ...". Whether the master thermostat keeps the selected room unit only shows after up to two minutes. If it refuses, if someone changes the thermostat or if the sensor fails, "Not used" is shown everywhere, and the start page, the standby screen and the web interface show a warning. The warning survives a restart until it is confirmed on the start page or a room unit is started again. Tapping it shows the reason.

On 5" displays with more than three heating circuits the line is missing on the start page for lack of space. After a restart the display immediately shows the stored state, even if the gateway cannot be reached yet.

## Measurement

- A measurement is taken every 10 seconds in a task of its own (`src/hal/room_sensor.cpp`). The display does not stutter while this happens.
- The RMT unit of the ESP32 measures the pulses of the DHT in hardware, so Wi-Fi and display do not distort the timing.
- After a failed attempt the next measurement follows after about 3 seconds.
- Answers with a wrong checksum do not count.
- Temperatures outside 0 to 50 °C do not count. This also drops the error values of the DS18B20 (85 and -127 °C).
- A jump of more than 3 K only counts once the next measurement confirms it.
- Correction: at most ±5 K and ±20 percentage points.

## Failure

| State | Meaning |
| --- | --- |
| `Off` | switched off in the settings |
| `NotFound` | no sensor has answered |
| `Ok` | valid measurement within the last 30 seconds, single failed attempts do not count as a failure |
| `Failed` | was there, but has not answered for 30 seconds or only with errors |
| `Implausible` | answers, but the values are not credible |

The last valid value is kept for 4 minutes at most, after that there is none. Only new measurements go to the gateway.

Every minute the serial port shows how many measurements succeeded and failed. If many fail, a pull-up of 4.7 to 10 kΩ between data line and 3.3 V and a short cable usually help with a DHT.
