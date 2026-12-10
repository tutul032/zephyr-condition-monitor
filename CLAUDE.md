# CLAUDE.md — Zephyr condition-monitoring sensor node

## What this repo is
Firmware for a vibration/temperature condition-monitoring node. Target board: ST STWIN.box
(`steval_stwinbx1`). Runs today as a Linux program on Zephyr `native_sim`, with simulated sensors,
and talks MQTT to ThingsBoard (Docker, `~/dev/thingsboard`, port 1883). Only the hardware target
changes later; application code must not depend on `native_sim`.

## Toolchain
- Zephyr v4.5.0, workspace `~/dev/zephyrproject` (activate venv with `zenv`), Zephyr SDK 1.0.1.
- This repo is a west manifest repo (T2 topology): `west.yml` pins Zephyr v4.5.0.
- Build: `west build -b native_sim app -p auto` · Run: `west build -t run` (or `./build/zephyr/zephyr.exe`)
- Real board, build only: `west build -b steval_stwinbx1 app -d build-stwin -p auto`
- Tests: `west twister -T tests -p native_sim` (must pass before any commit)
- Static analysis: `cppcheck` and `clang-tidy` (config in repo root)

## Layout
- `app/src/` application (C++17): `main.cpp`, `health/` (state machine), `telemetry/` (JSON), `transport/` (MQTT), `led/` (virtual LED)
- `app/src/sensors/` hardware abstraction: `sample_source` interface; `replay_source` (synthetic normal + fault scenarios); later `iis3dwb_source` (real sensor via Zephyr sensor API)
- `app/src/dsp/` feature extraction in C (RMS, peak, crest factor, kurtosis, FFT band energy), no heap
- `app/boards/` per-board `.conf` / `.overlay`
- `tests/` ztest suites with `testcase.yaml`, run by twister on `native_sim`
- `thingsboard/` exported dashboard + device profile JSON
- `docs/` architecture, hardware bring-up checklist, `learning-log.md`

## Rules
- Hardware only behind interfaces. No `#ifdef CONFIG_BOARD_NATIVE_SIM` in application logic; board differences go in `boards/*.conf` and the source factory.
- No dynamic allocation after init. Static buffers, `k_msgq` between threads.
- Threads: sampling → features → health/telemetry → MQTT. Priorities and stack sizes in Kconfig.
- Secrets never committed: ThingsBoard access token goes in `app/local.conf` (gitignored), built with `-DEXTRA_CONF_FILE=local.conf`.
- ThingsBoard MQTT API: telemetry `v1/devices/me/telemetry`, client attributes `v1/devices/me/attributes`, RPC requests `v1/devices/me/rpc/request/+`, replies `v1/devices/me/rpc/response/<id>`. Username = access token.
- Every feature: GitHub issue with acceptance criteria → plan mode → branch → tests → one commit per task → PR → CI green → merge. Commit messages: imperative, reference the issue (`Fixes #N`).
- When something fails: read the exact log and find the cause before changing code.
