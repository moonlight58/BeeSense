# BeeSense

IoT monitoring of beehives: swarming and honey flow, without opening the hive.

**Course:** IoT Data Streams, Master 1, 2026-2027 (final project, SAE)
**Group:** Harry BOISSELOT, Théo BLESSING, Gaël RÖTHLIN
**Path:** A (low-rate data: Mosquitto, Node-RED, InfluxDB, Grafana)

## Problem

A beekeeper with several hives has to open them to know what is happening, which stresses the colony and costs time. Two events matter most: swarming (a large part of the colony leaves, taking a large share of the honey harvest with it) and the honey flow (when to add a honey super, when to harvest). Both leave traces in hive weight, internal temperature and sound. BeeSense gives the beekeeper a live view of every hive, a warning before a likely swarm, and an alert when one has happened.

## Status

| Part | State |
|---|---|
| Mosquitto broker | running (Docker) |
| ESP32 brood node (DHT11 stand-in): Wi-Fi, NTP, MQTT QoS 1, retained status, Last Will, command subscription | working |
| Nano 33 IoT body node: IMU tilt and vibration over BLE to ESP32 gateway | implemented; needs hardware validation |
| Microphone: KY-037 analog stand-in for the INMP441, FFT bench-tested (440 Hz tone locks at 442 Hz at 1-2 cm), not yet integrated in the node firmware | partly working |
| Scale: HX711 and load cells in hand, not wired yet | not started |
| BLE link Nano to ESP32 | implemented in firmware; needs hardware validation (Wi-Fi fallback retained) |
| Node-RED, InfluxDB, Grafana | provisioned by Docker Compose |
| Python simulator | publishes contract-shaped sensor readings under unique simulated hive IDs |
| One-command development startup | `scripts/dev-up.sh` starts the Wi-Fi AP and full Docker Compose stack |
| Raspberry Pi backend deployment | `scripts/pi-up.sh` starts the Compose stack on 64-bit Raspberry Pi OS |
| Dataset and data dictionary | TODO |

## Hardware deviations from the proposal

Some parts differ from the proposal because of what was available. The most important one: **the microphone is a KY-037 analog module, not the planned INMP441**, so the audio features are noisier and uncalibrated and are only used as relative values (against each hive's own baseline). Temperature and humidity come from a DHT11 instead of the DS18B20 and SHT31. The full list, the limits, the bench measurements and what is still untested are in [docs/hardware-notes.md](docs/hardware-notes.md).

## Architecture

```mermaid
flowchart LR
    subgraph Edge
        ESP[ESP32 hive node<br/>scale, brood probe, mic, relay]
        NANO[Arduino Nano 33 IoT<br/>IMU: tilt, vibration]
        SIM[6 simulated hives<br/>Python, 18 virtual sensors]
    end
    subgraph Pi[Raspberry Pi - Docker Compose]
        MQ[Mosquitto]
        NR[Node-RED<br/>rules + commands]
        DB[(InfluxDB)]
        GF[Grafana<br/>2 dashboards]
    end
    TG[Telegram Bot API]
    OM[Open-Meteo API]

    NANO -- BLE --> ESP
    ESP -- MQTT --> MQ
    SIM -- MQTT --> MQ
    MQ --> NR
    NR --> DB
    DB --> GF
    NR -- HTTP --> TG
    OM -- HTTP --> NR
    NR -- cmd over MQTT --> MQ
    MQ -- cmd --> ESP
```

Protocols: MQTT (telemetry, commands, presence), BLE (Nano 33 IoT to ESP32 gateway), HTTP/REST (Open-Meteo in, Telegram out).

## Data flow

1. Hardware and simulators publish one reading per topic to `hive/<hive_id>/<sensor>/state` using the same JSON shape. `hive01` is bench hardware; simulators use unique `hive-<suffix>-sim` IDs. Every reading carries `source` (`real_bench` or `sim`).
2. Node-RED subscribes, writes every reading to InfluxDB and evaluates the six rules.
3. Rules can send a Telegram notification and publish a command back to `hive/<hive_id>/cmd/<action>`.
4. Grafana reads InfluxDB for the operations and business dashboards.
5. The dataset for the Machine Learning for IoT course is exported from InfluxDB.

## Topics and message formats

The full specification is in [docs/contract.md](docs/contract.md). Summary:

| Topic | Payload | QoS | Retained |
|---|---|---|---|
| `hive/<hive_id>/<sensor>/state` | `{"ts":"2026-12-06T13:23:24Z","value":21.4,"unit":"C","source":"sim"}` (hardware uses `real_bench`) | 1 | no |
| `hive/<hive_id>/<device>/status` | `online` / `offline` (Last Will or gateway connection state), device is `node`, `body` or `sim` | 1 | yes |
| `hive/<hive_id>/cmd/<action>` | JSON object | 1 | no |

`node`, `body`, and `sim` are device names in the retained presence topic. They describe the ESP32, Nano body sensor, or simulator process. They are not telemetry namespaces: both hardware and simulated readings use the sensor topic shape above; `hive_id` and the payload's `source` distinguish their origin.

## Repository layout

```
.
├── docs/
│   ├── contract.md            interface contract (topics, payloads, units)
│   └── hardware-notes.md      deviations from the proposal and bench results
├── firmware/
│   ├── brood_node/            ESP32 sketch (Arduino framework)
│   ├── body_node/             Arduino Nano 33 IoT sketch (IMU)
│   ├── mic_test/              bench test: raw KY-037 readings (min, max, mean, RMS)
│   └── mic_fft_test/          bench test: FFT, dominant frequency, 400-500 Hz share
├── mosquitto/
│   └── mosquitto.conf         broker configuration
├── scripts/
│   ├── dev-up.sh              laptop dev network (Docker, broker, AP, forwarding)
│   └── pi-up.sh               Raspberry Pi backend stack
└── README.md
```

The simulator publishes the shared per-sensor `/state` format; see [docs/contract.md](docs/contract.md) for topic and source rules.

## How to run

### Start everything

Start the full local stack and the development Wi-Fi access point from the repository root with:

```bash
./scripts/dev-up.sh
```

This starts Mosquitto, InfluxDB, Node-RED, Grafana, and one simulated hive. It also brings up the `IoTLab` access point and forwarding rules used by the hardware. If you have the old standalone Docker container named `mosquitto`, the script stops it so the Compose broker can use port 1883; it leaves that container intact. Flash both boards once; they can be powered before or after this command and connect automatically. The script cannot flash or power the boards.

Open Node-RED at <http://localhost:1880> and Grafana at <http://localhost:3000> (login `admin` / `admin`). To inspect MQTT, run `docker compose exec mosquitto mosquitto_sub -t 'hive/#' -v` from the repository root. Stop the software stack with `docker compose down`; named data volumes are preserved.

Send a test command to the hardware with `docker compose exec mosquitto mosquitto_pub -t 'hive/hive01/cmd/test' -m 'hi' -q 1`.

### Raspberry Pi deployment

The Raspberry Pi hosts Mosquitto, Node-RED, InfluxDB, and Grafana. Use 64-bit Raspberry Pi OS with Docker Engine and the Docker Compose plugin installed. Connect the Pi and ESP32 to the same reachable network and give the Pi a stable LAN address, such as a DHCP reservation. On the Pi, clone this repository and run:

```bash
./scripts/pi-up.sh
```

The script starts the backend and simulator without changing the Pi's Wi-Fi or firewall. Open Grafana at `http://<pi-ip>:3000` and Node-RED at `http://<pi-ip>:1880`. Set `MQTT_HOST` in the ESP32's `firmware/brood_node/secrets.h` to the Pi's stable LAN IP before flashing the gateway sketch. When using the laptop `IoTLab` development AP instead, use `10.42.0.1`. The Nano BLE-primary sketch connects to the ESP32 and needs no MQTT broker address. Stop the Pi stack with `sudo docker compose down` from the repository directory. When the Pi is the deployment broker, use the Pi's Grafana and stop the laptop stack to avoid looking at a separate database.

### ESP32 firmware

Board: `ESP32 Dev Module`, Arduino framework.

The gateway BLE code uses the ESP32 Arduino core 2.x `BLEDevice` API, bundled with the board package.

Libraries (Library Manager): `MQTT` by Joel Gaehwiler, `DHT sensor library` by Adafruit, `Adafruit Unified Sensor`.

1. Copy `firmware/brood_node/secrets.h.example` to `firmware/brood_node/secrets.h` and fill in Wi-Fi credentials and the broker IP. `secrets.h` is git-ignored.
2. Wiring: DHT11 VCC to 3.3 V, GND to GND, data to GPIO 4.
3. Open `firmware/brood_node/brood_node.ino`, flash, and open the Serial Monitor at 115200 baud.

Expected output: `Got IP`, `NTP ok`, `MQTT connected`, then two messages every 30 s.

### Nano 33 IoT firmware

Board: `Arduino NANO 33 IoT` (core `Arduino SAMD Boards`, fqbn `arduino:samd:nano_33_iot`). The IMU is built in, so there is no wiring.

Libraries: `ArduinoBLE`, `Arduino_LSM6DS3`. The BLE-primary sketch does not connect to Wi-Fi or MQTT; the ESP32 gateway handles both.

1. Mount the board flat, face up. Flash `firmware/body_node/body_node.ino` and open the Serial Monitor at 115200 baud.

The Nano advertises the `BeeSense-body` BLE service. The ESP32 scans for it, synchronizes its clock, and forwards tilt every 10 s and vibration every 30 s to the existing MQTT topics. The ESP32 publishes `hive/hive01/body/status` from the BLE connection state. Keep the two boards near each other during testing.

The BLE service UUID is `8f6c1000-7e57-4f4a-9c52-6b0d7b4e0001`; its notify characteristic is `8f6c1001-7e57-4f4a-9c52-6b0d7b4e0001` and its write characteristic is `8f6c1002-7e57-4f4a-9c52-6b0d7b4e0001`. Telemetry frames are `T,<unix-seconds>,<degrees>` or `V,<unix-seconds>,<g>`. The gateway writes `E:<unix-seconds>` for clock sync and `C:<text>` for the supported `test` command.

The previous direct Wi-Fi/MQTT Nano sketch is retained in `firmware/body_node_wifi_fallback/` for fallback use. It requires its own `secrets.h` copy as before. If that Wi-Fi sketch cannot connect, its NINA firmware may need updating.

## Development network notes

The ESP32 could not join the Freebox, so development uses a Wi-Fi access point created on the laptop. Things that went wrong, so nobody loses an afternoon on them again:

- **Access point:** NetworkManager connection `IoTLab`, shared mode. The laptop is `10.42.0.1`, which is the broker address in `secrets.h`. Internet comes from phone USB tethering.
- **2.4 GHz only:** the ESP32 cannot see 5 GHz. The AP is pinned to band `bg`, channel 6.
- **Management frame protection:** the ESP32 only joined after disabling it on the AP: `nmcli connection modify IoTLab 802-11-wireless-security.pmf 1`, then bring the connection down and up.
- **Docker blocks forwarding:** Docker sets the firewall FORWARD policy to DROP, so devices on the AP get no internet (NTP hangs). Fix, until it is made persistent:
  ```bash
  sudo iptables -I DOCKER-USER -i wlan0 -j ACCEPT
  sudo iptables -I DOCKER-USER -o wlan0 -m conntrack --ctstate RELATED,ESTABLISHED -j ACCEPT
  ```
- **One radio:** `wlan0` is either an AP or a client. Joining another Wi-Fi takes the AP down.
- **After a reboot:** for laptop development, run `scripts/dev-up.sh`; it starts Docker, the broker and the AP and re-applies the forwarding rules. On the Pi, Docker is enabled at boot and Compose services restart automatically; run `scripts/pi-up.sh` after code or Compose configuration changes.

## Measurements

TODO, to be filled on the Raspberry Pi: `docker stats` per container, messages per second, rule latency (message in to command out).

## Dataset

Real-sensor rows come from bench tests, not an instrumented hive, and carry `source=real_bench`. Generated rows carry `source=sim`; simulated hives have distinct IDs. Labels on simulated events come from the simulator's injection log.

## Team and ownership

| Workstream | Owner |
|---|---|
| Edge and firmware (ESP32, Nano 33 IoT, BLE, MQTT client on devices) | Gaël RÖTHLIN |
| Backend and rules (Docker Compose, Node-RED, InfluxDB, Telegram) | Théo BLESSING |
| Simulation, data and visualization (simulators, Grafana, dataset) | Harry BOISSELOT |

Everyone commits under their own name and reviews someone else's pull requests.
