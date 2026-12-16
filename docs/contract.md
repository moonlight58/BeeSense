# BeeSense interface contract

Version 0.6. This file is the single source of truth for what flows over MQTT. Hardware and simulator telemetry use the same per-sensor topics and payload shape.

Legend: ✅ implemented and tested on the real board, 🟡 proposed, to be agreed by the whole group.

## 1. Conventions

| Item | Rule |
|---|---|
| Topic root | `hive/<hive_id>/...` |
| `hive_id` | lowercase unique identifier. `hive01` is reserved for real bench hardware; simulated hives use `hive-<suffix>-sim` (for example `hive-a1b2c3d4-sim`). Never run hardware and a simulator with the same ID. |
| Sensor names | lowercase `snake_case` |
| Time | UTC, ISO 8601 with `Z`, e.g. `2026-12-06T13:23:24Z`, synchronized from NTP on the device or its BLE gateway |
| Numbers | JSON numbers, dot as decimal separator, 1 decimal for most values |
| Units | fixed per sensor (section 2). A unit never changes without a version bump of this file |
| Encoding | UTF-8 JSON for telemetry and commands, plain text (`online`/`offline`) for `status` |
| Broker | Mosquitto, port 1883, no TLS and anonymous access during development |

## 2. Telemetry

Topic: `hive/<hive_id>/<sensor>/state`
QoS 1, not retained. One measurement per topic, one message per reading.

| Sensor topic | Unit | Source device | Rate | State |
|---|---|---|---|---|
| `brood_temp` | `C` | DHT11 for now (±2 °C, stand-in), DS18B20 later | 30 s | ✅ |
| `humidity` | `%` | DHT11 for now, SHT31 later | 30 s | ✅ |
| `weight` | `kg` | HX711 + load cells | 60 s | 🟡 |
| `sound_level` | `dBFS` | KY-037 analog microphone on the ESP32 ADC (stand-in for the INMP441), computed on the board | 30 s | 🟡 |
| `dominant_hz` | `Hz` | same microphone, FFT on the board | 30 s | 🟡 |
| `band_400_500` | `au` | same microphone, spectral power in the 400-500 Hz band | 30 s | 🟡 |
| `tilt` | `deg` | Nano 33 IoT IMU | 10 s | ✅ |
| `vibration` | `g` | Nano 33 IoT IMU | 30 s | ✅ |

Payload:

```json
{"ts":"2026-12-06T13:23:24Z","value":21.4,"unit":"C","source":"real_bench"}
```

| Field | Type | Meaning |
|---|---|---|
| `ts` | string | UTC time of the reading |
| `value` | number | the measurement |
| `unit` | string | one of the units in the table above |
| `source` | string | `real_bench` for measurements from the bench hardware; `sim` for generated measurements |

Both sources publish the same topic shape, `hive/<hive_id>/<sensor>/state`. The source is not encoded as a `/sim` topic level: source labels and reserved ID ranges keep data distinct while Node-RED can subscribe to one wildcard. Simulator-only variables use the same shape with named sensor topics (`nectar_gain`, `population`, `foraging_activity`, `swarm`) and document their units in the simulator.

Simulator model outputs also use this payload shape: `nectar_gain` (`kg/s`), `population` (`bees`), `foraging_activity` (`ratio`, 0–1), and `swarm` (`bool`, encoded as numeric 1 or 0).

### Definitions

| Sensor | Definition |
|---|---|
| `tilt` | Angle in degrees between the mean gravity vector over the last 10 s and the board's z axis. 0° means the board lies flat, face up. Averaging first removes most of the vibration from the angle. Range 0 to 180. Needs the board mounted flat on the hive when the hive is upright |
| `vibration` | Standard deviation of the acceleration magnitude (accelerometer, about 104 Hz) over the last 30 s, in g. Near 0.001 to 0.003 g at rest, above 0.1 g while the board is handled |
| `sound_level` | Loudness of the microphone signal in dB relative to the ADC full scale (dBFS, values at or below 0): `20·log10(rms_ac / 2048)`, where `rms_ac` is the AC RMS of the raw 12-bit readings over the window. **Uncalibrated**: it is not sound pressure level, and it only makes sense as a relative value for one microphone. Exact formula to be confirmed when the audio task is written |
| `dominant_hz` | Frequency of the strongest FFT bin between 100 Hz and 3000 Hz (below 100 Hz is ignored because of DC leakage and 50/100 Hz mains hum). Resolution is about 5-8 Hz |
| `band_400_500` | Spectral power in the 400-500 Hz bins of the same window, with the DC offset removed and a Hann window applied. Arbitrary units: only comparable with the same microphone, the same window length and the same normalization. Rule 1 compares it with the hive's own 7-day baseline, never with an absolute value |

**Microphone note.** The proposal planned an INMP441 (digital I2S MEMS microphone). The device actually used is a KY-037 analog module read by the ESP32's ADC, because that is what was available. It is noisier and uncalibrated, so the audio sensors are only used through relative comparisons. See [hardware-notes.md](hardware-notes.md).

Why tilt is published every 10 s: rule 5 (knocked over) needs tilt above 20° for 30 s. At 10 s that is three consecutive messages, so Node-RED can check a real duration. At 30 s it would fire on a single message and take up to 30 s to notice. Simulators must use the same rate and the same definitions.

Why one measurement per topic: it maps directly to one InfluxDB field per message, and a missing sensor shows up as a missing topic, which Node-RED rule 6 can detect.

## 3. Presence

Topic: `hive/<hive_id>/<device>/status`
Payload: the plain text `online` or `offline`. QoS 1, **retained**.

Each device that holds its own MQTT session publishes its own presence, so devices on the same hive never overwrite each other:

| Device | Meaning | MQTT client id | State |
|---|---|---|---|
| `node` | the ESP32 hive node | `<hive_id>-node` | ✅ |
| `body` | the Nano 33 IoT body sensor | `<hive_id>-body` | 🟡 |
| `sim` | simulator process for one simulated hive | `<hive_id>` | ✅ |

Client ids must be unique on the broker. Two clients with the same id kick each other off.

- The device publishes `online` on every (re)connect.
- The device registers a Last Will of `offline` (QoS 1, retained) at connect time, so the broker publishes it when the device disappears without saying goodbye.
- MQTT keepalive is 30 s, so a pulled-cable `offline` arrives after roughly 1.5 × keepalive.

✅ Tested on `node`: `online` after boot, `offline` after unplugging, `online` again after replugging.

If the Nano reaches the broker over BLE through the ESP32 gateway, it has no MQTT session and therefore no Last Will of its own. In that mode the ESP32 publishes `body/status` from the BLE connection state (`online` on connect, `offline` on disconnect). In the Wi-Fi fallback mode the Nano uses its own Last Will.

In BLE gateway mode the ESP32 synchronizes the Nano's UTC clock over the BLE control characteristic. The Nano sends timestamped tilt and vibration frames to the ESP32, which publishes them using the standard telemetry topics and payload shape.

Node-RED tracks each device separately. A hive counts as offline when its `node` is offline.

## 4. Commands

Topic: `hive/<hive_id>/cmd/<action>`
QoS 1, not retained, JSON object payload. Devices subscribe to `hive/<hive_id>/cmd/#`.

| Action | Payload | Effect | State |
|---|---|---|---|
| `test` | any text | prints the message on the serial console | ✅ |
| `set_interval` | `{"seconds":10}` | changes the publishing period of all sensors on that hive (swarm pre-warning rule) | 🟡 |
| `relay` | `{"state":"on"}` or `{"state":"off"}` | switches the fan relay (an LED stands in if no relay is available) | 🟡 |

## 5. Source labelling

The dataset needs to say whether a row came from real hardware or from a simulator.

Every telemetry message carries `source`: simulator messages use `sim`; current hardware bench measurements use `real_bench`. A future instrumented apiary can use `real`. Hive ID allocation and this field must agree. Presence/status messages are not telemetry and have no source field.

## 6. Faults and missing data

- A sensor that cannot be read (for example a failed DHT read) publishes nothing for that cycle. No fake values and no `null`.
- Missing messages are the signal for rule 6 (dead sensor): no message for 5 minutes raises the alert and the gap is flagged in the dataset.
- 🟡 Simulators inject faults as stuck values, spikes and gaps, and log each injected fault with a start and end time so the dataset labels are exact.

## 7. Open decisions

1. ~~Presence with several devices per hive.~~ Resolved in 0.2: presence is per device, `hive/<hive_id>/<device>/status`.
2. **Command acknowledgement.** Proposal: the device answers on `hive/<hive_id>/cmd_ack/<action>` with `{"ts":...,"ok":true}`. It makes commands visible and measurable in the demo.
3. **Outdoor weather.** Node-RED polls Open-Meteo every 10 minutes. Does it republish to MQTT (for example `weather/outdoor/<measurement>/state`), or does it write straight to InfluxDB? Republishing keeps everything in one pipeline and in the dataset.
4. ~~Hive ids.~~ Resolved in 0.5: `hive01` is reserved for bench hardware; simulator IDs use `hive-<suffix>-sim` and must be unique.
5. **Timestamp when NTP fails.** Proposal: the device still publishes, with `"ts":null`, and the ingest flow substitutes its own receive time and marks it.

## 8. Change log

| Version | Change |
|---|---|
| 0.1 | First draft from the working ESP32 + DHT11 node |
| 0.2 | Presence moved from `hive/<hive_id>/status` to `hive/<hive_id>/<device>/status` so several devices per hive do not overwrite each other. ESP32 client id is now `<hive_id>-node` |
| 0.3 | `tilt` published every 10 s (was 30 s) so rule 5 can check a 30 s duration. Definitions of `tilt` and `vibration` added. Both sensors tested on the real Nano 33 IoT (✅) |
| 0.4 | Audio sensors documented as coming from a KY-037 analog microphone instead of the INMP441. `sound_level` unit changed from `dB` to `dBFS` (uncalibrated, relative). Definitions of `sound_level`, `dominant_hz` and `band_400_500` added |
| 0.5 | Standardized hardware and simulator telemetry on per-sensor `/state` topics and a common payload with explicit source; reserved distinct hive ID schemes; made simulator presence plain-text and commands use the shared command root |
| 0.6 | Documented the Nano-to-ESP32 BLE gateway as a supported transport, including gateway-synchronized UTC time |
