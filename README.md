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

### Static analysis

cppcheck and clang-tidy (config: `.clang-tidy`, `.cppcheck-suppressions`) run on
`app/src` and `tests`; any finding fails. clang-tidy reads the compile databases
of two native_sim builds:

```sh
west build -b native_sim app -d build -p auto
west build -b native_sim tests/sensors -d build-tests -p auto
scripts/static-analysis.sh
```

CI (`.github/workflows/ci.yml`) runs twister, the `steval_stwinbx1` build and
static analysis on every push to `master` and every pull request.

Expected output on `native_sim`:

```
*** Booting Zephyr OS build v4.5.0 ***
[00:00:00.000,000] <inf> app: zephyr-condition-monitor v0.1.0 on native_sim/native
```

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
