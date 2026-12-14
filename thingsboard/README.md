# ThingsBoard setup

Exports for ThingsBoard CE 4.3 (tested on 4.3.1.9, Docker):

| File | What | Import in |
|---|---|---|
| `device-profile.json` | device profile `STWIN node` | Profiles > Device profiles |
| `alarm-rule.json` | alarm rule `Machine health` for that profile | Alarms > Alarm rules |
| `dashboard.json` | dashboard `Condition Monitor` | Dashboards |

They hold no access tokens and no entity IDs. The dashboard finds the device by
name through the entity alias `STWIN node` (filter: entity name
`stwin-node-01`), so it works on any ThingsBoard where that device exists.

The alarm rule is a separate file because ThingsBoard 4.3 stores alarm rules as
calculated fields, and device profile export/import leaves them out.

## Import on a fresh ThingsBoard

Log in as a tenant administrator (with the demo data loaded:
`tenant@thingsboard.org` / `tenant`). Order matters: the dashboard alias
resolves on import only if the device already exists.

1. **Device profile.** Profiles > Device profiles > **+** > Import device
   profile > `device-profile.json`.
2. **Alarm rule.** Open the device profile `STWIN node` > tab Alarm rules >
   **+** > Import alarm rule > `alarm-rule.json`, then Add. (Or Alarms >
   Alarm rules > Import alarm rule, with target entity type *Device profile*,
   `STWIN node`.) The rule raises a `Machine health` alarm on the
   device: CRITICAL while telemetry `state` is `ALARM`, WARNING while it is
   `WARN`; it clears when `state` is back to `OK`.
3. **Customer.** Customers > **+** > title `Demo Plant`.
4. **Device.** Entities > Devices > **+** > Add new device: name
   `stwin-node-01`, device profile `STWIN node`. Then on its row, Assign to
   customer > `Demo Plant`. Open the device and Copy access token: it goes
   into `app/local.conf` (see [docs/telemetry-rpc.md](../docs/telemetry-rpc.md#telemetry-to-thingsboard)).
5. **Dashboard.** Dashboards > **+** > Import dashboard > `dashboard.json`.
   No "missing aliases" dialog should appear; if it does, the device from
   step 4 is missing or named differently. Then on its row, Assign to
   customers > `Demo Plant`.
6. **Customer user.** Customers > `Demo Plant` > Manage customer users >
   **+**: e.g. `operator@demo-plant.local`, then activate it (Display
   activation link, or send the activation mail if mail is configured) and
   set a password.

## Check

- Log in as the customer user: Entities > Devices lists only `stwin-node-01`,
  Dashboards lists only `Condition Monitor`.
- Run the node (`./build/zephyr/zephyr.exe`, built with `local.conf`). The
  charts and value cards update every 2 s.
- Press **Bearing Fault** on the dashboard: within about a second the node
  logs `state=ALARM(kurtosis)` and a CRITICAL `Machine health` alarm appears in
  the alarms table. **Set Normal** clears it a few seconds later (hysteresis).
- Press **SetLed Green** during the alarm: the node logs `led: LED red ->
  green`. **SetLed Auto** hands the LED back to the health state.

## Dashboard

- Time-series charts: velocity RMS x/y (`vel_rms_x`, `vel_rms_y`), kurtosis x,
  temperature.
- Value cards: `state`, `led`, dominant frequency x.
- Alarms table: active alarms of the device.
- Command buttons (RPC, see [docs/telemetry-rpc.md](../docs/telemetry-rpc.md#remote-control-rpc)):
  SetLed Red / Green / Auto (`setLed`), Bearing Fault / Set Normal
  (`setScenario`).

## Re-exporting

After changing something in ThingsBoard, export it again (row menu > Export),
then pretty-print the file and check it before committing:

```sh
jq . ~/Downloads/condition_monitor.json > thingsboard/dashboard.json
grep -nE '"(deviceId|tenantId|customerId|entityId)"|[Tt]oken' thingsboard/*.json
```

The dashboard editor saves a device picked directly in a widget as
`"type": "device", "deviceId": "<uuid>"`. Use the `STWIN node` alias as the
widget's datasource and RPC target instead; otherwise the import breaks on
every other ThingsBoard.
