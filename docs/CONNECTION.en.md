[Deutsch](CONNECTION.md) | English

# WiFi and gateway connection

All network access runs in a task of its own (`src/hal/network_task`). The user interface never waits for it.

| File | Purpose |
| --- | --- |
| `src/hal/settings_store` | settings in NVS, namespace `settings` |
| `src/app/wifi_flow` | sequence: connect, reconnect, open and close the access point |
| `src/hal/wifi` | radio, network scan, time of day |
| `src/hal/http_transport` | HTTP requests to the gateway |
| `src/app/heating_service_impl` | detect the system, poll values, load lists, carry out write orders, call jobs |
| `src/app/item_list` | compact storage for an open list |

The files in `src/app/` do not need Arduino and run in the tests on the PC.

## WiFi

- Without credentials the display opens the access point `EMS-RCxx-XXXX`. It is always protected with WPA2, and only the display shows its password (`setupCode`).
- After new credentials are entered it stays open until 2 minutes after the first connection.
- If WiFi is missing for 3 minutes, it opens again. Meanwhile the display keeps trying to connect, with pauses of 5 to 60 seconds.
- The time of day comes from `pool.ntp.org`. Without internet access `localTime()` stays 0.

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
- Without a connection the main values are empty. An old value must not look like a current one.
- Without a connection a write order is rejected immediately and never made up for later.
- If an order reports `TransportError`, it may still have arrived.
- Only a name or an IP address is accepted as gateway address, optionally with a port. Paths are rejected because they would bypass the write protection. Redirects are not followed.
- When the heating circuit or the gateway changes, the service first calls `GatewayJob::release()`. A change of circuit waits until all jobs are done, a change of gateway waits 60 s at most.

## Memory

| | |
| --- | --- |
| Stack of the network task | 8 KB |
| Open list on the 2.8" display | 24 KB at most, briefly twice that while refreshing |
| HTTP buffers | 1 KB receive, 640 bytes send, 512 bytes read buffer |

On every change of state, free heap and stack reserve are printed to the serial port, but no addresses or credentials.

## Limitations

- The WiFi password and the API key are stored unencrypted in NVS. Anyone holding the device can read them out.
- The gateway only speaks HTTP. The API key travels unencrypted through the home network.
- Radio, NVS and HTTP client have only been built so far, they have not run on a display.
