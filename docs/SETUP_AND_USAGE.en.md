[Deutsch](SETUP_AND_USAGE.md) | English

# Setup and usage

## What you need

- an EMS-ESP32 gateway with EMS-ESP version 3.7 or later that already works with the heating system
- its address and API key (in the gateway under "Security", at the user with the key)
- one of the displays listed in the [README](../README.en.md#boards) and a USB cable
- a 2.4 GHz WiFi network

## Flashing the firmware

Without building it yourself: download the `-full.bin` file for your board from the [latest release](https://github.com/beabel/EMS-RCxx/releases/latest) and write it over USB at address `0x0`, for example with [esptool-js](https://espressif.github.io/esptool-js/) in the browser. This resets the settings. From the source code:

```sh
pio run -e esp32-2432S028 -t upload
```

This also transfers the flash layout. Settings are kept. Later versions arrive without a cable: on the display under „Mehr“ > „System“ > „Firmware-Update“ (more, system, firmware update) or through the [web interface](WEB_INTERFACE.en.md#firmware-update).

## First start

1. Choose the language.
2. On a phone: connect to the WiFi network `EMS-RCxx-XXXX`. The display shows the password and the setup code. The page opens by itself, otherwise go to http://192.168.4.1. Everything can also be done directly on the display.
3. Choose your own WiFi network, then enter the address and API key of the gateway.
4. 2.8" display: choose the heating circuit it controls. 5" displays: choose what should be visible.

The main page then shows the room temperature and the selected temperature. All pages are described in [USER_INTERFACE.en.md](USER_INTERFACE.en.md).

## The picture is upside down

Some displays are installed the other way round. The "↺ 180°" button at the top right of the language selection and the setup page rotates picture and touch by 180°. Later it is under "More" > "Rotate screen" or in the web interface under "Device". If the picture is mirrored or has wrong colours instead, the BOOT button of the 2.8" display helps, see [display model](HARDWARE_AND_PINS.en.md).

## Trying it without a gateway

In the setup choose "2. Gateway" > "Try without gateway", or "Try without a gateway" in the web interface. The display restarts and shows an invented heating system: an RC310 with three heating circuits and hot water, on the 5" displays also mixers and solar. WiFi is not needed for this.

- The start page shows "Simulation". Everything can be operated, including changes the write protection normally blocks. Rooms and hot water slowly warm up.
- The display never talks to the real gateway meanwhile. Its address and key stay stored, and so does the selected heating circuit.
- Changes to the invented system last until the next restart. The learning heat curve is off in the simulation.
- With a room sensor connected you can also try "Use for the heating". Heating circuit 3 is free for this, the other two already have a room unit.
- "End simulation" in the same place leads back.

## Room sensor

A connected sensor is detected automatically. Pins and types are listed in [ROOM_SENSOR.en.md](ROOM_SENSOR.en.md). By default the display only shows its readings. If it is to pass them to the heating system as a remote thermostat, choose More > Room sensor > "Use for the heating" and enable the remote thermostat timeout in the gateway. It is off by default. Without it, the heating system keeps using the last temperature forever if the display fails.

## If something does not work

| Message or behaviour | Cause and remedy |
| --- | --- |
| "Test mode" on every change | The write protection is on, see [CORE_LOGIC.en.md](CORE_LOGIC.en.md#write-protection). |
| Gateway not reachable | Check the address. The display tries again every 5 to 30 seconds. |
| Wrong API key | Enter it again. After a new address the display always asks for it. |
| WiFi is missing | After 3 minutes the display opens its own WiFi network again. |
| New firmware is gone after a restart | It had not proved itself yet, see [firmware update](WEB_INTERFACE.en.md#firmware-update). |
| Display restarts by itself | Look at the serial output at 115200 baud. The line "letzter Neustart" (last restart) names the reason, see [continuous operation](CONNECTION.en.md#continuous-operation). |
