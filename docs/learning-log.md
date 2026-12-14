# Learning log

One entry per working day, newest first. Short bullets: what was learned, not
what was done (the git log has that). Measured figures from the board go here
too ([hardware-bringup.md](hardware-bringup.md)).

## Template

```markdown
## YYYY-MM-DD: <topic> (#issue)

- Learned: ...
- Surprised me: ...
- Mistake / dead end: ...
- Measured: ...
- Next: ...
```

## 2026-12-14: ThingsBoard export and import (#8)

- ThingsBoard 4.3 stores alarm rules as calculated fields of type ALARM.
  Device profile export leaves them out, so the alarm rule needs its own
  export file and import step.
- Picking a device directly in a widget saves its ID into the dashboard JSON.
  An entity alias (filter: entity name `stwin-node-01`) keeps the dashboard
  portable and free of IDs.
- Testing the import on a disposable ThingsBoard container found problems that
  testing on the dev instance hid: the dev instance already had the IDs.
- The dashboard import resolves aliases only if the device already exists, so
  the import order matters: profile, alarm rule, customer, device, dashboard.
- Customer users cannot call tenant APIs: `scripts/tb-rpc.sh` fails for them,
  while the dashboard RPC buttons (`/api/rpc/twoway/<id>`) work.
