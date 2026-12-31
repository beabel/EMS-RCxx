[Deutsch](MENU_LEVELS.md) | English

# Menu levels compared

The menu level decides what the display shows and what can be changed on it. The factory setting is "Standard". Set it on the display under "More" > "Menu level" or in the [web interface](WEB_INTERFACE.en.md) under "Device".

| What | Minimal | Standard | Advanced | Expert |
| --- | --- | --- | --- | --- |
| Meant for | rented rooms, guests | everyday use | fine-tuning the heating | setup and service |
| Room temperature, time, program of the day, fault with explanation | yes | yes | yes | yes |
| Selected room temperature | only until the next switching point | yes | yes | yes |
| Hot water | temperature and "Heat up once" | also set temperature and operating mode | also circulation, disinfection, eco levels | everything |
| Operating mode, party, pause | – | yes | yes | yes |
| Time programs | only today as a bar | yes | yes | yes |
| Temperatures per level (comfort, eco, manual) | – | – | yes | yes |
| Heating curve, summer mode, cooling temperature | – | – | yes | yes |
| Control mode, frost protection, flow limits, room influence, unknown settings | – | – | – | yes |
| Readings | room, outside, hot water | the most important ones | more | all |
| 5" display: heat generator, solar, "System", "History" | – | yes | yes | yes |
| Page "More" with WiFi, language, room sensor, system, update | – | yes | yes | yes |
| Expert PIN, if one has been set | needed to switch it on at the display | – | – | needed, valid for 5 minutes |
| Changing to another menu level | only in the browser | on the display and in the browser | on the display and in the browser | on the display and in the browser |

What actually appears depends on the thermostat: the display only shows what the gateway reports. The web interface stays the same at every menu level.

## Minimal

- There is only the home page. On the 2.8" display it shows its own heating circuit, on the 5" displays all heating circuits that have not been deselected under "View". For a rented room, deselect the others there.
- The selected temperature can only be changed if it returns to the time program by itself: in automatic mode, with thermostats that know `tempautotemp`. Otherwise − and + are locked, because the change would be permanent. Where the thermostat can cancel a temporary temperature, the ✕ still does that.
- "Heat up once" appears if the heat generator reports `boiler/dhw/onetime`.
- Before switching on, the display shows the address of the web interface and the password. Write down both. Without WiFi, Minimal cannot be switched on at the display.
- The only way back is the browser: "Device" > "Menu depth on the display". The display then changes immediately.

### Before letting a room

1. Set an expert PIN. If the display loses its WiFi, for example after a new router, the status line only leads to the setup with this PIN.
2. Set your own password in the web interface and keep it safe. In Minimal it cannot be reset on the display. If it is lost, only the file `-full.bin` via USB helps, which deletes all settings.
3. Give the display a fixed address in the router so that the web interface stays reachable.
4. Set the language, brightness and standby. The language can only be changed on the display, so no longer in Minimal.

Without a PIN, the display's own access point helps if WiFi is missing. The display opens it after 3 minutes. Its password is the setup code, which the display no longer shows in Minimal.

The assignment of the individual values is in `src/ui/logic/entity_rules.cpp`.
