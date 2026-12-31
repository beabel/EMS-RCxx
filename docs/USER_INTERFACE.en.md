[Deutsch](USER_INTERFACE.md) | English

# User interface

The user interface is in `src/ui/` and is based on LVGL 9. Both sizes share the same code: the 2.8" display (320×240) shows one heating circuit, the 5" displays (800×480) manage the whole heating system. The dimensions are in `metrics()` in `src/ui/widgets.cpp`, `kLarge` in `src/ui/ui.h` tells the two roles apart. The texts are available in 14 languages, see [Languages](#languages). On-screen texts are quoted in German here, with a translation.

[MENU_LEVELS.en.md](MENU_LEVELS.en.md) compares what each menu level shows. In "Minimal" there is only the home page, `ui::minimal()` tells whether it applies.

## Pages on 320×240

| Page | Contents |
| --- | --- |
| Main page | room temperature and selected room temperature, state, fault, access to the other pages |
| Heizung, Wasser (heating, hot water) | everything the gateway reports for the heating circuit and domestic hot water (DHW), except vacations |
| Mehr (more) | heating curve, readings, menu depth, language, brightness, standby, rotate screen, room sensor, phone, WiFi and gateway, time server, system, installer PIN, reset |
| System | versions, connection and values of the display, see [Connection, system and update](#connection-system-and-update) |
| Einrichtung (setup) | appears on first start after the choice of language: on the phone or directly on the display |

## Pages on 800×480

The bar on the left always shows the sections Start (home), Wasser (hot water), Anlage (system) and Mehr (more). A section only appears if the heating system has it and it has not been deselected.

| Page | Contents |
| --- | --- |
| Start (home) | all heating circuits with room temperature, selected room temperature, operating mode and program of the day: up to four per page. Below them hot water, heat generator and solar |
| Heizkreis, Wasser (heating circuit, hot water) | topics on the left, entries on the right |
| Zeitprogramm (time program) | the whole week as bars, next to it the heating periods of the selected days |
| Anlage (system) | readings of the boiler or heat pump, solar and controls. Tapping opens all values |
| Verlauf (history) | curves over 24 hours or 7 days: the system (outside, flow, hot water, collector) or one heating circuit (room, selected temperature) |
| Mehr (more) | as on 320×240, plus „Anzeige“ (view) and „Namen der Heizkreise“ (names of the heating circuits) |

- What the display shows is chosen during setup and under „Mehr“ > „Anzeige“. The deselected items are stored, so a newly installed device appears by itself. If a PIN has been set, it protects the selection.
- Selection and names can also be changed in the [web interface](WEB_INTERFACE.en.md).
- Deselecting only hides something. Nothing changes on the heating system.
- Names of heating circuits have at most 16 characters and apply to this display only.
- The heating circuit chosen during setup is the room in which the display is mounted. It is used by the room sensor and the learning heating curve.
- Which values appear in the overview depends on the names reported by EMS-ESP. They have been compared with the source code of EMS-ESP 3.9.1, but not checked on a system with solar. Everything else is in the complete list.

## Connection, system and update

On 320×240 the state of WiFi and gateway is shown at the top right of the main page, on 800×480 at the bottom of the bar on every page. Tapping it opens the page „System“.

| Colour | WiFi symbol | „EMS“ (gateway) |
| --- | --- | --- |
| Green | connected | answers |
| Yellow | with a triangle: weak signal (-78 dBm or less), with dots: connecting | connecting |
| Red with a cross | cannot be reached | cannot be reached, wrong key or EMS-ESP too old |
| Grey | not set up, not needed in the simulation | not set up, or unknown without WiFi |

- „System“ shows the firmware and EMS-ESP versions, WiFi, signal, addresses, uptime, reason of the last restart, free memory (next to it the lowest value since the start), space for the firmware, processor, board and display chip. The values are refreshed every two seconds.
- „System“ > „Firmware-Update“ searches GitHub when it is opened and installs after a confirmation. A new version is then also shown under „Mehr“ (more) and „System“. If a PIN has been set, it protects the installation. The same rules apply as in the [web interface](WEB_INTERFACE.en.md#firmware-update).
- If there is not enough memory for the search, the page says so. Only a tap on „Neu suchen“ (search again) restarts the display for it. The page then opens by itself with the result.
- `hal::deviceValues()` provides the values, `src/ui/logic/connection.cpp` determines the state.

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
- On the display and in the browser, time programs consist of heating periods “from until” and one level for the remaining time. Identical days share one row (Mon–Fri). The days at the top can be selected and deselected, a change applies to all selected days. Only `src/app/heat_plan.cpp` converts this into switching points. A heating period may last into the next morning.
- If circulation is set to "off" (`dhw/circmode`, on the controller or on the heat generator), its time program is not shown, neither on the display nor in the browser. The mode itself stays visible from the "Advanced" level.
- Loading and saving run in the background (`src/app/program_job.cpp`), you may leave the page meanwhile. Only changed switching points are sent, each as a separate request, so several days take a while. If the gateway rejects further requests (write limit), the display waits and then continues.
- If the gateway does not provide the week in one piece, the display reads every switching point individually, 42 requests for the RC35. If a program changes too often to be shown as heating periods, it stays unchanged and can only be changed on the controller.
- EMS-ESP reports faults only as a code, for example `A01(816)`. Tapping it explains common codes and what to do. The explanations are based on the service manuals for Logamatic EMS and EMS plus. The assignment is in `src/ui/logic/fault.cpp`. For unknown codes the display refers to the manual of the appliance.
- The display records the history curves itself, one mean value every 10 minutes. They are kept in RAM (40 KB) and start again after a restart.
- After the waiting time ("Standby", 5 minutes by default) the screen turns off or shows a dimmed clock ("In standby", 5 to 40 % brightness, off by default). The clock also shows room and outdoor temperature and, if there is one, the fault or the missing connection. Without a connection only the temperature of the display's own room sensor remains. Everything moves to another place every minute, otherwise it would stay faintly visible on the display afterwards. The standby screen is never brighter than normal operation. The first touch only wakes the display. On the 5" displays the room the display hangs in counts.
- Vacation and absence are set on the controller, the display does not offer them. While a vacation is running, the home page shows „Urlaub, Programm ruht“ (vacation, program paused) if the controller reports it.
- After the PIN has been entered, the installer level stays open for five minutes without operation. After five wrong entries it is locked for one minute.
- If a changed target temperature only applies until the next switching point, a ✕ stands in front of it. Tapping it cancels the change and the schedule applies again. This is available for RC300, RC310 and related controllers. For the RC35 it is not established how to cancel the temperature.
- "Heating now" applies to the circuit shown: it requests heat (`targetflowtemp`) and the heat source is running. If it requests none, it says "Circuit is idle". If the controller does not report this, and on the overview of the 5" displays, it says "Heat source is on".
- "Off" as target temperature means: the controller reports 0 and is not heating the circuit right now.

## For developers

- Call `ui::begin()` once from `setup()`, and `ui::update()` in every pass of `loop()` before `lv_timer_handler()`. Nothing in `src/ui/` waits for the network.
- Only the topmost page consists of widgets. Lists are paged, which keeps memory use low.
- Fixed texts are never in the code but in `locales/`. `tr(Text::Save)` returns the text for the key `save`.
- `HeatingService::circuit()`, `plant()` and `circuitProgram()` provide the values of the whole heating system. The 2.8" board still reads only its own heating circuit.
- `src/ui/logic/` does not need LVGL and is checked in `test/test_ui/`.

The simulator comes with nine invented heating systems (`--plant 0` to `--plant 8`, `--plant -1` is the simulation from the firmware), sets the clock to Tuesday, 29 December 2026, 17:10 for scripts, and plays scripts:

```sh
.pio/build/simulator_320x240/program --plant 1
.pio/build/simulator_320x240/program --plant 1 --script lib_standalone/simulator/scripts/rc35.txt --out bilder
```

`--new` starts without a completed setup, `--lang fr` uses another language. The scripts are written in German and run in every language. For each picture the simulator reports cut-off or overlapping texts and characters missing from the fonts. The scripts in `lib_standalone/simulator/scripts/` are written for 320×240, those starting with `gross_` for 800×480. The system they need is given at the top or in the name.

## Languages

German, English, Dutch, Swedish, Polish, Norwegian, French, Turkish, Italian, Slovak, Czech, Hungarian, Bulgarian and Chinese, the same as in EMS-ESP. `custom_locales` in `platformio.ini` determines which of them are included in the firmware. The first one is the default.

| Board | Languages by default | Reason |
| --- | --- | --- |
| 5" displays | all | enough flash |
| 2.8" display | German and English | flash almost full. A different selection is for example `custom_locales = pl,en` |

- The display asks for the language on first start, later it is under „Mehr“ (more) > „Sprache“ (language). Date, decimal separator and keyboard follow it.
- Names and option texts of the heating values come from the gateway in its own language. Set the same language there so that everything matches. The display always shows on and off in its own language. Four hot water values have names of their own, because EMS-ESP gives the state `boiler/dhw/charging` and the switch `thermostat/dhw/charge` the same name in several languages (German: "Laden"): "Heating up now", "Heat up once" (`onetime`), "Extra hot water" (`charge`) and "Extra water time" (`chargeduration`).
- If the heat generator and the control system report the same hot water setting, the device is named first, for example "Control: Disinfecting".
- `locales/<code>.json` contains the texts of the display (`display`) and of the web interface (`web`). `de.json` is the reference: whatever it contains must exist in every language, with the same placeholders. `python scripts/generate_locales.py` checks this, and so does the build.
- A new language only needs another file in `locales/` and its code in `custom_locales`. Scripts other than Latin, Cyrillic and Chinese need an additional font.
- The translations are our own texts. Corrections are welcome.

## Fonts

`scripts/build_fonts.sh` generates the files in `src/ui/fonts/` from Montserrat, Font Awesome Free Solid and Noto Sans SC. `ui_font_20_ext` adds letters of other European languages, `ui_font_28` is only used by the 5" displays. `ui_font_88` and `ui_font_160` only contain digits and the colon for the standby clock. Cyrillic and Chinese are only included in the firmware if the language is (`fallback.h`). Chinese covers the characters of our own texts and those in `locales/gateway_letters_zh.txt` for texts from the gateway. Generate the fonts again after adding Chinese texts. All three fonts are licensed under the SIL Open Font License 1.1.
