#!/usr/bin/env bash
# Run inside the cloned repo: bash create-issues.sh
set -euo pipefail
mk() { gh issue create --title "$1" --body "$2" >/dev/null && echo "created: $1"; }

mk "Repo skeleton: west manifest, app builds for native_sim and steval_stwinbx1" "Set up the T2 west manifest repo pinned to Zephyr v4.5.0, a minimal C++17 app, CLAUDE.md, .gitignore (build*/, app/local.conf), Apache-2.0 LICENSE.

Acceptance criteria
- [ ] \`west build -b native_sim app -p auto\` succeeds and running it prints a boot banner with the app version
- [ ] \`west build -b steval_stwinbx1 app -d build-stwin -p auto\` succeeds
- [ ] \`app/local.conf\` is gitignored"

mk "Sensor abstraction + synthetic replay source (normal and fault scenarios)" "Add a \`sample_source\` interface and a \`replay_source\` that generates IIS3DWB-like vibration (3 axes, 26.7 kHz nominal, decimated for sim) plus temperature, for scenarios: normal, imbalance (1x rpm rising), bearing fault (high-frequency impulses), overheating (temp ramp). Deterministic with a seed. Scenario selectable by Kconfig and by a runtime command.

Acceptance criteria
- [ ] Same seed gives identical samples (ztest)
- [ ] Each scenario stays within its documented amplitude/temperature range (ztest)
- [ ] App code only uses the interface, never the concrete class"

mk "Feature extraction in C: RMS, peak, crest factor, kurtosis, FFT band energies" "Pure C, no heap, fixed block size (e.g. 1024). FFT: CMSIS-DSP if available on native_sim, otherwise own radix-2.

Acceptance criteria
- [ ] Sine amplitude A: RMS = A/sqrt(2) within 1 % (ztest)
- [ ] Sine at f: FFT peak in the correct bin (ztest)
- [ ] Gaussian noise: kurtosis ≈ 3 ± 0.3; impulse train: kurtosis > 6 (ztest)
- [ ] Processing one block on native_sim is logged with its duration"

mk "Health state machine OK/WARN/ALARM with hysteresis driving a virtual LED" "Thresholds on RMS, kurtosis and temperature with hysteresis and a minimum dwell time. Virtual LED (green/yellow/red) logs changes and exposes its state. Thresholds changeable at runtime.

Acceptance criteria
- [ ] Transitions OK→WARN→ALARM and back are tested, including no flapping around a threshold (ztest)
- [ ] LED colour follows the state unless overridden by an RPC command
- [ ] Normal scenario stays OK for 10 minutes simulated time; bearing-fault scenario reaches ALARM"

mk "MQTT telemetry to ThingsBoard from native_sim" "Use Zephyr MQTT client over native_sim offloaded sockets (host network, no TAP). Broker host/port and access token from Kconfig (\`local.conf\`). Publish JSON telemetry every N seconds: rms_x/y/z, peak, crest, kurtosis, band energies, temp_c, state. Reconnect with exponential backoff.

Acceptance criteria
- [ ] Device stwin-node-01 in ThingsBoard shows all keys in Latest telemetry, updating every N s
- [ ] \`docker compose restart\` of ThingsBoard: node reconnects and resumes within 30 s, no crash
- [ ] Token never appears in git history"

mk "RPC from ThingsBoard: setLed, setThresholds, setScenario" "Subscribe to \`v1/devices/me/rpc/request/+\`, parse JSON, reply on \`v1/devices/me/rpc/response/<id>\`. Publish led and thresholds as client attributes.

Acceptance criteria
- [ ] RPC \`setLed {\"color\":\"red\"}\` from the dashboard: node logs LED red and attribute led=red within 2 s
- [ ] Unknown method or bad params gets an error reply, node keeps running (ztest for the parser)
- [ ] \`setScenario bearing_fault\` leads to ALARM on the dashboard"

mk "CI: twister tests, real-board build, static analysis" "GitHub Actions on push and PR: Zephyr CI container (or setup action) pinned to v4.5.0, \`west twister -T tests -p native_sim\`, \`west build -b steval_stwinbx1 app\`, cppcheck + clang-tidy. Cache west modules.

Acceptance criteria
- [ ] Workflow green on main; a failing test makes it red
- [ ] Build badge in README
- [ ] Total run time under 15 minutes"

mk "ThingsBoard: customer, device profile, dashboard exported to repo" "Create customer 'Demo Plant', customer user, device profile 'STWIN node' with alarm rules (state == ALARM), device stwin-node-01 assigned to the customer, dashboard with vibration/temp charts, state card, LED control (RPC buttons). Export JSON into \`thingsboard/\`.

Acceptance criteria
- [ ] Customer user sees only their device and dashboard
- [ ] Bearing-fault scenario raises a ThingsBoard alarm; LED button turns the node LED red
- [ ] Import instructions in README work on a fresh ThingsBoard"

mk "README, architecture diagram, hardware bring-up checklist, learning log" "Acceptance criteria
- [ ] README: what it is, diagram, quick start (clone → build → run → see data) tested from a clean clone
- [ ] 'Hardware bring-up checklist' lists what simulation does not prove (timing/IRQ latency, sensor noise, SPI electrics, Wi-Fi/BLE, power)
- [ ] Short demo GIF of dashboard + LED loop
- [ ] docs/learning-log.md exists"
