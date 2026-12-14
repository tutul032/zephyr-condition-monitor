# zephyr-condition-monitor

[![CI](https://github.com/tutul032/zephyr-condition-monitor/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/tutul032/zephyr-condition-monitor/actions/workflows/ci.yml)

Vibration/temperature condition-monitoring node on Zephyr RTOS (v4.5.0).
Target board: ST STWIN.box (`steval_stwinbx1`); develop and test on `native_sim`.

## Quick start

Requires the [Zephyr SDK](https://docs.zephyrproject.org/latest/develop/toolchains/zephyr_sdk.html) 1.0.1 and `west`.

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

west twister -T tests -p native_sim        # tests
```

Expected output on `native_sim`:

```
*** Booting Zephyr OS build v4.5.0 ***
[00:00:00.000,000] <inf> app: zephyr-condition-monitor v0.1.0 on native_sim/native
[00:00:00.000,000] <inf> led: LED off -> green
[00:00:00.000,000] <inf> pipeline: seq=0 state=OK(none) vel=0.44 mm/s kurt=2.95 temp=35.0 C dom_x=24.8 Hz led=green dsp=0 us drops=0/0
[00:00:00.300,000] <inf> pipeline: seq=1 state=OK(none) vel=0.43 mm/s kurt=2.95 temp=35.0 C dom_x=25.4 Hz led=green dsp=0 us drops=0/0
```

### Static analysis

cppcheck and clang-tidy (config: `.clang-tidy`, `.cppcheck-suppressions`) run on
`app/src` and `tests`; any finding fails. clang-tidy reads the compile databases
of native_sim builds of the app and of every test suite; `--build` makes them:

```sh
scripts/static-analysis.sh --build   # later runs: scripts/static-analysis.sh
```

CI (`.github/workflows/ci.yml`) runs twister, the `steval_stwinbx1` build and
static analysis on every push to `master` and every pull request.

### Features

`app/src/dsp/features.{h,c}` (C, no heap) turns one axis of a 1024-sample block
(3333 Hz) into: RMS, peak, crest factor and kurtosis (mean removed, so gravity
on z does not count), energy in five bands (0–50, 50–200, 200–500, 500–1000,
1000–1666 Hz) from a Hann-windowed CMSIS-DSP `arm_rfft_fast_f32`, the dominant
frequency, and velocity RMS in mm/s over 10–1000 Hz (ISO 10816 style,
integrated in the frequency domain). Buffers are static: `dsp_compute()` is
not reentrant.

The `dsp=` figure in the log is the processing time of one block (x, y and z), measured with
`k_cycle_get_32()`. It is meaningful on the board only: on `native_sim`
simulated time does not advance while code runs, so it reads 0 us.

### Pipeline

```
SampleSource --> [sampling] --block*--> [features] --FeatureRecord--> [health] --> LED, log
                  prio 5    k_msgq(1)    prio 7, dsp   k_msgq(4)       prio 9
```

- **sampling** reads one block per 1024/3333 Hz = 307 ms, paced on absolute
  deadlines (no drift). Blocks come from a static pool of 3 passed by pointer.
- **features** runs `dsp_compute()` on x, y and z (only this thread uses dsp).
- **health** feeds the HealthMonitor, drives the LED and logs one line per block.
- A full queue drops the block or record and counts it (`drops=blocks/records`);
  the sampler never blocks. Priorities, stack sizes and the record queue depth
  are Kconfig options (`app/src/pipeline/Kconfig`).

### Health

`app/src/health/` (pure C++, no Zephyr) turns each block into OK / WARN / ALARM
and names the metric that triggered it; the overall state is the worst metric.

| Metric | Input | WARN | ALARM |
|---|---|---|---|
| velocity RMS (ISO 10816 class I) | max of x, y | 1.8 mm/s | 4.5 mm/s |
| kurtosis | max of x, y | 4 | 6 |
| temperature | | 60 °C | 75 °C |

A level is entered after 3 consecutive blocks at or above its threshold and
left after 10 consecutive blocks below 90 % of it, so input oscillating around
a threshold does not flap. Thresholds can be changed at runtime
(`set_thresholds()`, validated: 0 < WARN < ALARM; remotely with the
`setThresholds` RPC). The LED shows green / yellow / red for the state unless
a manual override is set (`setLed` RPC).

On the replay scenarios (`tests/dsp`, `health_e2e`): normal stays OK for 10
minutes; bearing_fault reaches ALARM (kurtosis) in 0.9 s, imbalance (velocity)
in 7.7 s, overheating (temperature) in 80.2 s.

### Simulated scenarios

On `native_sim` the sensor is a deterministic synthetic source with four
scenarios: `normal`, `imbalance`, `bearing_fault`, `overheating` (physics and
ranges in `app/src/sensors/replay_source.hpp`). Choose the boot scenario and
seed with Kconfig:

```sh
west build -b native_sim app -p auto -- \
  -DCONFIG_APP_REPLAY_SCENARIO_BEARING_FAULT=y -DCONFIG_APP_REPLAY_SEED=42
./build/zephyr/zephyr.exe -stop_at=10      # run 10 s of simulated time, then exit
```

### Telemetry to ThingsBoard

On `native_sim` the node publishes to ThingsBoard over MQTT, using
offloaded sockets (NSOS): Zephyr's sockets are the host's own, so no TAP
interface and no root are needed and `127.0.0.1:1883` reaches ThingsBoard in
Docker. `steval_stwinbx1` has no network yet and uses a null transport
(telemetry is discarded; the build pulls in no networking).

1. In ThingsBoard, create the device `stwin-node-01` and copy its access token
   (Devices > stwin-node-01 > Copy access token). To set up the device
   profile, alarm rule, customer and dashboard as well, follow
   [thingsboard/README.md](thingsboard/README.md).
2. Put the token in `app/local.conf`, which is gitignored. Never commit it.

   ```sh
   cp app/local.conf.example app/local.conf   # then fill in the token
   ```

   ```
   CONFIG_APP_TB_ACCESS_TOKEN="<device access token>"
   ```
3. Build with the extra config file and run:

   ```sh
   west build -b native_sim app -p auto -- -DEXTRA_CONF_FILE=local.conf
   ./build/zephyr/zephyr.exe
   ```

   ```
   <inf> mqtt: telemetry to 127.0.0.1:1883 every 2000 ms (token set, 20 chars)
   <inf> mqtt: connected to 127.0.0.1:1883
   <inf> mqtt: attributes: {"fw_version":"0.1.0","board":"native_sim/native","scenario":"normal","led":"green",...}
   <inf> mqtt: subscribed to v1/devices/me/rpc/request/+
   <inf> mqtt: telemetry (... B, every 2000 ms): {"vel_rms_x":0.43,...}
   ```

Without a token the node logs `CONFIG_APP_TB_ACCESS_TOKEN is empty: telemetry
disabled ...` and runs everything else as usual.

Options (Kconfig, `app/src/transport/Kconfig`; set them in `local.conf` or with
`-DCONFIG_...`):

| Option | Default | |
|---|---|---|
| `CONFIG_APP_TB_HOST` | `"127.0.0.1"` | broker host name or IPv4 address |
| `CONFIG_APP_TB_PORT` | `1883` | |
| `CONFIG_APP_TB_ACCESS_TOKEN` | `""` | device token (secret, `local.conf` only) |
| `CONFIG_APP_TELEMETRY_PERIOD_MS` | `2000` | publish period |
| `CONFIG_APP_MQTT_LOG_LEVEL_DBG` | `n` | log every publish |

Every period the latest block is published to `v1/devices/me/telemetry`:

| Keys | |
|---|---|
| `vel_rms_x`, `vel_rms_y`, `vel_rms_z` | velocity RMS, mm/s (10–1000 Hz) |
| `rms_x/y/z`, `kurtosis_x/y/z`, `crest_x/y/z` | acceleration RMS (g), kurtosis, crest factor |
| `dominant_hz_x` | dominant frequency of x, Hz |
| `band_0_50_x`, `band_50_200_x`, `band_200_500_x`, `band_500_1000_x`, `band_1000_1666_x` | band energies of x, g² |
| `temp_c` | temperature, °C |
| `state`, `trigger`, `led` | `OK`/`WARN`/`ALARM`, metric that triggered it, LED colour |
| `drops` | blocks, feature records and telemetry records dropped since boot |

On each connect, and after every RPC that changes something, the client
attributes go to `v1/devices/me/attributes`: `fw_version`, `board`,
`scenario` (`hw` on a real sensor), `led` (colour shown), `led_mode` (`auto` or
the override colour) and the thresholds `vel_warn`, `vel_alarm`, `kurt_warn`,
`kurt_alarm`, `temp_warn`, `temp_alarm`. If the broker goes away (e.g.
`docker compose restart`), the node reconnects with exponential backoff
(1, 2, 4 ... 30 s) and never stops sampling.

### Remote control (RPC)

The node subscribes to ThingsBoard server-side RPC
(`v1/devices/me/rpc/request/+`) and replies on
`v1/devices/me/rpc/response/<id>` with `{"ok":true,...}` or
`{"ok":false,"error":"..."}`. Unknown methods, bad params and payloads over
512 B get an error reply; the node keeps running.

| Method | Params | Effect |
|---|---|---|
| `setLed` | `{"color":"red"}`: `red`, `yellow`, `green`, `off`, or `auto` | override the LED; `auto` clears the override |
| `setThresholds` | `{"vel_warn","vel_alarm","kurt_warn","kurt_alarm","temp_warn","temp_alarm"}`, all six | new WARN/ALARM thresholds; rejected unless 0 < warn < alarm |
| `setScenario` | `{"scenario":"bearing_fault"}`: `normal`, `imbalance`, `bearing_fault`, `overheating` | switch the simulated source (error on a real sensor) |
| `getStatus` | none | `state`, `trigger`, `led`, `led_mode`, `scenario`, `thresholds` |

The health thread owns the health monitor and the LED, so the mqtt thread
never calls them: `setLed` and `setThresholds` go through a command queue
(`CONFIG_APP_COMMAND_QUEUE_DEPTH`, default 4; full replies `busy, try again`)
that the health thread drains before every block, so they take effect within
one block (~307 ms). `setScenario` calls the thread-safe scenario control
directly. `getStatus` reads a snapshot the health thread publishes after every
block.

From the command line, with the node running (needs `curl` and `jq`):

```sh
scripts/tb-rpc.sh getStatus
scripts/tb-rpc.sh setLed '{"color":"red"}'
scripts/tb-rpc.sh setLed '{"color":"auto"}'
scripts/tb-rpc.sh setScenario '{"scenario":"bearing_fault"}'   # ALARM (kurtosis) in ~1 s
scripts/tb-rpc.sh setThresholds '{"vel_warn":2,"vel_alarm":5,"kurt_warn":4.5,"kurt_alarm":7,"temp_warn":60,"temp_alarm":75}'
```

```
-> stwin-node-01 setLed {"color":"red"}
{
  "ok": true
}
```

```
<inf> mqtt: rpc 1 setLed -> {"ok":true}
<inf> mqtt: attributes: {...,"led":"red","led_mode":"red",...}
<inf> led: LED green -> red
```

The script logs in to ThingsBoard as the tenant and calls the two-way RPC REST
API (`POST /api/rpc/twoway/<device id>`). Settings: `TB_URL`
(`http://localhost:8080`), `TB_USER` / `TB_PASS` (`tenant@thingsboard.org` /
`tenant`, the CE demo tenant), `TB_DEVICE` (`stwin-node-01`), `TB_TIMEOUT_MS`
(`5000`). It exits 3 if the node replied `ok:false`, 1 if ThingsBoard or the
node could not be reached. On a dashboard, an RPC button widget (e.g. "RPC
button" or "Round switch") with the same method and params does the same.

### Dashboard

![Condition Monitor dashboard in ThingsBoard](docs/images/dashboard.png)

The `Condition Monitor` dashboard shows velocity RMS, kurtosis and temperature
over time, the health state, LED colour and dominant frequency, the active
`Machine health` alarms, and buttons that call `setLed` and `setScenario`.
The device profile, alarm rule and dashboard are exported in
[`thingsboard/`](thingsboard/); [thingsboard/README.md](thingsboard/README.md)
has the import steps for a fresh ThingsBoard, including the customer
`Demo Plant` and a customer user who sees only this device and dashboard.

## License

Apache-2.0
