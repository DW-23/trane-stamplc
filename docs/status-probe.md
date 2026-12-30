# Status probe and automatic boot refresh

## Why

The SC360 sends its full state mainly after a request or a UX360 session start. After a StampPLC
reboot the board may only hear change updates, so zone modes, setpoints and temperatures of
zones 2+ can stay unknown or show restored values. A plain `GetProfile` for a profile that is
already subscribed is ignored.

## The probe (8.16)

The Home Assistant button **Request Full Status (experimental)** sends one candidate chosen with
the **Status Probe Candidate** select. It is refused unless **both** `status_probe_enabled` and
`can_tx_enabled` are `"true"`, and is limited to one send every 30 s. The result is shown in the
**Status Probe** text sensor.

| Candidate | Messages |
|---|---|
| 1 ZONESTATE refresh (Remove+Get) | `RemoveProfile ZONESTATE`, `GetProfile ZONESTATE` |
| 2 ZONESTATE+SYSOP refresh (Remove+Get) | `RemoveProfile ZONESTATE`, `RemoveProfile SYSOP`, `GetProfile ZONESTATE`, `GetProfile SYSOP` (default selection since 8.17g) |
| 3 SYSOP refresh (Remove+Get) | SYSOP remove + get |
| 4 GetProfile ZONESTATE only | `GetProfile ZONESTATE` |
| 5 No-op setpoint Put zone 1 | a setpoint Put that changes nothing |

Candidate 1 copies the UX360's own Remove/Get sequence. On North it made the SC360 send full
ZoneSettings and ZoneStatus for all zones within about 1 s, without a UX360 re-announce.

## Automatic at boot (8.17g)

`status_probe_on_boot` defaults to `"true"` since 8.17g, but the refresh only runs when
`status_probe_enabled` and `can_tx_enabled` are both `"true"`.

- Sends **candidate 2** at most **once per boot**, whatever the select shows.
- Needed if none of this board's zones (`status_probe_zones`: default 2, South uses 3) has a live
  mode or setpoint, **or** no live `SystemOpStatus.B` has arrived. Restored values do not count as live.
- Timing: at least `status_probe_boot_after_s` (30 s) after the boot SYSOP request and after the
  fallback GetProfile sequence. With defaults and no replies this is about 90 s after the boot
  request (about 110 s after power-on when the boot request went out at 20 s).
- Waits while a UX360 `UnitID` was seen in the last 10 s, while another probe is active or less
  than 30 s old, and while CAN messages are queued. Skipped for this boot if the CAN bus is not OK.
- If the expected answer is missing after `status_probe_window_s` (6 s), only the two
  `GetProfile` requests are re-sent, once.
- Every `RemoveProfile` briefly interrupts the subscription shared with the UX360, which is why it
  runs only once per boot. On Dec 29, 2026 one candidate 2 refresh restored live status on both boards.

Set `status_probe_on_boot: "false"` in a board file to disable only the automatic refresh.
