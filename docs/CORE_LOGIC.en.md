[Deutsch](CORE_LOGIC.md) | English

# Core logic and write protection

`src/core/` contains the logic without Arduino, display or network code. It therefore runs unchanged on the ESP32 and in the tests on the PC.

| File | Purpose |
| --- | --- |
| `HttpTransport.h` | interface to the HTTP client |
| `SafetyGuard` | decides which requests may leave the device |
| `EmsEspRestClient` | reads and writes through the REST API, always through the write protection |
| `SystemDiscovery` | detects devices, master thermostat and heating circuits |
| `EntityCatalog` | reads all settings with type, limits, options and write permission |
| `HeatCurveReader`, `HeatCurveLearner` | learning heating curve, see [HEAT_CURVE.en.md](HEAT_CURVE.en.md) |
| `RoomSensorDriver` | finds the room sensor and reads it |
| `SensorManager` | checks and corrects the values of the room sensor |
| `RemoteThermostatController` | starts, runs and ends the remote thermostat simulation |

## Write protection

`TEST_SAFE_MODE` is on unless the build explicitly sets `-DTEST_SAFE_MODE=0`. The following then applies:

1. Writing is only done with POST to `/api/custom/test_*`.
2. Before every write the client queries the storage of the entity. Only `ram` and `nvs` are allowed. A custom entity with storage `ems` writes to the heating bus even if it is called `test_*`, and is blocked.
3. GET is limited to a fixed list as well, because EMS-ESP executes commands through GET, for example `/api/system/restart` or `/api?device=...&data=...`. The only commands allowed are `switchprogram` and `circswitchprogram`, which merely return the weekly program.
4. Blocked requests return `ApiStatus::BlockedBySafetyGuard`. Nothing goes out to the network.

For a first write test on a real system there is `-DTEST_SAFE_MODE=2`: only the set temperature of a heating circuit (`seltemp`, and `tempautotemp` to cancel it) is sent, on the 2.8" display only that of its own circuit. `-DTEST_SAFE_MODE=3` also allows the simulated room unit (`control`, `remotetemp`, `remotehum`). Everything else stays blocked. Published versions are not built this way.

The protection cannot be switched off at runtime. The policy can only be chosen freely with a `SimulatedTransport`, that is, without a real gateway. The remote thermostat test and the [simulation on the display](SETUP_AND_USAGE.en.md#trying-it-without-a-gateway) (`src/app/demo_gateway.*`) need this. A transport that sends to the network must never inherit from `SimulatedTransport` and must not follow redirects.

System commands stay blocked in the production firmware too.

Create the test entities in the gateway with storage **RAM**.

## What the display can manage

Everything the gateway reports as an entity and marks as writeable can be shown and changed, on every heating circuit and for domestic hot water (DHW). This includes vacations, holidays and time programs. `EntityCatalog` reads this at runtime, there is no fixed list per controller. If the gateway reports no writeable vacation entity for a controller, the display cannot offer one either.

If there are several devices of one type, such as a controller and room units or three mixer modules, the gateway names only the first matching device in its lists. `readEntities()` therefore reads every circuit separately, compares the result with the existing values and fetches what is missing one by one. For a single circuit there is `readCircuitEntities()`.

Some settings are writeable but have no value yet, for example `absent` on the RC300. They are reported with an empty `value`. The user interface then shows "unknown" and not "off". Option texts come in the language of the gateway, so never compare them with fixed texts in the code.

The small 2.8" display is an exception. With `-DDEVICE_ROLE_SINGLE_ZONE_RC2XX=1` it only changes the one heating circuit assigned to it with `assignCircuit()`, plus DHW (`dhw`) and vacations. The client rejects other heating circuits and boiler settings with `OutsideCircuit`. It may read everything.

`thermostat/absent` and `thermostat/vacations` do not belong to any heating circuit and may affect the whole system. `isSystemWideHoliday()` recognises them, and the user interface must point this out. Their effect has not been checked on a real system yet.

The remote thermostat does not restrict any of this. It is only the way in which the sensor reading reaches the controller.

## Remote thermostat

- Which room units are offered follows from the list of options the gateway reports for `control`, and from the sensor. Units with humidity only appear if the sensor provides humidity. The first entry is the suggestion.

  | Master thermostat | with humidity | temperature only |
  | --- | --- | --- |
  | RC100, RC200, RC300, RC310 with cooling | RC100H, RC200, RC100 | RC200, RC100 |
  | RC100, RC200, RC300, RC310 without cooling | RC200, RC100 | RC200, RC100 |
  | BC400 | RC100H, RC120RF, RC220, RC100 | RC100 |
  | UI800 | CR10H, CR20RF, RT800, CR10 | CR10 |
  | RC30, RC35 | RC20 | RC20 |
  | FW120 and similar | FB10 | FB10 |

- RC100H is meant for systems that cool. On a gas boiler an RC300 set it back to RC310 after a few seconds. It is therefore only offered if `hpmode` of the heating circuit is not set to heating. If the value is missing, RC100H is missing too. The display still shows the humidity, it just does not send it to the heating system.
- A simulated RC100 was accepted by an RC300, but after four minutes fault A11(3113) appeared. It did not with RC200, so RC200 is the suggestion.
- For RC200, `restrictsMaster` is set: the RC300/RC310 then restricts its own settings for the heating circuit. The user interface must point this out.
- `readAssignment()` uses the EMS values to detect who measures in the room of a heating circuit. A room unit on the bus or in `control` yields `RoomDevice`. If there is none and a measured room temperature (`currtemp`) exists anyway, the master controller is located there: `Master`. If it reports none, it is mounted on the boiler or in another circuit: `Free`.

  | Master controller | Basis |
  | --- | --- |
  | RC300, RC310 | answers of a real gateway read; the case without room temperature only from sample telegrams in the EMS-ESP source code |
  | RC35 | described in the EMS-ESP source code ("0x7D00 if thermostat is mounted on boiler") |
  | BC400, UI800, Junkers/Bosch FW, RC30 | same rule, derived from the source code, not checked on any system |

- For `Master`, for `RoomDevice` without a reachable device and for `Unknown`, `options()` returns `ConfirmationRequired`, and `start()` needs `confirmed = true`. `Unknown` occurs when the gateway has not received any values yet or reports an unknown setting. Showing and operating the circuit does not depend on this.
- Starting is refused in read-only mode, without a master thermostat, with a real room unit in the same heating circuit, or if another source already provides `remotetemp`.
- A room unit that EMS-ESP simulated itself may stay in the gateway's device list until the gateway restarts. Such entries can be recognised by address, product number and version. Starting is then possible after confirmation, provided `remotetemp` is readable and nobody is sending any more. A real unit may happen to have the same version, hence the confirmation.
- The original value of `control` is stored permanently before the first write.
- Humidity is only sent 90 seconds after the start, once the thermostat has kept the room unit, and it is withdrawn before the temperature when stopping. If the thermostat falls back to a room unit without humidity, EMS-ESP would otherwise keep it: according to the source code the simulated unit then no longer acknowledges polls on the bus.
- After the start it takes a few minutes until the boiler finds the simulated room unit on the bus. Until then the thermostat may report that the remote control is missing (seen on an RC300: A11 with 3073 for heating circuit 3). There the message disappeared by itself after about four minutes.
- During the first 90 seconds after the start `control` is checked every 10 seconds. If the thermostat did not keep the room unit, the simulation ends with `NotAccepted` and the original value is restored. On one RC300 only RC200 was kept, RC100 and RC100H fell back to RC310. A refused room unit is then no longer offered until the display restarts, unless nothing else would be left.
- `control` is read back before each value is sent. If it names a different room unit twice in a row, the thermostat is not using the temperature. The display then sets `control` once more, for example after the thermostat restarted. If it is changed again within 10 minutes, the simulation ends with `Replaced` and the other setting is left as it is.
- A value is sent every 60 seconds. EMS-ESP discards identical values that arrive within 55 seconds.
- Without a new measurement nothing is sent. If the sensor provides nothing for 4 minutes, the simulation ends cleanly and does not restart by itself.
- Ending means: `remotetemp = -1`, then `control` back to its original value. This is repeated until both have succeeded.

The timeout for remote thermostats in the gateway (`remote_timeout_en`) is off by default. If the display fails completely, the heating system would otherwise keep controlling with the last value. Switch it on before real use.

## Tests

`pio test -e native` runs all tests on the PC. `test/test_core/` checks this logic against `lib_standalone/mocks/`. The simulated gateway also executes dangerous requests and logs them, so that a hole in the write protection is noticed.

## Assumptions and limitations

- Controllers, heating circuits, room units and the options for `control` are always queried from the gateway. No particular heating system is assumed.
- Paths and behaviour were checked against the source code of EMS-ESP32 3.10.0-dev.41, the response fields used also against 3.7.0, 3.7.2, 3.8.0 and 3.9.1. With an RC300 only the answers were read, the code itself has not run there yet.
- If the gateway detected a room unit before the controller, settings without a value for this heating circuit (and those without a circuit) are missing from its lists. They then appear only once they have a value.
- Up to 3.6 the response has a different structure. This is reported as `UnsupportedFirmware`.
- Before 3.10 `remotetemp` cannot be read. It is then impossible to tell whether a home automation system already provides values (`otherSourceUnknown`). The user interface must ask about this.
- The remote thermostat is only possible for heating circuits 1 to 4, which is the limit of EMS-ESP. Up to 8 heating circuits are detected.
- For Junkers/Bosch EMS-ESP always simulates an FB10. FB100 is therefore not offered.
- The Rego 2000/3000 is not part of the specification, but gets the same options as the RC310 because the gateway reports the same list.
