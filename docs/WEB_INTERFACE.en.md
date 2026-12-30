[Deutsch](WEB_INTERFACE.md) | English

# Web interface

The page served by the display is for setup, status and maintenance. On the heating system it changes only the time programs, everything else is done on the display.

| Part | Purpose |
| --- | --- |
| `interface/` | page in React and TypeScript, language according to the browser, otherwise English. Texts in `locales/`, see [Languages](USER_INTERFACE.en.md#languages) |
| `scripts/build_web.py` | builds the page before the firmware and stores it compressed in `.pio/web/<languages>/web_page.h`, needs npm |
| `src/web/web_api.*` | endpoints and sign-in, without Arduino code |
| `src/web/web_server.*` | HTTP server on the ESP32, redirect in setup mode, firmware update |
| `src/app/firmware_check.*`, `firmware_receiver.*` | check whether a firmware is complete and fits the board |
| `src/app/updater.*` | finds and downloads versions from GitHub, without Arduino code |
| `src/hal/firmware_update.*` | HTTPS and writing to flash |
| `src/app/heat_curve_job.*` | supplies the learning heating curve with values, only reads |
| `lib_standalone/web/` | server for the PC with the real endpoints and an invented heating system |

After setup, every page ends with donation links. They are plain links, the page loads nothing from other servers. The same targets are listed in `.github/FUNDING.yml` and in the README.

In wide windows the cards are placed side by side, on a phone below each other.

The bundle contains Preact instead of React, the source code remains React.

## Trying it on the PC

```sh
pio run -e simulator_web
.pio/build/simulator_web/program 8080 --neu
```

Then open http://localhost:8080, the setup code is `TESTCODE`. The WiFi network `Falsch` and the gateway `falsch` fail on purpose. Without `--neu` (new) everything is already set up. To work on the page, also start `npm run dev` in `interface/`.

`simulator_web_800x480` shows the same page for the 5" displays.

After saving the gateway, the form shows whether it answers and accepts the API key. In the simulation the whole page is available without any setup. The display restarts when the simulation starts or ends, the page announces this and asks you to sign in again afterwards. A firmware file can also be uploaded during setup.

The web server has an 8 KB stack. Copies of `Settings` in the endpoints therefore belong on the heap (`loadSettings()`), otherwise the display restarts while saving. The serial output reports every new low as “Webserver: Stapelreserve”.

## Displays for the whole heating system

On the 5" displays the "Connection" tab has a "View" card instead of the choice of a heating circuit: what the display shows, your own names for the heating circuits and the room in which the display is mounted. During setup it is the last step. The rules are described in [USER_INTERFACE.en.md](USER_INTERFACE.en.md).

The overview there shows all heating circuits, hot water, heat generator and solar, without anything deselected in the view settings. The values are in `/api/status` under `overview`. The 2.8" display only shows its own heating circuit.

- `hiddenCircuits` and `hiddenParts` are bit masks of what has been deselected, `circuitNames` always contains all eight names with at most 16 bytes each.
- The 2.8" display does not have these fields and refuses to write them.
- The PIN only protects operation on the display. Here the password of the web interface applies.

## Time programs

- You can choose the time programs of all heating circuits, of hot water and of circulation, except those deselected under "Display". The 2.8" display shows only its own heating circuit.
- The handles on the day bars and the selection fields next to them change the same thing. Conversion, checks and writing happen in the display, with the same write protection as there.
- Only one program is kept in memory at a time. If another one has been opened on the display meanwhile, the page reloads its own before saving. If it was changed in between, the page refuses to save.
- The password of the web interface is enough, the PIN only applies on the display.

## Access

- The first password is the setup code shown on the display. You can set your own under "Device".
- After 5 wrong attempts sign-in is locked for one minute. A session ends after one hour without a request, and immediately on a restart.
- "Stay signed in" lasts up to one year and survives restarts. The display remembers the three most recent ones. They end when you sign out, when the password is changed (except in your own browser) and when web access is reset on the display.
- No endpoint returns the WiFi password, API key, PIN, setup code or web password. An empty field leaves the value unchanged, `null` deletes it.
- If the gateway address is changed, the API key must be entered again. Otherwise it could be sent to a foreign address.
- Requests that change something need an `Origin` header that matches the address of the display. This keeps foreign websites out.
- The connection is unencrypted (HTTP). Anyone listening on the same network can see the password.

## Firmware update

There are two ways under "Device". The first one is also available on the display under „Mehr“ > „System“ > „Firmware-Update“ (more, system, firmware update):

- **From GitHub:** The display reads `firmware.json` from the releases of this repository and offers only the file for its own board. It searches only when someone opens the page and installs only on a click. The repository must be public, there is no access token.
- **Your own file:** Upload a `.bin`, optionally together with its `.md5`. Your own builds are at `.pio/build/<environment>/firmware.bin`.

The display switches over only if size, board identifier, firmware checksum and MD5 checksum are correct. Otherwise the old version stays active. The new one has to prove itself first: 1 minute of connection to the gateway, 5 minutes of uptime or a restart through the web interface. Before that, every restart brings back the old one, including a crash or a pulled plug. If the screen does not work, the new version does not confirm itself. The settings are kept.

Searching and downloading take up about 70 KB for HTTPS on the 2.8" display. In normal operation they therefore only start with at least 100 KB of free memory. If that is missing, as on the 2.8" display, it restarts into an update mode in which only WiFi, a notice on the screen and the job are running. It then restarts once more and shows the result on the display and in the web interface. This happens only after a click, opening the page alone never causes a restart. If something fails, the display starts normally after 15 minutes at the latest.

The MD5 checksum detects damaged files, but not forged ones. When updating from GitHub the display therefore checks the HTTPS certificate and downloads only from `github.com` and `*.githubusercontent.com`. The firmware is not signed: whoever may create releases in the repository decides what is offered.

### Creating a release

1. Set the version in `src/version.h` and build all three boards.
2. `python scripts/build_release.py` places the files in `.pio/release/`. The `-full.bin` is for the first installation over USB at address `0x0`, the display does not offer it as an update.
3. Create a release on GitHub with all files from this folder:

| Channel | Version | Tag | Type |
| --- | --- | --- | --- |
| Stable | `0.2.0` | `v0.2.0` | regular release, marked as latest |
| Development | `0.2.0-dev.2` | always `dev`, replace the files | pre-release |

A development version carries the number of the stable version it builds on: `0.2.0-dev.2` is newer than `0.2.0` and older than `0.3.0`. Up to 0.1.0 it was the other way round, `0.2.0-dev.1` was released before 0.2.0.

## Endpoints

| Path | Method | Contents |
| --- | --- | --- |
| `/api/session` | GET | signed in or not, available without signing in |
| `/api/login`, `/api/logout` | POST | `password` |
| `/api/password` | POST | `current`, `password` |
| `/api/status` | GET | connection, system, readings, heating curve |
| `/api/settings` | GET, POST | settings, when writing the changed fields are enough |
| `/api/networks` | GET, POST | result of the WiFi scan, start a scan |
| `/api/programs` | GET | list of the time programs, the last opened one with its heating periods, progress of loading and saving |
| `/api/programs/open` | POST | `id` |
| `/api/programs/save` | POST | `id`, `revision`, `days` (bit 0 = Monday), `day` with `rest` and `periods` |
| `/api/update` | GET | installed version, versions found, progress |
| `/api/update/check` | POST | look for versions on GitHub, `automatic: true` prevents a restart for it |
| `/api/update/install` | POST | `channel`: `stable` or `dev` |
| `/api/firmware` | POST | firmware file as raw content, MD5 checksum optionally in the `X-MD5` header |
| `/api/restart` | POST | restart |

Errors are returned as `{"error":"identifier"}`.
