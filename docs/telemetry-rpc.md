# Telemetry and remote control

How the node talks to ThingsBoard over MQTT: setup, telemetry keys, client
attributes, reconnects, and the RPC methods that control it remotely. The
ThingsBoard side (device profile, alarm rule, dashboard, customer) is in
[../thingsboard/README.md](../thingsboard/README.md).

## Telemetry to ThingsBoard

On `native_sim` the node publishes to ThingsBoard over MQTT, using
offloaded sockets (NSOS): Zephyr's sockets are the host's own, so no TAP
interface and no root are needed and `127.0.0.1:1883` reaches ThingsBoard in
Docker. `steval_stwinbx1` has no network yet and uses a null transport
(telemetry is discarded; the build pulls in no networking).

1. In ThingsBoard, create the device `stwin-node-01` and copy its access token
   (Devices > stwin-node-01 > Copy access token). To set up the device
   profile, alarm rule, customer and dashboard as well, follow
   [thingsboard/README.md](../thingsboard/README.md).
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

## Remote control (RPC)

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

## Dashboard

![Condition Monitor dashboard in ThingsBoard](img/dashboard.png)

The `Condition Monitor` dashboard shows velocity RMS, kurtosis and temperature
over time, the health state, LED colour and dominant frequency, the active
`Machine health` alarms, and buttons that call `setLed` and `setScenario`.
The device profile, alarm rule and dashboard are exported in
[`thingsboard/`](../thingsboard/); [thingsboard/README.md](../thingsboard/README.md)
has the import steps for a fresh ThingsBoard, including the customer
`Demo Plant` and a customer user who sees only this device and dashboard.
