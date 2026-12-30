[Deutsch](HEAT_CURVE.md) | English

# Learning heating curve (stage 1)

The module only reads and makes suggestions. It does not send any write command.

- `HeatCurveReader`: reads the curve values of a heating circuit through `readCircuitEntities()`. The controller is recognised by the entities it reports, not by its name.
- `HeatCurveLearner`: collects values at night and returns a suggestion with its reason through `advice()`. One object per heating circuit.

## Sequence

`src/app/heat_curve_job` runs in the network task and connects the module to the device:

1. On the first run and after a change of heating circuit it loads the stored `State` with `restore()` (128 bytes at most per heating circuit, in NVS).
2. Every 5 minutes it calls `readHeatCurve()` and then `update(local time, room temperature, values)`. The display's own room sensor takes precedence over the controller's reading. As long as the clock is not set (local time 0), nothing is learned.
3. If `takeChanged()` returns true, it stores `state()`. This happens about once a day at most.

The display and the web interface show the suggestion.

## When a night counts

- Between 21:00 and 06:00, for at least one hour.
- Room temperature within 0.3 K for 3 hours (underfloor heating 6 hours), selected room temperature unchanged.
- The room is no longer cooling down from a setback: after every lower selected room temperature and after a restart it only counts once it has reached that temperature, after 36 hours at the latest.
- The circuit is heating, the flow temperature is not at its limit, no boost, below 14 °C outside.

## Suggestion

From 5 nights on, none older than 28 days. Steps of 1 K. At most ±3 K offset temperature and ±5 K design temperature relative to the setting chosen by hand. After a change on the controller, collecting starts again.

## Room-controlled operation

The heating curve has no effect there. The module then uses the outdoor temperature and the target flow temperature to work out which design temperature would fit after a switch to weather-compensated control (status `SwitchCurve`, offset 0). `reason` is always `RoomControlled`. The user interface must show clearly that the system is room-controlled and that the curve only applies to a switch.

- The circuit must heat continuously at night (radiators 3 hours, underfloor heating 6 hours). If the controller often switches the circuit off, collecting takes long or never completes.
- At least one night must be cold enough, otherwise the status is `NeedsCold`. With a minimum outdoor temperature of -14 °C this means 3.5 °C or colder.
- The calculation uses the estimated curve shape from EMS-ESP. After a switch, normal learning verifies the value.

## Limitations

- Thermostatic valves in the room with the sensor have to be fully open. If they throttle, the temperature is right even with a curve that is far too high, and the module reports that it fits.
- The module learns best without a night setback. With a setback usually only the hour before it counts. If the house cools down at night, the suggestion turns out slightly higher, until the room reaches its selected temperature in the evening.
- A stove, many guests or a window opened often distort single nights. Medians help against that, but not against a permanent load.

## Assumptions, not yet checked on the device

- 1 K in the room corresponds roughly to 2 K in the flow temperature.
- `curroominfl` is a correction of the flow temperature in K.
