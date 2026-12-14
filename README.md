# zephyr-condition-monitor

[![CI](https://github.com/tutul032/zephyr-condition-monitor/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/tutul032/zephyr-condition-monitor/actions/workflows/ci.yml)

Firmware for a machine condition-monitoring sensor node on Zephyr RTOS 4.5:
it samples 3-axis vibration and temperature, computes velocity RMS (ISO 10816),
kurtosis and FFT band energies with CMSIS-DSP, classifies machine health as
OK / WARN / ALARM, drives a status LED and sends telemetry to ThingsBoard over
MQTT, which can control the node back via RPC. Today it runs as a Linux
program on Zephyr's `native_sim` with simulated faults (imbalance, bearing
fault, overheating); the same code builds in CI for the target board,
ST STWIN.box (STM32U585, IIS3DWB accelerometer).

![Demo: bearing fault raises an alarm on the ThingsBoard dashboard and turns the LED red](docs/img/demo.gif)

![ThingsBoard dashboard in ALARM state](docs/img/dashboard.png)

## Architecture

```mermaid
flowchart LR
  src["Sensor source<br/>simulated (native_sim)<br/>IIS3DWB (board)"]
  subgraph fw["Zephyr application"]
    samp["sampling thread"]
    feat["features thread<br/>CMSIS-DSP"]
    health["health thread<br/>OK / WARN / ALARM"]
    mqtt["mqtt thread"]
    led["status LED"]
  end
  tb["ThingsBoard<br/>dashboard, alarms"]
  src --> samp
  samp -- "k_msgq" --> feat
  feat -- "k_msgq" --> health
  health --> led
  health -- "k_msgq" --> mqtt
  mqtt -- "MQTT telemetry" --> tb
  tb -- "RPC: setLed, setScenario,<br/>setThresholds, getStatus" --> mqtt
  mqtt -- "command k_msgq" --> health
```

## What this demonstrates

- **Zephyr threads and message queues:** four threads with Kconfig
  priorities, static buffers, no allocation after init, drops counted rather
  than blocking ([architecture](docs/architecture.md#threads-and-queues)).
- **CMSIS-DSP:** Hann-windowed real FFT, band energies, frequency-domain
  integration to velocity, in C without heap (`app/src/dsp/`).
- **ISO 10816 vibration severity:** velocity RMS over 10–1000 Hz with
  WARN/ALARM thresholds and hysteresis ([health](docs/architecture.md#health)).
- **Hardware abstraction:** sensor, LED and transport behind interfaces chosen
  by factories and `boards/*.conf`; no board `#ifdef` in application logic
  ([details](docs/architecture.md#hardware-abstraction)).
- **ztest and twister in CI:** unit and end-to-end fault-scenario tests on
  `native_sim`, plus a build for the real board, on every push and PR.
- **Static analysis:** cppcheck and clang-tidy, zero findings enforced in CI.
- **MQTT and RPC with ThingsBoard:** telemetry, client attributes, alarm
  rule, dashboard, two-way RPC, reconnect with backoff
  ([telemetry and RPC](docs/telemetry-rpc.md)).

## Quick start

Requires the [Zephyr SDK](https://docs.zephyrproject.org/latest/develop/toolchains/zephyr_sdk.html) 1.0.1,
Zephyr's host dependencies ([Getting Started](https://docs.zephyrproject.org/latest/develop/getting_started/index.html))
and `west`.

### Fresh clone (also used by CI)

This repo is a west manifest repository (T2 topology). It fetches Zephyr v4.5.0
plus only the modules it needs (CMSIS, CMSIS-DSP, STM32 HAL).

```sh
mkdir cm-workspace && cd cm-workspace
git clone https://github.com/tutul032/zephyr-condition-monitor.git
west init -l zephyr-condition-monitor
west update
pip install -r zephyr/scripts/requirements.txt
cd zephyr-condition-monitor
```

### Existing Zephyr workspace

Point `ZEPHYR_BASE` at a v4.5.0 workspace and activate its Python venv:

```sh
source ~/dev/zephyrproject/.venv/bin/activate
export ZEPHYR_BASE=~/dev/zephyrproject/zephyr
```

### Build and run

```sh
west build -b native_sim app -p auto       # simulated board, runs on Linux
west build -t run                          # or ./build/zephyr/zephyr.exe (Ctrl+C to stop)

west build -b steval_stwinbx1 app -d build-stwin -p auto   # real board, build only
```

Expected output on `native_sim`:

```
*** Booting Zephyr OS build v4.5.0 ***
[00:00:00.000,000] <inf> app: zephyr-condition-monitor v0.1.0 on native_sim/native
[00:00:00.000,000] <err> mqtt: CONFIG_APP_TB_ACCESS_TOKEN is empty: telemetry disabled. Put the ThingsBoard device token in app/local.conf and build with -DEXTRA_CONF_FILE=local.conf
[00:00:00.000,000] <inf> led: LED off -> green
[00:00:00.000,000] <inf> pipeline: seq=0 state=OK(none) vel=0.44 mm/s kurt=2.95 temp=35.0 C dom_x=24.8 Hz led=green dsp=0 us drops=0/0 tx_drops=0
[00:00:00.300,000] <inf> pipeline: seq=1 state=OK(none) vel=0.43 mm/s kurt=2.95 temp=35.0 C dom_x=25.4 Hz led=green dsp=0 us drops=0/0 tx_drops=0
```

One line per 1024-sample block (~307 ms). The `mqtt` error is expected until
a ThingsBoard token is set (next section); everything else runs without it.

To start in a fault scenario: add
`-- -DCONFIG_APP_REPLAY_SCENARIO_BEARING_FAULT=y` to the build
([scenarios](docs/architecture.md#simulated-scenarios)).

### See the data in ThingsBoard

1. Run ThingsBoard CE (e.g. in Docker, MQTT on `127.0.0.1:1883`) and import
   the device profile, alarm rule and dashboard:
   [thingsboard/README.md](thingsboard/README.md).
2. Copy the access token of the device `stwin-node-01` into `app/local.conf`
   (gitignored, never commit it):

   ```sh
   cp app/local.conf.example app/local.conf   # then set CONFIG_APP_TB_ACCESS_TOKEN
   ```
3. Build with it and run; telemetry arrives every 2 s:

   ```sh
   west build -b native_sim app -p auto -- -DEXTRA_CONF_FILE=local.conf
   ./build/zephyr/zephyr.exe
   ```

Details, telemetry keys and RPC methods: [docs/telemetry-rpc.md](docs/telemetry-rpc.md).

### Tests and static analysis

```sh
west twister -T tests -p native_sim
scripts/static-analysis.sh --build   # later runs: scripts/static-analysis.sh
```

## Documentation

- [docs/architecture.md](docs/architecture.md): threads and queues, hardware
  abstraction, DSP features, health state machine, scenarios, tests and CI
- [docs/telemetry-rpc.md](docs/telemetry-rpc.md): MQTT telemetry, attributes,
  RPC, dashboard
- [thingsboard/README.md](thingsboard/README.md): import on a fresh ThingsBoard
- [docs/hardware-bringup.md](docs/hardware-bringup.md): what simulation cannot
  prove, and the bring-up plan for STWIN.box
- [docs/learning-log.md](docs/learning-log.md)

## Future work

- **Real hardware:** IIS3DWB source with FIFO and anti-alias decimation, GPIO
  LEDs, Wi-Fi or BLE on STWIN.box ([bring-up plan](docs/hardware-bringup.md)).
- **MQTT over TLS:** Zephyr TLS credentials and port 8883 instead of plain
  MQTT with an access token.
- **Envelope analysis for bearing faults:** band-pass, Hilbert envelope and
  envelope spectrum to find BPFO/BPFI peaks, instead of kurtosis alone.
- **Developing faults:** scenarios whose severity grows over hours, to test
  trend detection and early warning, not just step changes.
- **Public dataset replay:** feed recorded bearing data (e.g. CWRU bearing
  data set) through the `SampleSource` interface and check detection against
  labelled faults.

## License

Apache-2.0
