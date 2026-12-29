[Deutsch](USER_INTERFACE.md) | English

# User interface

The user interface is in `src/ui/` and is based on LVGL 9. Both sizes share the same code: the 2.8" display (320×240) shows one heating circuit, the 5" displays (800×480) manage the whole heating system. The dimensions are in `metrics()` in `src/ui/widgets.cpp`, `kLarge` in `src/ui/ui.h` tells the two roles apart. The display's own texts exist only in German so far, names from the gateway appear in the gateway's language. On-screen texts are therefore quoted in German here, with a translation.

## Pages on 320×240

| Page | Contents |
| --- | --- |
| Main page | room temperature and selected room temperature, state, fault, access to the other pages |
| Heizung, Wasser, Urlaub (heating, hot water, vacation) | everything the gateway reports for the heating circuit, domestic hot water (DHW) and vacations |
| Mehr (more) | heating curve, readings, menu depth, brightness, room sensor, phone, WiFi and gateway, installer PIN, reset |
| Einrichtung (setup) | appears on first start: on the phone or directly on the display |

## Pages on 800×480

The bar on the left always shows the sections Start (home), Wasser (hot water), Urlaub (vacation), Anlage (system) and Mehr (more). A section only appears if the heating system has it and it has not been deselected.

| Page | Contents |
| --- | --- |
| Start (home) | all heating circuits with room temperature, selected room temperature, operating mode and program of the day: up to four per page. Below them hot water, heat generator and solar |
| Heizkreis, Wasser, Urlaub (heating circuit, hot water, vacation) | topics on the left, entries on the right |
| Zeitprogramm (time program) | the whole week next to the selected day, if the gateway provides it |
| Anlage (system) | readings of the boiler or heat pump, solar and controls. Tapping opens all values |
| Mehr (more) | as on 320×240, plus „Anzeige“ (view) and „Namen der Heizkreise“ (names of the heating circuits) |

- What the display shows is chosen during setup and under „Mehr“ > „Anzeige“. The deselected items are stored, so a newly installed device appears by itself. If a PIN has been set, it protects the selection.
- Selection and names can also be changed in the [web interface](WEB_INTERFACE.en.md).
- Deselecting only hides something. Nothing changes on the heating system.
- Names of heating circuits have at most 16 characters and apply to this display only.
- The heating circuit chosen during setup is the room in which the display is mounted. It is used by the room sensor and the learning heating curve.
- Which values appear in the overview depends on the names reported by EMS-ESP. They have been compared with the source code of EMS-ESP 3.9.1, but not checked on a system with solar. Everything else is in the complete list.

## Rules

- The gateway alone decides what can be operated. `src/ui/logic/entity_rules.cpp` sorts known names into topics and menu depths. Unknown settings appear at the „Fachmann“ (installer) level under „Weitere“ (others).
- Room temperatures can be set from 5 to 30 °C, hot water from 20 to 80 °C. Above 60 °C a warning appears.
- Time programs, limits according to `thermostat.cpp` of EMS-ESP:

  | Controller | Slots | Step | Special feature |
  | --- | --- | --- | --- |
  | RC300, RC310, BC400, UI800 (heating circuit, DHW, circulation) | 6 per day | 15 min | any order, the display sorts them |
  | RC200, CW100, CR120, CR50 (heating circuit) | 6 per day | 15 min | fixed levels, times must ascend |
  | RC35, RC30, RC20 (heating circuit, DHW and circulation depending on the controller) | 42 per week | 10 min | no limit per day |

- The main page shows the current day as a bar with the current time. For this the display reads `thermostat/hc<x>/switchprogram` (EMS-ESP 3.10 or newer, controllers of the RC300 and RC100/CW100 series). If it is missing, only the operating mode is shown.
- In automatic mode, a changed selected room temperature applies until the next switching point if the controller knows `tempautotemp`. In the other operating modes it applies permanently.
- A vacation period cannot be deleted through the gateway. „Beenden“ (end) therefore moves it into the past.
- After the PIN has been entered, the installer level stays open for five minutes without operation. After five wrong entries it is locked for one minute.
- With `TEST_SAFE_MODE` the display reports „Testbetrieb“ (test mode) on changes and sends nothing to the heating system.

## For developers

- Call `ui::begin()` once from `setup()`, and `ui::update()` in every pass of `loop()` before `lv_timer_handler()`. Nothing in `src/ui/` waits for the network.
- Only the topmost page consists of widgets. Lists are paged, which keeps memory use low.
- New texts are in `src/ui/texts.h` so that further languages can be added.
- `HeatingService::circuit()`, `plant()` and `circuitProgram()` provide the values of the whole heating system. The 2.8" board still reads only its own heating circuit.
- `src/ui/logic/` does not need LVGL and is checked in `test/test_ui/`.

The simulator comes with nine invented heating systems (`--plant 0` to `--plant 8`), sets the clock to Tuesday, 29 December 2026, 17:10 for scripts, and plays scripts:

```sh
.pio/build/simulator_320x240/program --plant 1
.pio/build/simulator_320x240/program --plant 1 --script lib_standalone/simulator/scripts/rc35.txt --out bilder
```

`--new` starts without a completed setup, `--locked` starts with write protection. The scripts in `lib_standalone/simulator/scripts/` are written for 320×240, those starting with `gross_` for 800×480. The system they need is given at the top or in the name.

## Fonts

`scripts/build_fonts.sh` generates the files in `src/ui/fonts/` from Montserrat and Font Awesome Free Solid. `ui_font_20_ext` adds letters of other European languages, `ui_font_28` is only used by the 5" displays. Both fonts are licensed under the SIL Open Font License 1.1.
