# Substitutions reference

Defaults are defined in `packages/stamplc-base.yaml`. Override any of them in the board file's
`substitutions:` block (a board file's substitutions win over the package's). Descriptions are
shortened from the comments in the base package; the comments there have the full detail.

## Set in the board file (no default in the base package)

| Substitution | Example | Meaning |
|---|---|---|
| `device_name` | `stamplcnorth` | ESPHome node name |
| `friendly_name` | `Trane StamNorth` | Friendly name |
| `zone_label` | `North` | Prefix for device and entity names ("North Trane Thermostat", ...) |
| `ds1_address`, `ds2_address`, `ds3_address` | `0x...` | 1-Wire addresses of the three DS18B20 probes (attic, HVAC return, HVAC duct) |
| `wifi_ssid`, `wifi_password` | `!secret wifi_ssid` | Wi-Fi credentials (substitutions because remote packages cannot use `!secret`) |
| `fallback_password` | `!secret fallback_pass` | Password of the fallback hotspot "<zone_label> Fallback Hotspot" |
| `api_encryption_key` | `!secret stamplcnorth_api_key` | Home Assistant API encryption key |
| `ota_password` | `!secret stamplcnorth_ota_password` | OTA update password |

## Zone package variables (`packages/stamplc-zone.yaml`)

| Variable | Meaning |
|---|---|
| `zone_num` | Zone number on the UX360 (1-based) |
| `zone_name` | Zone name used in entity names, e.g. `Bedrooms` |

## Defaults in the base package

| Substitution | Default | Meaning |
|---|---|---|
| `stamplc_config_version` | `"8.18"` | v8.17c: shown by the diagnostic text sensor "StampPLC Config Version"; must match esphome.project.version. (v8.17d: "Trane Firmware Version" is no longer a substitution; it mirrors the live VersionDetails Config Version.) |
| `mode_code_heat` | `"A"` | UX360 SystemMode / SystemOpStatus.B codes (seen in the original code: A/B/C). |
| `mode_code_cool` | `"B"` | SystemOpStatus.B code for cool. |
| `mode_code_off` | `"C"` | SystemOpStatus.B code for off. |
| `mode_code_heat_cool` | `""` | Auto (heat_cool) is NOT used here and stays disabled: the UX360 Auto code is unknown. |
| `supports_heat_cool` | `"false"` | Enable heat_cool (Auto) on the climate entities. |
| `hold_type` | `"2"` | SpOverride HoldType written by HA. "2" is what the original code sent and the UX360 then shows "Holding Permanently" (schedule is overridden until changed). |
| `min_setpoint_f` | `"55"` | Lowest setpoint accepted by the zone climate entities (°F). |
| `max_setpoint_f` | `"90"` | Highest setpoint accepted by the zone climate entities (°F). |
| `deadband_f` | `"3"` | Minimum difference between heat and cool setpoints (°F). |
| `bus_timeout_ms` | `"90000"` | Bus is considered down when no CAN frame at all was seen for this long (ms). |
| `can_strict_sequence` | `"true"` | Drop a multi-frame JSON message when a frame is missing. Set to "false" ONLY if the "CAN JSON Dropped" counter climbs with every message (= framing assumption wrong). |
| `can_tx_enabled` | `"false"` | v5: master switch for ALL CAN transmits (boot GetProfile, retries, setpoint/mode writes). DEFAULT "false" = pure listen-and-read: in the v3 and v4 logs every "Bus off" / "error-passive" event came within ms after a GetProfile transmit (12/8 17:15:10, 17:15:40, 17:29:14). Set to "true" in the board file only for the deliberate write test (migration step 4). |
| `can_mode` | `"NORMAL"` | v8.13 DIAGNOSTIC (restart investigation): TWAI controller mode. "NORMAL" = as before (ACKs frames, can transmit). "LISTENONLY" = receive only: no ACK bit, no error frames, and NOTHING is transmitted (TX path of every script is skipped). Use it ONLY for the boot test described in the README ("does the UX360 still re-announce itself when we only listen?"). Valid values: NORMAL, LISTENONLY.  (NO_ACK also exists but is not useful here.) |
| `can_safe_shutdown` | `"true"` | v8.14: leave the CAN bus cleanly before an OTA flash and before every software reboot (restart / safe-mode button, end of OTA): wait for our TX to drain (bounded 100 ms), stop the TWAI controller (no ACKs / error frames), and hold the TX pin high (recessive) as a plain GPIO. Resumes the controller if an OTA fails/aborts. "false" = v8.13 behaviour. |
| `can_boot_hold_ms` | `"2000"` | v8.14: at boot, hold the controller stopped for this long after ESPHome started it (TX pin held recessive), then start it on an idle bus. "0" = no hold. Only active with can_safe_shutdown "true". |
| `can_tx_gpio` | `"42"` | StampPLC PWR-CAN pins (SIT1044QTK/3: TXD <- G42 via 100R, RXD -> G43 via 100R; STB is tied to GND on the board). |
| `can_rx_gpio` | `"43"` | CAN RX pin (see can_tx_gpio). |
| `can_request_state` | `"true"` | v6: allow ONLY the read request {"GetProfile":"SYSOP"} (once at boot + up to getprofile_max_retries retries, 60 s apart) while can_tx_enabled stays "false" (writes blocked). Evidence (v4/v5 logs): the SC360 sends its full state (zones, setpoints, mode, names - ~880 frames) only after a GetProfile; with no request (v5) only change updates arrive and most values stay unknown. v7: default on - the v6 log shows the mode only arrived after read requests |
| `can_raw_log` | `"false"` | v6 diagnostic: log raw 0x649 frames (hex) at INFO under tag "trane_raw" - the first 200 frames after boot, then at most 1 per second - plus one line per completed message (length + first 60 chars). Certificate/secret-looking content is never printed. Set "false" after the trial. v7: off by default (the 0x649 framing is now known); set "true" only to debug |
| `can_tx_framing` | `"native"` | v8: how our messages are framed on 0x641. "native" (default) = byte-for-byte what the other nodes send: header C2 0A 30 00 <len+1 LE16> 00 00, frames 01..63, final 0x80\|frame count, NUL-terminated, then the zero-filled end-marker frame (C1/D9/D5/D1/CD/C9/C5). "legacy" = the pre-v8 encoding (header C2 <len> 00.., no 0A 30, no NUL, no end marker); in v3-v7 every second GetProfile ended in "Bus off" within 26-74 ms. |
| `can_tx_quiet_ms` | `"150"` | v8: before a transmit wait until no frame was seen on 0x641/0x649 for this long (ms) - nodes ack on 0x641 within ~3-7 ms of a message, and a frame of ours at the same moment (same CAN ID, different data) is a bit error for both. The wait is bounded (5 s); if the bus never goes quiet the send is skipped (the 60 s retry tries again). |
| `getprofile_max_retries` | `"4"` | v4: how many times (60 s apart) to re-send GetProfile after boot while the mode or zone-1 setpoints are still unknown. Never sent while the bus is silent. |
| `getprofile_retry_s` | `"20"` | v8.1: seconds between GetProfile retries while the mode is still unknown. The 12/9 v8 log showed the SC360 now answers a native GetProfile within ~40 ms, so a short interval is safe (v7 needed 60 s because replies took 25 s). |
| `boot_quiet_s` | `"8"` | v8.2: boot-time GetProfile: after the first received 0x641/0x649 frame wait boot_quiet_s (covers the thermostat's own boot burst of ~6 s), give up waiting after boot_wait_max_s.  The 20 s retries stay the fallback. |
| `boot_wait_max_s` | `"20"` | v8.4 bw20: was "60"; the 12/9 12:47 log with "20" on South filled the zones (first send up 20 s) |
| `zone_airflow_min_pct` | `"40"` | A zone shows the system's heating/cooling action only while its own airflow (%) is above this. Observed on North: an idle zone sits at 23-33 %, a calling zone reaches 100 %. |
| `zone_action_by_airflow` | `"false"` | Legacy airflow-based zone action switch (see zone_action_mode). |
| `zone_action_mode` | `"hcstatus"` | v7 per-zone action. "setpoint" (default) = a zone shows the system's heating/cooling only while its own temperature says it is calling: heating when zone temp <= heat setpoint + zone_call_start_f, back to idle when zone temp >= heat setpoint + zone_call_stop_f (mirror for cooling). "system" = v3-v6 behaviour (every zone mirrors the system action). v8.14 "hcstatus" (default) = the SC360's per-zone call ZoneStatus.N.HcStatus ("3" = calling, "6" = auxiliary heat / calling, "1"/"C"/"4"/"0" = not); the SC360 called heat for North at 72 F with Hsp 71 (12/9 14:34), which the 0.5 F setpoint rule shows as idle. An unknown/unseen HcStatus (e.g. after a boot before the burst, or a cooling code not yet captured) uses "setpoint". |
| `zone_call_start_f` | `"0.5"` | Setpoint rule: start calling when within this many deg F of the setpoint. |
| `zone_call_stop_f` | `"1.0"` | Setpoint rule: stop calling when this many deg F past the setpoint. |
| `state_persist` | `"true"` | v8.8 persistence: keep the last-known system mode, per-zone ZoneMode and Hsp/Csp in flash and seed the cards with them at boot (live bus data always overrides). Flash writes only on change: the change must be stable for state_save_settle_s (one write for a whole boot burst) and writes are at least state_save_min_s apart. |
| `state_save_settle_s` | `"20"` | Persistence: a change must be stable this long before it is written to flash. |
| `state_save_min_s` | `"300"` | Persistence: minimum seconds between flash writes. |
| `zone_temp_persist` | `"true"` | v8.15: last-known zone room temperatures (flash record of its own). Shown on the zone CARD only while the zone has no live temperature (zones 2-6 get theirs only from the SC360 burst / on change) and the record is younger than zone_temp_max_age_h. Written when a zone moved >= 1 F (at most every zone_temp_min_save_min) or every zone_temp_refresh_h. "false" = v8.14. |
| `zone_temp_max_age_h` | `"12"` | Saved zone temperatures older than this are not shown. |
| `zone_temp_min_save_min` | `"60"` | Minimum minutes between saved-temperature writes. |
| `zone_temp_refresh_h` | `"3"` | Saved temperatures are refreshed at least this often (hours). |
| `equip_persist` | `"true"` | v8.19: keep the last decoded "Indoor Blower Speed", "Compressor Demand" and "Compressor Frequency" in flash (record of its own) and publish them once CAN traffic is seen after a reboot, until a live value arrives. If the bus never comes up they stay unknown. The NAN published on bus loss is never saved. `"false"` = 8.18 behaviour (unknown after a reboot). |
| `equip_save_settle_s` | `"30"` | v8.19: a change must be stable this many seconds before it is written. |
| `equip_save_min_min` | `"15"` | v8.19: minimum minutes between writes of normal changes. |
| `equip_save_zero_settle_s` | `"10"` | v8.19: a change to 0 (end of a run) must be stable this many seconds before it is written. |
| `equip_save_zero_min_s` | `"60"` | v8.19: minimum seconds between writes when a value changed to 0. The first write after boot is not delayed by either minimum. |
| `fallback_requests` | `"true"` | v8.8 fallback requests: if after boot neither the system mode (SystemOpStatus.B) nor any ZoneMode has arrived fallback_after_s seconds after our boot SYSOP request, send GetProfile (read) requests for these profiles - the ones the UX360 itself requests at boot - one every fallback_gap_s, at most fallback_max_requests per boot, stopping as soon as the state arrives. GetProfile only (allowed with can_tx_enabled "false"); nothing here writes a setting. |
| `fallback_after_s` | `"30"` | Fallback requests start this many seconds after the boot SYSOP request. |
| `fallback_gap_s` | `"15"` | Seconds between fallback requests. |
| `fallback_max_requests` | `"4"` | Maximum fallback requests per boot. |
| `fallback_profiles` | `"ZONESTATE,THERMOSETTINGS,INDOORSTATE,ODSTATE"` | Profiles requested by the fallback. |
| `infer_system_mode` | `"true"` | v8.9: a zone whose own ZoneMode is "on" but whose system mode (SystemOpStatus.B) is unknown (no live / restored / last-known value) shows an INFERRED mode instead of staying OFF: stage text "Cool" -> cool, any zone HcStatus "3" -> heat, else the outdoor air temperature (below infer_heat_below_f -> heat, otherwise cool). Never saved to flash, never counts as live; State Source says "mode INFERRED (...)". Set infer_system_mode "false" to keep the v8.8 behaviour (card stays OFF). |
| `infer_heat_below_f` | `"65"` | Mode inference: outdoor temperature below this (°F) means heat. |
| `unitid_replay` | `"false"` | v8.10 OPT-IN experiment, NOT enabled: after a boot with no burst (no 0x649 message and no UnitID from the thermostat) by unitid_replay_after_s, replay ONCE the three UnitID messages the North UX360 sent at its boot (byte-identical frames). North board only. Independent of can_tx_enabled. See README "UnitID replay". |
| `unitid_replay_after_s` | `"45"` | UnitID replay: seconds after boot before the replay is considered. |
| `status_probe_enabled` | `"false"` | v8.16 OPT-IN: HA button "Request Full Status (experimental)" sends ONE candidate (chosen with the "Status Probe Candidate" select, default candidate 2) to make the SC360 re-send the full ZoneStatus/ZoneSettings/SystemOpStatus without a UX360 re-announce. Works only if status_probe_enabled AND can_tx_enabled are "true"; at most one send every 30 s. See README "Request Full Status". |
| `status_probe_window_s` | `"6"` | Seconds to wait for the probe answer before re-sending the GetProfile(s). |
| `status_probe_on_boot` | `"true"` | v8.17g (default on): send candidate 2 (RemoveProfile+GetProfile ZONESTATE and SYSOP) automatically ONCE per boot, at least status_probe_boot_after_s after our boot SYSOP request and after the fallback GetProfile sequence, if no live zone mode/setpoint has arrived for this board's zones (status_probe_zones: North 2, South 3) OR no live SystemOpStatus.B has arrived, and no UX360 UnitID was seen in the last 10 s. Still needs status_probe_enabled and can_tx_enabled "true". Set "false" to disable. "Status Probe" shows what it did. See README "Automatic at boot". |
| `status_probe_boot_after_s` | `"30"` | Earliest automatic boot refresh, seconds after the boot SYSOP request. |
| `status_probe_zones` | `"2"` | Number of zones on this board checked for live state (North 2, South 3). |
| `zone_temp_placeholder` | `"false"` | v8.16 OPT-IN, NOT enabled: when a zone's temperature is unknown, show its active setpoint as the card temperature so the thermostat card draws a number instead of the mode text. It is NOT a measurement (README "Placeholder temperature"). |
| `alarm_active_mode` | `"cleared"` | v8.17: "Trane Alarm Active" (SC360 ActiveAlarms on 0x649). Real traffic (11 events, both boards): an Update lists the alarms (SOP 004.00 + SOP 004.02, Level 2, B always "1"), a separate Deleted message clears them 2-76 s later. B never changes. alarm_active_mode "cleared" (default): on while an alarm was received and not yet Deleted, but never longer than alarm_active_window_min after the last Update (guard for a missed Deleted). alarm_active_mode "window": on for alarm_active_window_min after ANY Update, whether it was Deleted or not. |
| `alarm_active_window_min` | `"60"` | Alarm Active window (minutes), see alarm_active_mode. |
| `stale_after_min` | `"720"` | v8.17: "Trane Data Stale". The UX360/SC360 JSON traffic is event driven (HA statistics 12/9-12/10: healthy boards had 2-2.5 h with no complete message), so the default is large. stale_boot_grace_min: with no complete 0x641/0x649 message since boot the sensor turns on after this many minutes of uptime (first messages normally arrive 12-48 s after boot). |
| `stale_boot_grace_min` | `"5"` | Minutes after boot with no complete message before Trane Data Stale turns on. |

Notes:

- `hold_type` is defined but no longer used: since 8.12 the setpoint write sends the
  UX360-identical `HoldType "1"`, `Source "1"`.
- `can_request_state` (default `"true"`) lets the board send the read-only `GetProfile SYSOP`
  request even when `can_tx_enabled` is `"false"`. Writes stay blocked either way.
