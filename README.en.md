[Deutsch](README.md) | English

# EMS-RCxx

Touch display for operating a heating system through the REST API of an existing [EMS-ESP32](https://github.com/emsesp/EMS-ESP32) gateway.

With a temperature sensor the display becomes an inexpensive room unit in place of an RC200, with no bus cable to the heating system. It reports the room temperature to the thermostat over WiFi and the gateway and does more than the original: colour touch operation, a web interface in the browser, updates over WiFi, plus schedules and hot water on the same device. The display still needs power, for example from a USB power supply. So far this has been tested on a real system as an RC200 with an RC300. Depending on the thermostat, other room units are offered as well.

**Status:** The firmware runs on the 2.8" display, the 5" boards have not been tried on real hardware yet. Changes on the display take effect on the heating system immediately. Tested on a real system so far: one RC300 with operating mode, time program, hot water and the room sensor as RC200. Other controllers have only been tested in the simulation.

Ready-made firmware is available under [Releases](https://github.com/beabel/EMS-RCxx/releases), the illustrated guide and the live demo are at [beabel.github.io/EMS-RCxx](https://beabel.github.io/EMS-RCxx/en/).

## Boards

| Environment | Device | Role |
| --- | --- | --- |
| `esp32-2432S028` | 2.8", 320×240, no PSRAM | room control unit for one heating circuit |
| `esp32-8048S050C` | 5", 800×480, capacitive touch | system control unit |
| `es3r50t` | 5", 800×480, resistive touch | system control unit |

Pins and connectors are listed in [docs/HARDWARE_AND_PINS.en.md](docs/HARDWARE_AND_PINS.en.md), the room sensor is described in [docs/ROOM_SENSOR.en.md](docs/ROOM_SENSOR.en.md).

## Building

You need [PlatformIO](https://platformio.org/install) and Node.js 22 or newer.

```sh
pio run -e esp32-2432S028             # build the firmware
pio run -e esp32-2432S028 -t upload   # flash it to the board
pio test -e native                    # unit tests on the PC
pio run -e simulator_800x480          # 5" interface for the PC, needs SDL2
pio run -e simulator_320x240          # the same for the 2.8" display

cd interface
npm ci
npm run dev                           # web interface in the browser, see docs/WEB_INTERFACE.en.md
```

`python scripts/build_demo.py` builds the live demo for the browser. It also needs [Emscripten](https://emscripten.org/docs/getting_started/downloads.html). Afterwards `website/demo/index.html` runs with a double-click or on any web space. Display and web interface are the real ones, only the heating system is simulated. GitHub Pages publishes `website/` on every change to `dev` (`.github/workflows/website.yml`), so guide and demo always show the development state. Whatever the stable version does not have yet is marked “Dev” in the guide (`class="dev"`). The mark is removed with the next stable release. This requires “GitHub Actions” to be selected as the source under “Settings” > “Pages”.

The simulator is located at `.pio/build/<environment>/program`.

Setup, trying it without a gateway and troubleshooting are described in [docs/SETUP_AND_USAGE.en.md](docs/SETUP_AND_USAGE.en.md).

WiFi and the connection to the gateway are described in [docs/CONNECTION.en.md](docs/CONNECTION.en.md), the web interface in [docs/WEB_INTERFACE.en.md](docs/WEB_INTERFACE.en.md), operation on the display in [docs/USER_INTERFACE.en.md](docs/USER_INTERFACE.en.md), the differences between the menu levels in [docs/MENU_LEVELS.en.md](docs/MENU_LEVELS.en.md) and the learning heating curve in [docs/HEAT_CURVE.en.md](docs/HEAT_CURVE.en.md).

## Credentials

The address and API key of the gateway are kept only in the local file `test/live_gateway_safe_test/.env`. Use the `.env.example` in the same folder as a template. Git ignores the `.env`, your own PlatformIO settings in `pio_local.ini` and backups of the display.

The script `gateway_auslesen.py` in the same folder uses them to read the real gateway without changing anything. It needs Python 3.9 or newer. Its report `letzter_lauf.log` contains data about your own system and is ignored as well.

## Directories

| Folder | Contents |
| --- | --- |
| `boards/` | board definitions for PlatformIO |
| `include/` | LVGL configuration |
| `src/app/` | settings and the link between user interface and gateway |
| `src/core/` | core logic without hardware, see [docs/CORE_LOGIC.en.md](docs/CORE_LOGIC.en.md) |
| `src/hal/` | everything that needs the hardware: display, touch, WiFi, sensor, storage, board properties |
| `src/ui/` | user interface with LVGL |
| `src/web/` | web server, setup and firmware update |
| `interface/` | web interface with React and TypeScript |
| `locales/` | texts of all languages for display and web interface, see [docs/USER_INTERFACE.en.md](docs/USER_INTERFACE.en.md#languages) |
| `scripts/` | builds the web interface and the texts of all languages before the firmware, generates the fonts, collects the files for a release |
| `lib_standalone/` | simulator and mocks for the PC |
| `website/` | website: illustrated guide in German and English, live demo. Runs on any web space. `scripts/build_guide_images.py` creates the pictures from the simulator |
| `test/` | unit tests and live test |

## Documentation in two languages

Every document exists in German (`NAME.md`) and in English (`NAME.en.md`). Changes always go into both versions, in the same commit. Links point to the version in the same language.

## Support the project

If you like EMS-RCxx, I appreciate a donation:

[![Buy Me a Coffee](.github/images/buy-me-a-coffee.svg)](https://buymeacoffee.com/kunigunde) [![PayPal](.github/images/paypal.svg)](https://paypal.me/pleissa) [![thanks.dev](.github/images/thanks-dev.svg)](https://thanks.dev/u/gh/beabel)

## Licenses

Like EMS-ESP32, EMS-RCxx is licensed under the [GNU General Public License, version 3](LICENSE) (GPL-3.0). Anyone who passes on the firmware, modified or not, must provide or offer the source code under the same license.

Licenses of the libraries and fonts used: [THIRD_PARTY_LICENSES.en.md](THIRD_PARTY_LICENSES.en.md)
