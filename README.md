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
[00:00:00.000,000] <inf> app: scenario=normal rms_x=0.0163 g kurtosis_x=2.87 vel_rms_x=0.42 mm/s dominant_x=26.0 Hz temp=34.99 C dsp=0 us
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

The `dsp=` figure in the log is the processing time of one block, measured with
`k_cycle_get_32()`. It is meaningful on the board only: on `native_sim`
simulated time does not advance while code runs, so it reads 0 us.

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

### Secrets

The ThingsBoard access token goes in `app/local.conf` (gitignored), added with
`west build ... -- -DEXTRA_CONF_FILE=local.conf`.

## License

Apache-2.0
