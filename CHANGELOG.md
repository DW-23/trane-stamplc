# Changelog

Summary of each release, condensed from the development notes in
[docs/release-notes-history.md](docs/release-notes-history.md). Dates are the dates in those notes.
Unless stated otherwise, the shipped base default of `can_tx_enabled` is `"false"`.

## 8.19 - 2026-12-30
- "Indoor Blower Speed", "Compressor Demand" and "Compressor Frequency" keep their last decoded value across a reboot.
  The values are saved to flash and published once CAN traffic is seen after boot, until the SC360 sends a live value.
  Before 8.19 they stayed unknown until the system next started, changed or stopped. If the bus never comes up they stay unknown.
- Saved 0 is restored as 0, so a stopped system shows 0%.
- Flash wear: a change is written only after it has been stable for 30 s, and at most once every 15 min. A change to 0
  (end of a run) is written after 10 s stable and at least 60 s after the previous write. The NAN published on bus loss is never saved.
- New substitutions: `equip_persist` (default "true"), `equip_save_settle_s`, `equip_save_min_min`, `equip_save_zero_settle_s`,
  `equip_save_zero_min_s`. `equip_persist: "false"` restores the 8.18 behaviour.
- To update, change `v8.18` to `v8.19` in both board files.

## 8.18 - 2026-12-30
- Zone status shows "auxiliary heat" for `HcStatus` "6" (heat pump and electric heat together).
- "6" counts as calling, like "3", for the zone action and for inferred-mode detection.
- Added the live board files (`live/` in the zip; `examples/` here).

## 8.17g - 2026-12-29
- Automatic boot refresh sends status probe candidate 2 (ZONESTATE+SYSOP) once per boot if live
  zone state or live system mode is missing. `status_probe_on_boot` defaults to "true" but still
  needs `status_probe_enabled` and `can_tx_enabled` "true".
- Status Probe Candidate starts at "2 ZONESTATE+SYSOP refresh (Remove+Get)".

## 8.17f - 2026-12-29
- Removed the 0x283 Indoor Temp 1/2 sensors, the 0x283 decoder and Trace 0x283.
- Display "Indoor" line shows the zone 1 temperature.
- Removed the five legacy Active Alarm slot sensors; the 8.17 alarm tracker and Alarm DB Version remain.

## 8.17e - 2026-12-29
- Zone status "waiting to start" for `HcStatus` "A".

## 8.17d - 2026-12-18
- "Trane Firmware Version" is read live from the SC360 `VersionDetails` Config Version instead of a substitution.

## 8.17c - 2026-12-18
- Build fix for ESP-IDF 6.1 (ESPHome 2026.12.1): `can_safety.h` finds the moved TWAI header. First
  shipped in the zip named 8.17b, whose version string still said 8.17a.
- Diagnostic sensors "StampPLC Config Version" and "Trane Firmware Version".

## 8.17a
- Enlarged a buffer to silence a compiler warning.

## 8.17 - 2026-12-10
- SC360 alarm tracking: Trane Last Alarm (+ Level, Origin, Time), Trane Alarm Count, Trane Alarm Active.
- Trane Data Stale and Trane Data Age.

## 8.16c
- SystemOpStatus.A documented as system activity, B as mode; unknown B shown as "unknown (code X)".
- Zone status "C" shown as "relieving air".

## 8.16b
- Probe: own transmissions count as bus activity for the quiet-bus wait (fixes a bus-off when
  queued probe messages followed each other too closely).

## 8.16a
- Status probe tested on North (worked). Optional automatic probe at boot (`status_probe_on_boot`, opt-in then).

## 8.16
- "Request Full Status (experimental)" probe and Status Probe Candidate select (off by default).
- Optional placeholder temperature (`zone_temp_placeholder`, off by default).

## 8.15a
- Setpoint write encoder verified byte-exact against UX360 captures with scheduling off.
- "Relieving air" status investigated.

## 8.15
- Saved zone room temperatures (`zone_temp_persist`).
- `esphome: project` name and version shown in device info.

## 8.14
- Clean CAN stop before OTA and software reboots; boot hold (`can_safe_shutdown`, `can_boot_hold_ms`).
- Per-zone action from `HcStatus` (`zone_action_mode` default "hcstatus").

## 8.13 / 8.13a
- Per-zone mode handling; restart investigation (`can_mode`, Reset Reason).
- 8.13a: restart and safe-mode buttons.

## 8.12
- Both-zones-off test. Draft zone-mode write behind the TX gate.
- Setpoint write uses the UX360 template (Csp before Hsp, HoldType "1", Source "1").

## 8.11
- UX360 reboot test and saved-state check; fixes from those logs.

## 8.10
- Setpoints read from the UX360's own SpOverride Put on 0x641; restored setpoints.
- UnitID replay experiment prepared, not enabled.

## 8.9
- Inferred system mode when a zone is on but the system mode is unknown.

## 8.8
- Last-known mode and setpoints kept in flash (`state_persist`).
- Fallback GetProfile read requests (`fallback_requests`).

## 8.7
- Fix for the Bedrooms card showing OFF after a reboot.

## 8.6
- Zone OFF at the wall unit handled per zone.

## 8.5
- Per-zone `HcStatus` sensors ("Zone N HC Status") and "System Op Status A". Parser only.

## 8.4 (bw20)
- `boot_wait_max_s` default 60 -> 20.

## 8.3, 8.2, 8.1
- Boot-time GetProfile timing fixes.

## 8.0 - 2026-12-09
- Native TX framing, byte-for-byte like the other nodes, and quiet-bus wait before transmit.

## 7
- Raw frame analysis; framing labels; per-zone action derived.

## 6
- `can_request_state` read request; raw frame logging diagnostic.

## 5
- `can_tx_enabled` default "false" (listen-only). Reassembler framing fix.

## 4
- Reassembler and counter fixes after the v3 South log.

## 3
- Fixes after the first South flash (prefix byte, dropped frames).

## 2
- Changes after review of the original `trane_hvac` source and owner answers (HoldType, no Auto).

## 1 - 2026-12-08
- Initial rework: shared base, per-zone package, board files, open `trane_zone` component
  replacing the closed `trane_hvac` climate.
