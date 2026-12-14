# Architecture

How the node is built: threads and queues, the hardware abstraction, feature
extraction, the health state machine, the simulated scenarios, and how it is
tested. Telemetry and remote control are in [telemetry-rpc.md](telemetry-rpc.md);
what changes on the real board is in [hardware-bringup.md](hardware-bringup.md).

```mermaid
flowchart LR
  src["SampleSource<br/>replay_source (native_sim)<br/>iis3dwb_source (board, planned)"]
  subgraph fw["Zephyr application"]
    samp["sampling<br/>prio 5"]
    feat["features<br/>prio 7, CMSIS-DSP"]
    health["health<br/>prio 9<br/>HealthMonitor"]
    led["status LED"]
    mqtt["mqtt<br/>prio 10"]
  end
  tb["ThingsBoard<br/>dashboard, alarm rule"]
  src --> samp
  samp -- "k_msgq(1): block*" --> feat
  feat -- "k_msgq(4): FeatureRecord" --> health
  health --> led
  health -- "k_msgq(4): TelemetryRecord" --> mqtt
  mqtt -- "MQTT telemetry, attributes" --> tb
  tb -- "RPC setLed, setThresholds,<br/>setScenario, getStatus" --> mqtt
  mqtt -- "k_msgq(4): Command" --> health
```

## Threads and queues

| Thread | Priority | Stack | Does |
|---|---|---|---|
| sampling | 5 | 1024 | reads one block per 1024/3333 Hz = 307 ms from the `SampleSource`, paced on absolute deadlines (no drift); blocks come from a static pool of 3 passed by pointer |
| features | 7 | 2048 | runs `dsp_compute()` on x, y and z (only this thread uses dsp) |
| health | 9 | 2048 | applies pending RPC commands, feeds the `HealthMonitor`, drives the LED, publishes a status snapshot for `getStatus`, offers a telemetry record, logs one line per block |
| mqtt | 10 | 4096 | MQTT client: publishes the latest record every `CONFIG_APP_TELEMETRY_PERIOD_MS`, handles RPC, reconnects with backoff |

- Every hand-over is a `k_msgq` with a non-blocking put. A full queue drops the
  block or record and counts it (`drops=blocks/records`, `tx_drops=` in the
  log, `drops` in telemetry); the sampler never blocks.
- The health thread is the only owner of the `HealthMonitor` and the LED.
  The mqtt thread never calls them: `setLed` and `setThresholds` go through
  the command queue, which the health thread drains before every block, so
  they take effect within one block (~307 ms).
- No dynamic allocation after init: buffers, queues and stacks are static.
- Priorities, stack sizes and queue depths are Kconfig options
  (`app/src/pipeline/Kconfig`, `app/src/transport/Kconfig`).

## Hardware abstraction

Application code never names a board. Board differences live in
`app/boards/<board>.conf` and in three factories:

| Interface | native_sim | steval_stwinbx1 |
|---|---|---|
| `sensors::SampleSource` (`source_factory.cpp`) | `ReplaySource`: synthetic signals and fault scenarios | planned: `iis3dwb_source` via the Zephyr sensor API |
| `led::Led` (`led_factory.cpp`) | `LogLed`: logs colour changes | `LogLed` today; GPIO LEDs planned |
| `transport::Transport` (`transport_factory.cpp`) | `MqttTransport` over offloaded sockets | `NullTransport` (no network yet) |

Both sample sources deliver 3333 Hz: the IIS3DWB runs at 26.7 kHz and is
decimated by 8 (`sample_source.hpp`), so the DSP code is the same on both.

## Features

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

## Health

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

## Simulated scenarios

On `native_sim` the sensor is a deterministic synthetic source with four
scenarios: `normal`, `imbalance`, `bearing_fault`, `overheating` (physics and
ranges in `app/src/sensors/replay_source.hpp`). Choose the boot scenario and
seed with Kconfig:

```sh
west build -b native_sim app -p auto -- \
  -DCONFIG_APP_REPLAY_SCENARIO_BEARING_FAULT=y -DCONFIG_APP_REPLAY_SEED=42
./build/zephyr/zephyr.exe -stop_at=10      # run 10 s of simulated time, then exit
```

## Tests and CI

ztest suites in `tests/` run under twister on `native_sim`: `dsp.features`,
`health.monitor`, `sensors.replay_source`, `telemetry.json`, `rpc.json`
(including the end-to-end fault scenarios through DSP and health).

```sh
west twister -T tests -p native_sim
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
