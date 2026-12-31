[Deutsch](CONNECTION.md) | English

# WiFi and gateway connection

All network access runs in a task of its own (`src/hal/network_task`). The user interface never waits for it.

| File | Purpose |
| --- | --- |
| `src/hal/settings_store` | settings in NVS, namespace `settings` |
| `src/app/wifi_flow` | sequence: connect, reconnect, open and close the access point |
| `src/hal/wifi` | radio, network scan, time of day |
| `src/app/time_server` | choice of the time server |
| `src/hal/http_transport` | HTTP requests to the gateway |
| `src/app/heating_service_impl` | detect the system, poll values, load lists, carry out write orders, call jobs |
| `src/app/item_list` | compact storage for an open list |

The files in `src/app/` do not need Arduino and run in the tests on the PC.

## WiFi

- Without credentials the display opens the access point `EMS-RCxx-XXXX`. It is always protected with WPA2, and only the display shows its password (`setupCode`).
- After new credentials are entered it stays open until 2 minutes after the first connection.
- If WiFi is missing for 3 minutes, it opens again. Meanwhile the display keeps trying to connect, with pauses of 5 to 60 seconds.
- If the WiFi network has several transmitters with the same name (mesh, repeaters), the display connects to the strongest one. It searches all channels for this, which takes a few seconds.
- If reception stays weak for 3 minutes (-75 dBm or less), it looks for a transmitter that is at least 10 dB stronger and switches to it. After that it searches again after 15 minutes at the earliest. It does not switch during a write request, an update or setup. The connection is gone for a few seconds while switching, and new requests wait that long. There is no switching in networks with a hidden name.
- The time of day comes from a time server. Unless you enter your own, the display uses the one that is entered and enabled in the gateway (`ntp` in `/api/system/info`) and asks `pool.ntp.org` if it does not answer. Your own time server is used alone. Set it under „Mehr“ > „Zeitserver“ (more > time server) and in the web interface under „Gerät“ > „Anzeige“ (device > display).
- The time zone is set in the display. In this answer the gateway gives only its name, not the rule for summer time.
- If no time server answers, the display takes the time from the gateway if its clock is synchronized. Otherwise `localTime()` stays 0.

## Gateway

| State (`Link`) | Meaning | Next attempt |
| --- | --- | --- |
| `NotConfigured` | WiFi or gateway address is missing, or the address is invalid | after input |
| `WifiConnecting` | WiFi is connecting, or the result of the first gateway request is still pending | |
| `WifiFailed` | WiFi not found or wrong password | 5 to 60 s |
| `GatewayUnreachable` | no answer or an unreadable one, twice in a row | 5 to 30 s |
| `Unauthorized` | API key is missing or wrong | 5 to 30 s |
| `UnsupportedFirmware` | EMS-ESP older than 3.7 | 5 to 30 s |
| `Online` | values are up to date | |

- Main values are read every 10 s, an open list every 30 s, time programs every 2 minutes, the system every 5 minutes. 2 s after a write order the values are read again.
- Refreshing a list only reads the values again. Names, limits and options stay until the list is reopened. With several thermostats this saves hundreds of requests per minute.
- An answer may be at most 256 KB in size and take 20 s, otherwise it counts as unreadable.
- Without a connection the main values are empty. An old value must not look like a current one.
- Without a connection a write order is rejected immediately and never made up for later.
- If an order reports `TransportError`, it may still have arrived.
- Only a name or an IP address is accepted as gateway address, optionally with a port. Paths are rejected because they would bypass the check in `SafetyGuard`. Redirects are not followed.
- When the heating circuit or the gateway changes, the service first calls `GatewayJob::release()`. A change of circuit waits until all jobs are done, a change of gateway waits 60 s at most.

## Memory

| | |
| --- | --- |
| Stack of the network task | 8 KB |
| Stack of the display (`loop()`) | 10 KB |
| Open list on the 2.8" display | 24 KB at most, briefly twice that while refreshing |
| LVGL on the 2.8" display | fixed block of 32 KB, measured peak 16 KB |
| HTTP buffers | 1 KB receive, 640 bytes send, 512 bytes read buffer |

On every change of state, free heap and stack reserve are printed to the serial port, but no addresses or credentials.

## Continuous operation

`src/hal/diagnostics` prints the reason of the last restart at boot and one line every minute with uptime, free heap, its minimum, the largest free block, the stack reserves and the memory used by the user interface.

The display restarts if

- the user interface does not proceed for 20 s,
- the network task does not release core 0 for that long,
- the network task gives no sign of life for 3 minutes.

## Limitations

- The WiFi password and the API key are stored unencrypted in NVS. Anyone holding the device can read them out.
- The gateway only speaks HTTP. The API key travels unencrypted through the home network.
- Radio, NVS and HTTP client have only been built so far, they have not run on a display.
