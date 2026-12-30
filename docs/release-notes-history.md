# StampPLC / Trane UX360 ESPHome rework (12/8/2026)

## Files
| Path | What |
|---|---|
| config/stamplc-base.yaml | updated shared template (was the 75 KB "base" file) |
| config/stamplc-zone.yaml | NEW per-zone package (climate + zone sensors), included once per zone |
| config/stamplcnorth.yaml, config/stamplcsouth.yaml | updated board files (secrets as !secret) |
| live/stamnorth.yaml, live/stamplcsouth.yaml | the owner's live board files, unchanged from 8.17g; overrides enable CAN transmit and status probes |
| custom_components/trane_zone/ | NEW open-source climate component (replaces the trane_hvac climate) |
| template.diff / boards.diff | unified diffs vs. the originals (template diff ignores CRLF) |
| entity_rename_map.csv | old -> new entity_id map for both boards |
| hosttest/test.cpp, hosttest/real_frames.h | host unit test for the CAN reassembler, the v8 TX encoder (real 0x641 frames) + JSON helpers (passes) |
| config/secrets.yaml | DUMMY values used only for local validation - do not copy |

Install on HA: copy `custom_components/trane_zone` next to the existing `trane_hvac`
folder (the base uses `path: ../custom_components`, i.e. /config/custom_components when the
YAML lives in /config/esphome), copy the 4 YAML files into /config/esphome, and add the secrets
`stamplcnorth_api_key`, `stamplcnorth_ota_password`, `stamplcsouth_api_key`,
`stamplcsouth_ota_password` (same values as today) to the real secrets.yaml.
Note: the North board in the ESPHome dashboard is `trane-stamnorth.yaml`; keep that filename
(rename the new north file to it) so the dashboard entry and hash stay the same.

## Validation (ESPHome 2026.11.1, same as deployed)
* `esphome config` - both boards OK.
* `esphome compile` - both boards build successfully (ESP32-S3, esp-idf), no warnings from our code.
* Host test of the reassembler/JSON helpers (dropped frame, missed header, truncated JSON) - passes.
* Re-built after the v2 changes below, still clean. NOT tested on hardware: nothing was flashed, nothing was changed in HA.

## Assumptions to confirm on the hardware
1. Frame format (from the existing TX script): header 0xC?, middle frames numbered 1,2,3..., final 0x80|len.
   If "CAN JSON Dropped" climbs on every message, set `can_strict_sequence: "false"`.
2. `{"SpOverride":{"Put":{"N":{...}}}}` writes zone N. Only zone 1 was ever written before. Zones 2/3 are untested.
3. HVAC action = demand stage not "--" OR compressor demand > 0 -> heating/cooling; indoor unit state "B" with
   no demand -> fan (same signal the old trane_hvac used). Zone action = system action while that zone's
   airflow >= `zone_airflow_min_pct` (default 40; idle North zone sits at 23-33 %, calling reaches 100 %).
   Assumes ZoneStatus.N.E is airflow % for zones 2-6 too (only verified for zone 1).
4. Mode codes A/B/C = heat/cool/off. Auto is not used and stays disabled (heat_cool removed from the UI).

## v2 (after the owner's answers and the trane_hvac source)
* HoldType "2" ("Holding Permanently") is fine: no Trane schedules, setbacks will be done by HA.
* No Auto mode. No automations use the StampPLC `set_temperature` / `set_mode` API actions; they are kept
  (routed through the zone-1 climate) and can be deleted from `p_api` section of stamplc-base.yaml any time.
* After migration, build the HA setbacks against the new zone climates (e.g. `climate.set_temperature` with
  `target_temp_low`/`target_temp_high` on each zone), not the Nexia ones. Check the zone's Write Status sensor
  says "confirmed" after a setback. Each write overrides the UX360 hold, so it is "set and hold".
* Compared with the old trane_hvac source (original_trane_hvac/, not shipped in the zip): see the chat report.
  Changes made in v2: fan action uses indoor-unit-state "B" (blower speed reads 39-45 % even when idle, so it was
  wrong); removed the duct-rise aux-heat guess; "Cool" stage strings -> cooling; re-request of the SC360 state
  every 30 s while mode/setpoints are unknown (previously only while the bus was silent).

## Migration steps (off Nexia, one board at a time)

### 1. Install the files
1. Copy `custom_components/trane_zone` to `/config/custom_components/trane_zone` (next to `trane_hvac`; leave `trane_hvac` in place for now as a rollback).
2. Back up your current `/config/esphome/*.yaml` for both StampPLCs.
3. Copy `stamplc-base.yaml`, `stamplc-zone.yaml`, `stamplcsouth.yaml` into `/config/esphome`.
   Copy `stamplcnorth.yaml` too, but rename it to `trane-stamnorth.yaml` (replaces the current one when you get to North).
4. Add the 4 secrets to your real `/config/esphome/secrets.yaml` with the SAME values you use today:
   `stamplcnorth_api_key`, `stamplcnorth_ota_password`, `stamplcsouth_api_key`, `stamplcsouth_ota_password`.
   Do not copy the dummy `config/secrets.yaml` from this zip.

### 2. Flash South first (Nexia stays running)
1. ESPHome dashboard -> South board -> Validate, then Install (Wirelessly).
2. Open the logs and confirm:
   * `CAN Bus OK` turns on and stays on.
   * `CAN JSON Messages` keeps climbing; `CAN JSON Dropped` stays near 0.
     If Dropped climbs with every message, set `can_strict_sequence: "false"` in `stamplcsouth.yaml` and reflash.
3. In HA, check the new climates appear: South, Master, Upstairs zones (current temp and setpoints filled in, not unknown).
   The old `climate.trane_stamsouth_trane_hvac_south` will go unavailable - expected.

### 3. Compare with Nexia for about a day (read-only)
Watch these side by side (history graphs are easiest):
* Mode and heat/cool setpoints: new South/Master/Upstairs zones vs `climate.main`, `climate.master`, `climate.upstairs_2`.
* Current temperatures per zone.
* HVAC action (heating/idle/fan) vs Nexia and vs the compressor sensors. Nexia lags by several minutes; the StampPLC should lead it.
* Zone names read correctly (no more "Bedroo3"-style garbage), blower and compressor Hz drop to 0 when off.
If zone actions look wrong for Master/Upstairs, tell me the zone airflow values when idle vs calling and I'll tune `zone_airflow_min_pct`.

### 4. Test writes, one zone at a time
1. South zone (zone 1): raise heat setpoint 1 °F from HA. Within a few seconds `Write Status` should say `confirmed`
   and the UX360 screen should show the new setpoint ("Holding Permanently"). Put it back.
2. Repeat for Master (zone 2), then Upstairs (zone 3). These have never been written before - if Write Status says
   failed/timeout or the UX360 changes the wrong zone, stop and send me the log lines.
3. Change mode heat -> off -> heat once from HA and confirm the UX360 follows.

### 5. Flash North and repeat steps 2-4
North zones: North (zone 1) and Bedrooms (zone 2). Compare against `climate.north` and `climate.bedrooms`.

### 6. Switch HA over
1. Rename the new entity IDs if you want shorter ones (see `entity_rename_map.csv`; renaming in HA keeps history),
   e.g. `climate.trane_north`, `climate.trane_bedrooms`, `climate.trane_south`, `climate.trane_master`, `climate.trane_upstairs`.
2. Update dashboards and automations from `climate.north`, `climate.bedrooms`, `climate.main`, `climate.master`,
   `climate.upstairs_2` to the new zone climates.
3. Delete the old unavailable StampPLC entities (old system climates, "0x490 Status").

### 7. Retire Nexia
1. Disable the Nexia integration (Settings -> Devices & services -> Nexia -> Disable) and run a week on local only.
2. If nothing is missed, delete the integration. Then remove the old `trane_hvac` folder from `/config/custom_components`.

### Rollback (any step)
Restore the backed-up YAML for that board and reinstall it; re-enable Nexia if you disabled it.

## v3 (after South board flash, log 16:59-17:00 CST 12/8)
South log findings and fixes (need a reflash of South to take effect):
1. CAN JSON Dropped grew 21 -> 26 while Messages went 44 -> 51 (about 1 in 3 "dropped"). Cause: a long
   multi-frame blob (a certificate, `\x07{"5":"-----BEGIN CERTIFICATE-----...`) is sent as plain counter frames
   whose 6-bit counter wraps, and has no explicit 0x80 final frame. v2 read any byte0 with bit 7 set as a final
   frame, so it aborted the blob and counted its remaining frames as "final without header" (log L662-L938).
   v2's 1536-byte buffer also overflowed on it (log L680).
   Fix attempted: explicit-final style vs counter style told apart by the declared length in the header.
   **THIS WAS WRONG and is replaced in v4 (see below): v3 parsed no messages at all. Do not use v3.**
2. Every 0x649 JSON starts with one binary prefix byte (0x01, 0x02, 0x07 seen in "Last JSON 649"). Now stripped.
3. Zone climates showed Mode OFF in the log for the first ~70 s after boot until the SC360 sent SystemOpStatus.
   Unchanged in v4 (mode stays "unknown" until the SC360 reports it; recovered at 17:00:48 in the v2 log).
4. Zone action: Master/Upstairs showed idle while Nexia showed heating for all three zones, because their
   ZoneStatus.N.E ("airflow") was 26-29 % (< 40 %). Now every zone mirrors the system action by default
   (`zone_action_by_airflow: "false"`).

## v4 (after the v3 South log 17:14-17:15 CST 12/8) - REPLACES v3, reflash South
What the v3 log showed: `CAN JSON Messages` = 0 the whole time (no "Last JSON" line, climates stuck at Mode OFF),
"Header received before previous message finished", "Discarded corrupt message (889 bytes)", and a
`GetProfile` transmit every 30 s because the mode never became known. v3 ended a message by comparing the received
byte count with the header's declared length. The declared length does not match what is carried, so no message
ever completed and every frame was counted as a drop. (The "Dropped" jumps in bursts were the SC360's periodic
bursts of messages, each one failing.)
Fixes:
1. `trane_json.h`: a final frame is recognised by bit 7 of byte 0 again (exactly like the original code and
   like v2, which did parse 44+ messages). The declared length is used for ONE thing only: a header declaring more
   than 1500 bytes is a bulk blob (the certificate) and is skipped without buffering. Counter wraps 63 -> 1.
   Sequence-gap check only on counter frames 1..63.
2. Counters are split: `CAN JSON Dropped` = real loss only (gap, interleaved header, >2 KB message).
   New diagnostic `CAN Frames Ignored` = harmless (skipped certificate blobs and stray frames of messages whose
   start we never saw). Drop warnings in the log are rate limited to one per 10 s.
3. Transmit safety: GetProfile retries are limited to `getprofile_max_retries` (3, 60 s apart) and are never sent
   while the bus is silent. Master switch `can_tx_enabled: "false"` in the board file disables ALL transmits
   (boot GetProfile, retries, set_temperature/set_mode and the climates' writes) for a purely read-only trial.
   Reason: in the v3 log the 2nd and 3rd GetProfile transmits were followed within ms by "error-passive"
   (17:15:10) and "Bus off" (17:15:40). Whether TX itself is healthy on this board has NEVER been proven (v2 log:
   one transmit, no error but no confirmed reply either).
Changed files vs v3: custom_components/trane_zone/trane_json.h, config/stamplc-base.yaml, hosttest/test.cpp
(+ hosttest/esphome/core/log.h stub), README.md, template.diff. Board files and stamplc-zone.yaml are unchanged.
Host test now builds RX-style frames (3 payload bytes in the header, bit-7 finals, counter wrap, certificate blob,
gaps, interleaving) - passes.

## v5 (after the v4 South log 17:27-17:31 CST 12/8) - REPLACES v4, reflash South
v4 result: `CAN JSON Messages` = 0, `CAN JSON Dropped` = 0, `CAN Frames Ignored` = 878 -> 1760 -> 1951 and still
creeping (1968 in HA at 17:36); no "Last JSON" lines; all three zone climates Mode OFF; HVAC Action Reason "mode unknown".
Cause: v4 decided "this header starts a bulk blob" from the header's bytes 1-2 (> 1500). Those bytes are NOT a
usable length (we never saw raw frames; the only evidence is the outcome), so every message was skipped and its
frames were counted as "ignored". v4 also had two GetProfile transmits (17:28:14, 17:29:14); 72 ms after the second
the controller logged "Bus off" (cleared 1.1 s later). The same coincidence is in the v3 log (error-passive
17:15:10, Bus off 17:15:40) and v2 ("entered error-active" after its transmit).
Fixes:
1. `trane_json.h`: the header's bytes 1-2 are no longer interpreted at all. Framing is exactly the original
   (working) YAML rule: 0xC? = header (payload bytes 5-7), bit 7 set = final frame, anything else = middle frame.
   A bulk blob (certificate) is recognised only by the ASSEMBLED size: if the buffer passes 1500 bytes the message
   is ignored until the next header (normal messages seen so far are <= ~700 bytes). Ignored = bulk blobs +
   stray frames that arrived without a header.
2. `stamplc-base.yaml`: `can_tx_enabled` now defaults to "false" (listen-only). Set it to "true" in the board file
   only for the deliberate write test.
Changed files vs v4: custom_components/trane_zone/trane_json.h, config/stamplc-base.yaml, hosttest/test.cpp,
README.md, template.diff. Board files and stamplc-zone.yaml unchanged.

## v6 (after the v5 South log 17:50-17:54 CST 12/8) - REPLACES v5
What the v5 log actually shows: the v5 reassembler DID work - 6 messages completed, 0 dropped, all valid JSON
(`{"ZoneStatus":{"Update":{"1":{"H":"72.00"}}}}`, `{"SystemOpStatus":{"Update":{"E":"44.00"}}}` ...). But with
`can_tx_enabled: "false"` no GetProfile was sent, and the SC360 only sent change updates (6 messages in 3 min), never
the full state (zones, setpoints, mode, names). Evidence that the full state is a reply to GetProfile:
* v4: "CAN Frames Ignored" grew 878 / 882 / 191 / 0 per minute; GetProfile went out at boot, 17:28:14, 17:29:14
  (Bus off), then no more - one ~880-frame burst per transmit, nothing without one.
* v3: bursts started ~20-25 s after each transmit (boot ~17:14:11 -> 17:14:31; 17:14:40 -> 17:15:05; 17:15:10 -> 17:15:32).
* v5: no transmit -> no burst for 3+ minutes.
v2 vs v5 code diff: the 0x649/0x641 dispatch lambdas, zone-key mapping and JSON helpers are byte-identical; the
differences were the reassembler (v3-v5 rewrites), the transmit gate (v4/v5) and the zone-action default (v3).
v6:
1. `trane_json.h` = the v2 reassembler, unchanged in behaviour (keeps the prefix byte, 1536-byte cap, v2 drop
   counting). Added only observation: an ignored-orphan-frame counter, partial()/in_progress()/looks_sensitive().
   The discard warning no longer prints certificate/secret-looking text.
2. `stamplc-base.yaml`: `can_tx_enabled` stays "false" (writes blocked). NEW `can_request_state` (default "false")
   allows ONLY the GetProfile read request (boot + max 3 retries, 60 s apart, only while values are unknown).
   **Without `can_request_state: "true"` mode/setpoints/zone names will stay unknown until they change.**
3. Diagnostic `can_raw_log: "true"`: tag `trane_raw` at INFO - first 200 raw 0x649 frames, then every header /
   final / orphan frame (up to 3000 lines), then 1/s; plus one line per completed message (length, first byte,
   first 60 chars). Certificate/secret-like content is never printed.
4. Host test uses the 24 real messages from the v2/v5 logs (frame layout around them still assumed).
Known, NOT changed (dispatch, same in the original YAML): `SystemOpStatus.E` is published as "SC360 Outdoor Temp"
when it has a decimal point, but in the v5 log E (44.00/45.00) flips in step with the 0x490 humidity byte (0x2C/0x2D)
6 times out of 6 - it looks like humidity, not outdoor temperature.
Changed files vs v5: custom_components/trane_zone/trane_json.h, config/stamplc-base.yaml, hosttest/test.cpp,
hosttest/real_msgs.h (new), README.md, template.diff.

## v7 (after the v6 South log 18:30-18:33 CST 12/8)
Findings from the trane_raw frames (first real raw frames we have):
* Real header = `C2 0A 30 00 <len LE> 00 00`. Bytes 1-2 are ALWAYS 0A 30 (not a length). Bytes 4-5 = declared length
  (LE): equals the assembled length for messages that start with a prefix byte, assembled length + 1 otherwise.
  Byte 5 of the payload area is where the 0x01/0x02/0x07 prefix byte sits.
  (v8 correction: that "prefix byte" is just the HIGH byte of the declared length - 0x01 for 256-511 bytes, 0x02 for
  512-767, 0x07 for the 1935-byte certificate. The header carries no payload. Declared length is always JSON + NUL.)
* After each message there is ONE zero-filled end-of-message marker: `C1|C5|CD 00 00 00 00 00 00 00` or
  `D1|D5|D9 00 00 00 00 00 00 00`. v2-v6 treated the C? ones as headers (mask 0xF0) which left an empty message
  open, so the following D? marker was "Final frame without header" = most of CAN JSON Dropped.
* `C2 0A 30 00 3C 00 00 00` + `80 0A 30 00 00 00 04 05` (4 times at 18:31:17-19) is a header-only exchange with no
  JSON; v2-v6 counted it as a completed (empty) message.
v7 changes (all small, listen-side only):
1. trane_json.h: only byte0 == 0xC2 starts a message; a final frame with no message in progress is counted as
   ignored (end marker); a completed message with an empty buffer is counted separately (empty_count) and not
   delivered; a discarded blob that looks like a certificate (>1536 bytes) is ignored, not dropped.
2. Zone action (stamplc-zone.yaml): per-zone action is DERIVED (no per-zone calling field exists in the JSON;
   Nexia mirrors the system for all zones). System heating AND zone temp <= heat setpoint + 0.5 F -> heating;
   back to idle at >= setpoint + 1.0 F (mirror for cooling). zone_action_mode: "system" restores v3-v6.
3. SystemOpStatus.E is no longer published as "SC360 Outdoor Temp" (it tracks humidity).
4. GetProfile retry now stops as soon as the mode is known (still capped at 3).
5. can_request_state default "true" (read request only; writes still blocked by can_tx_enabled "false");
   can_raw_log default "false"; raw logging added for 0x641.
Changed vs v6: custom_components/trane_zone/trane_json.h, config/stamplc-base.yaml, config/stamplc-zone.yaml,
hosttest/test.cpp, hosttest/real_frames.h (new), README.md, template.diff.

## v8 (after the v7 South log 11:02-11:07 CST 12/9) - REPLACES v7, reflash South (and North when happy)
Findings from the 0x641 raw frames (first complete frames from other nodes on 0x641):
* Every real message on BOTH 0x641 and 0x649 (60+ headers) uses: header `C2 0A 30 00 <declared LE16> 00 00` with
  declared = JSON length + 1 (NUL); middle frames `01..63` (wraps to 1) with 7 payload bytes; final frame
  `0x80 | ceil(declared/7)` carrying the remaining bytes incl. the NUL (bytes after the NUL are stale copies of the
  previous frame); then a zero-filled end marker whose byte 0 = `0xC1 + 4*(7 - bytes_in_final_frame)`
  (C1 D9 D5 D1 CD C9 C5) - this rule matched 47 of 47 markers in the log.
* Our pre-v8 TX used `C2 <len LE16> 00 00 00 00 00` (no 0A 30, declared length field left at 0, length without NUL),
  final byte `0x80|(remaining+1)` (the real value is the frame count), and no end marker. Differences: bytes 1-5 of the
  header, the final byte for every message > 7 bytes, and the missing marker.
* A node answers a header whose declared length is 0 as if the (empty) message were complete: the 0x21-header
  `{"Ack":"200"}` frames (3 frames on 0x641) are seen 7 ms after both of our sends - while our own continuation frames
  are still going out on the SAME CAN ID 0x641 with different data. Two transmitters with one ID and different data =
  bit errors for both and endless retransmits: ~32 failures at ~1.8 ms each = bus-off ~54 ms after the send, which is
  exactly what v4, v6 and v7 logged.
v8 changes:
1. `can_tx_framing: "native"` (default) sends exactly the real framing incl. end marker; `"legacy"` = v7 encoding.
   Encoder: `encode_json_frames()` in trane_json.h (host-tested, reproduces the three real UnitID messages from the
   v7 log byte for byte; `{"GetProfile":"SYSOP"}` = 6 frames: `C2 0A 30 00 17 00 00 00 / 01 7B 22 47 65 74 50 72 /
   02 6F 66 69 6C 65 22 3A / 03 22 53 59 53 4F 50 22 / 84 7D 00 00 00 00 00 00 / D5 00 00 00 00 00 00 00`).
2. `can_tx_quiet_ms: "150"`: the TX script waits (max 5 s) for no frame on 0x641/0x649 for 150 ms before sending, so we
   never overlap a node's ack. If the bus never goes quiet the send is skipped (the 60 s retry tries again).
3. Reassembler fixes: the header carries no payload (declared length = bytes 4-5); the final frame is read up to the NUL
   (old `(byte0&0x7F)-1` rule truncated short messages: live `Last JSON 641` = `{"GetProfile":"ODSETTING`, should be
   `...ODSETTINGS"}`); a final frame of a 66-frame message (0x80|66 = 0xC2) is no longer taken for a header (headers
   need 0A 30 in bytes 1-2). Messages > 255 bytes no longer start with a stray 0x01/0x02 byte.
4. Raw log (can_raw_log) now logs EVERY 0x641 frame (first 2500), every 0x649 and 0x641 frame in the 2 s after one of
   our sends, any 0x21/0x11 frame on 0x649, and our own TX frames as `TX native #n/N <hex>`.
Writes are still blocked (can_tx_enabled "false"); only the GetProfile read request is ever sent.
Changed vs v7: custom_components/trane_zone/trane_json.h, config/stamplc-base.yaml, hosttest/test.cpp,
hosttest/real_frames.h, README.md, template.diff.

## v8 result and v8.1 (after the v8 South log 11:31-11:36 CST 12/9)
Result: native framing works. The log has no warning/error lines (no Bus off, no error-passive), our GetProfile SYSOP
frames are byte-identical to the UX360's own SYSOP request (captured complete at 11:32:18.94), the SC360 answered with
SystemOpStatus 40 ms after our send (v7: nothing for ~25 s), and the mode became known immediately.
v8.1 changes (config/stamplc-base.yaml only; behaviour otherwise unchanged, writes still blocked):
1. Boot-time GetProfile now waits for the first received CAN frame (max 30 s) + 1 s instead of a fixed 3 s (the v8 log
   shows the boot request did not produce a mode; the first retry did).
2. `getprofile_retry_s: "20"` (was fixed 60 s) and `getprofile_max_retries: "4"`.
3. New diagnostic text sensor "CAN Last TX" ("up 58s: native 6 frames queued ok" / "SKIPPED (bus not quiet)"), so the
   boot-time send is visible in HA even though the API log connects later.
4. hosttest: the encoder is compared byte for byte with five complete real UX360 requests (THERMOSETTINGS,
   TECHAPPSETTINGS, WEATHERDATA, SYSOP, ODSETTINGS) from the v8 log.

## v8.1 result and v8.2 (after the v8.1 South log 11:44:57-11:47:44 CST 12/9)
v8.1: two sends (11:45:10 "up 23s", 11:45:30 "up 43s"), both native 6 frames, no skip, no Bus off, Dropped 0.
The first send got no ack and no reply; the thermostat's own boot burst (0x641 UnitID, 0x649 certificate) started at
11:45:16.7, i.e. AFTER our send. The second send got an ack +31 ms and SystemOpStatus +117 ms; mode known at
11:45:30.7. Retries stopped after that. => the boot-time request was sent before the thermostat was up.
v8.2 (on_boot only): the boot request now waits for the first RECEIVED frame on 0x641 or 0x649 (g_first_json_rx_ms,
new in trane_json.h) then boot_quiet_s ("8") more; give up waiting after boot_wait_max_s ("60"). "CAN Last TX" now also
shows when the first 641/649 frame was received ("...; first 641/649 rx: up Ns").
Expected: boot send around 8 s after the thermostat's first 641/649 frame (which is before our second send time), so
mode known within ~40 s of power-up (v8.1: mode known at up 43 s).
Changed vs v8.1: config/stamplc-base.yaml, custom_components/trane_zone/trane_json.h, README.md, template.diff.

## v8.2 result and v8.3 (after the v8.2 South log 12:00:33-12:03:19 CST 12/9)
v8.2 FAILED its boot-timing goal: boot send at 12:00:48.5 = up 24 s, CAN Last TX "up 24s: native 6 frames queued ok;
first 641/649 rx: none" - i.e. the boot-time wait_until (+ delay 8 s) did not hold the send. First received 641 frame at
12:00:49.875 (up 25 s). Second send 12:00:57.9 (up 34 s), ack +25 ms, SystemOpStatus +86 ms, mode known at 12:00:58.1.
Same pattern as v8.1 (boot send up 23 s). No Bus off / errors / reboots, Dropped 0.
v8.3: boot request no longer uses wait_until/delay in on_boot. on_boot only sets g_boot_req_pending; a 1 s interval
sends the request when the first received 0x641/0x649 frame is boot_quiet_s ("8") old, or at boot_wait_max_s ("60") of
uptime. Logic = boot_req_step() in trane_json.h, host-tested (not pending, nothing received, 8 s after first rx, wrap).
Changed vs v8.2: config/stamplc-base.yaml, custom_components/trane_zone/trane_json.h, hosttest/test.cpp, README.md, template.diff.

## v8.3 result and v8.4 (after the v8.3 South log 12:11:31-12:14:44 CST 12/9)
v8.3 FAILED again: first send 12:11:42.25 = up 21 s, CAN Last TX "up 21s: ...; first 641/649 rx: none"; first received 641
frame 12:11:46.11 (up 25 s). Second send 12:11:54.4 (up 34 s): ack +33 ms, SystemOpStatus +40 ms, mode known 12:11:54.67.
Same too-early first send as v8.1 (up 23 s) and v8.2 (up 24 s): the 20 s GetProfile RETRY interval (PollingComponent, setup
priority 600, starts its 20 s timer about 1-2 s after power-up, before Wi-Fi) sends at up ~20-21 s, BEFORE any 641/649 frame.
=> v8.1-v8.3 boot-timing code never controlled the first send; the retry interval did.
v8.4:
1. The retry interval only sends after the boot request has been sent (g_boot_req_sent), so it cannot fire first.
2. on_boot removed; the 1 s boot-request interval needs no flag from on_boot (flag renamed g_boot_req_sent, "already sent").
3. CAN Last TX now also shows "calls N, skipped N, blocked N" (messages passed to the TX encoder, quiet-bus skips, TX-gate blocks)
   to see every send attempt, including ones that never logged "Sent".
Changed vs v8.3: config/stamplc-base.yaml, custom_components/trane_zone/trane_json.h, hosttest/test.cpp, README.md, template.diff.

## v8.4 bw20 (after the South log 12:47-12:49 CST 12/9, boot_wait_max_s "20")
Default of boot_wait_max_s in stamplc-base.yaml changed 60 -> 20. With "20" the first send is at up 20 s (calls 1),
the UX360 boot burst (UnitID on 0x641) began 9.3 s later at up 29.3 s, and a later send at up 42 s got an ack and
SystemOpStatus -> mode known at 12:47:51.3 (up 42 s). The double-send recurs (second send 2.0 s after the first;
v8.4: 1.2 s). Likely cause: the 20 s retry interval is phase-shifted by its random 0-5 s start offset and by setup
order, so it can fire shortly after the boot request. Harmless (a doubled read request, no bus errors).

## North v12.02 result (first North flash, v8.4 base, log 13:50:20-13:54:23 CST 12/9)
Setup: stamplcnorth.yaml on the v8.4 base, can_raw_log "true", boot_wait_max_s "20", can_tx_enabled "false".
North UX360 = firmware 12.02, zones North (1) + Bedrooms (2). South stays on 09.04 (Trane: v12 is a slow rollout).
No code change was made for this log; the zip is unchanged.

Framing is identical to South 09.04. All 3 received 0x649 messages use header "C2 0A 30 00 <LE16 declared> 00 00"
(declared = JSON length + NUL: 40/39, 46/45, 44/43), middle frames 01..06, final 0x86 (5 bytes before NUL -> end
marker C9) and 0x87 (4 bytes -> CD, D5), end marker = C1 + 4*(7 - bytes in final). The Ack on 0x641 is byte-identical
("21 0A 30 00 0E", then {"Ack":"200"}). Only 0x641/0x649 JSON IDs seen (plus the binary IDs 0x380, 0x490 etc.).
No new or renamed JSON message types/fields: SystemOpStatus D, SystemOpStatus E, ZoneStatus.1.H, all as on South.

Our GetProfile: 5 native sends (up 20, 22, 42, 62, 82 s; calls 1-5, skipped 0, blocked 0; double-send 2.25 s after the
first send, same as South). The first send (up 20 s) got no Ack; sends 2-5 were each Acked on 0x641 within ~30-50 ms,
so v12 accepts our framing. But no SystemOpStatus/state reply and no full-state burst followed, and the North UX360
sent no UnitID announcements or GetProfile requests of its own on 0x641 (South 09.04 sent UnitID on 0x641 at the start
of every boot burst). Only 3 small change updates arrived: 13:51:11 SystemOpStatus.D=6, 13:51:20 ZoneStatus.1.H=72.00,
13:52:46 SystemOpStatus.E=44.00. Counters: Messages 3, Dropped 0, Ignored 28 (end markers + 0x641 Ack pieces). No
bus-off, no warnings/errors, no reassembly errors, no truncation.

Zones: North zone temp 72.0 F (0x490 + JSON), humidity 43 -> 44 % (0x490 byte 4; 0x2B, 0x2C), demand 6 %. Entities
filled 13:51:20 (up ~71 s). Bedrooms (zone 2) never got a temperature; both climate cards show Mode OFF / IDLE / FAN ON /
HOME because no SystemOpStatus.B mode code ever arrived (mode_known false, so the climate keeps its default OFF).
Setpoints, System Mode, ZoneSettings, presets, alarms, Unit model/serial/firmware, Bedrooms temp: unknown.
Binary-frame sensors (outdoor 58 F, supply, heat exchanger, duct, refrigerant) update normally from 13:50:21.

Open question: is the missing burst a v12 behaviour change (the full state may now need a different request, e.g.
one of the GetProfile profiles the SC360 itself sends: ZONESTATE, ODSTATE, ODSETTINGS, TECHAPPSETTINGS,
NOTIFICATIONDATA, THERMOSETTINGS) or did the North thermostat simply not boot/rebroadcast during this 4 min log?
Next data to collect: a longer North log (10-15 min) with can_raw_log "true", ideally including a North UX360 power
cycle or a setting change on the thermostat, to see whether v12 ever sends a full state.

## North v12.02 setpoint log and v8.5 (log 14:05:14-14:15:22 CST 12/9, read-only, can_raw_log "true")
the owner changed setpoints on the North UX360 wall unit while the board only listened. Log: logs/north_setpoints.log
(the log starts at 14:05, not at boot). No TX at all (can_tx_enabled "false", GetProfile retries had run out).
0 warnings/errors, no bus-off, Dropped 0, every one of the 30 0x649 messages passed the frame-count check
(declared length, frame count 0x80|n and end marker all consistent). Framing on v12 is identical to South 09.04.

### Full state / entity fill
No full-state burst is inside this log. The board had already seen one before 14:05 (0x649 frame counter #1203 and
"CAN JSON Messages" 60 at 14:06:04, 273 certificate frames already suppressed, both climate cards already
Mode HEAT with setpoints and temperatures), but the log does not contain it, so its time and trigger are NOT
determinable here. The 13:50-13:54 North log (no state after 5 GetProfile requests) and this one (state known) differ,
so something between 13:54 and 14:05 produced the burst (a reflash/restart or thermostat reboot is the likely cause).
To pin it down, capture a North log from boot (esphome logs right after flashing) with can_raw_log "true".
Cards (as logged): North zone temp 72, heat 70->71 / cool 76, humidity 43 %, mode HEAT; Bedrooms temp 71, heat
72->73->74->76->73 / cool 76->77->79, humidity 43 %, mode HEAT, action HEATING from 14:13:52. Per-entity "unknown"
cannot be read from a log that started after the initial publish (entities only print when they change).

### UX360 -> SC360 setpoint write (the template for the future write test)
Direction 0x641 (the UX360 sends requests and the Ack for every 0x649 message on 0x641). Message type SpOverride/Put,
one zone object per message, zone key = zone number ("1" = North, "2" = Bedrooms), 80 characters, declared length 81,
14 frames (header, 11 counter frames 01..0B, final 0x8C, end marker 0xCD), frame spacing ~4 ms, whole message ~80 ms:
  {"SpOverride":{"Put":{"1":{"Csp":"76","Hsp":"70","HoldType":"1","Source":"1"}}}}
- Heat and cool setpoints are ALWAYS sent together (Csp then Hsp, strings, whole degrees F, no decimals).
- HoldType "1", Source "1" in every Put (our zone yaml currently sends Hsp first and HoldType "2"; that is the old
  code's value, not what the wall unit sends - decide before the write test; the South 09.04 logs show HoldType "1"
  together with HoldText "Holding Permanently" for values that Nexia set with Source "2").
- The UX360 enforces the 3 F deadband itself and raises Csp, it does not lower it again: Hsp 72/73 -> Csp 76,
  Hsp 74 -> Csp 77, Hsp 76 -> Csp 79, then back to Hsp 73 -> Csp stays 79.
- One Put per dial step after a short pause (72, 73, 74, 76, 73 were five separate Puts, 70 and 71 two).
- No explicit reply/Ack from the SC360 to the Put. Evidence it was accepted: the SC360 broadcasts on 0x649, 0.14-0.95 s
  after the Put end marker (typically ~0.4 s): ZoneStatus Update {"2":{"Hsp":"73"}} (plus "Csp" when it changed) and
  ~0.15 s later SpOverride Update {"2":{"Csp":"76","Hsp":"73","Source":"1","HoldType":"1"}} (field order Csp, Hsp,
  Source, HoldType). The UX360 Acks each of those on 0x641 (21 0A 30 00 0E / {"Ack":"200"}).
- Reference vectors: hosttest/real_frames.h (ux360_puts_v12(), 7 raw Puts exactly as logged). The host tests check
  that the reassembler returns the JSON, that encode_json_frames() reproduces all 14 frames byte for byte (final
  frame up to the NUL; the node leaves stale bytes after it), that the payload in UX360 field order equals the real
  one, and that the 0x649 answers rebuild/encode with the real headers and end markers.

### Bedrooms did not start at 73 (facts only)
Bedrooms temp was 71 for the whole window (no ZoneStatus.2.H update). Timeline: Hsp 72 at 14:12:04.7 -> SystemOpStatus.D
6 -> 20 (14:12:07), no stage; Hsp 73 at 14:12:13.2 -> no further message for 93 s; Hsp 74 (Csp 77) at 14:13:46.4 ->
D 36 at 14:13:47.9, SystemOpStatus.C "HP Stage 1" at 14:13:50.2 (3.6 s after the Put), then Hsp 76/Csp 79 Put at
14:13:50.5, IndoorStatus E "TA_INV_HI" + D "B", ZoneStatus {"1":{"E":"29","HcStatus":"C"},"2":{"HcStatus":"3",
"Csp":"79","Hsp":"76"}}, SystemOpStatus.A "A", OdStatus CompDemandPercent 52, compressor B 78 -> 52, blower 51 %,
North damper E 29 -> 25. Back to Hsp 73 at 14:13:57.8: heating continued, D 21. So: 2 F below setpoint (73) gave no
stage in 93 s; 3 F (74) and 5 F (76) did. The bus does not say whether this is a 3 F start threshold, a stage/lockout
delay that happened to expire at 14:13:47, or the HP minimum-off timer - not determinable from these messages.
HcStatus "3" (zone 2) appeared in the same message as Hsp 76, so the log cannot tell whether it is a cause or an effect.

### v12 vs 09.04
No differences in framing, IDs or message types. Same keys as South (SpOverride Update field order, ZoneStatus.N
Hsp/Csp/E/HcStatus, SystemOpStatus A-F, OdStatus, IndoorStatus). IndoorStatus.1.E is sometimes a string
("TA_INV_HI", with D "B") at the start of the heating call and numeric (blower %) right after - the "Supply Air Fault"
text keeps that string (it is probably a state label, not a persistent fault; left as is).

### v8.5 changes (parser only, writes still blocked)
- ZoneStatus.N.HcStatus is parsed per zone (new diagnostic text sensor "Zone N HC Status"). The old global "HC Status"
  takes the first HcStatus in the message, i.e. zone 1's, so it showed "C" while Bedrooms was "3".
- SystemOpStatus.A is published as diagnostic "System Op Status A".
- Host tests extended (UX360 Put vectors, encoder byte-for-byte, 0x649 answers).

## North boot log, zone OFF and v8.6 (logs/north_modeoff.log, 14:32:59-14:38:45 CST 12/9, v8.5 flashed, read-only, can_raw_log "true")
The log covers boot except the first ~11 s (first send "up 20s" = 14:33:08.4, so boot = about 14:32:48.4). v8.5 is
running: "Zone 1/2 HC Status" and "System Op Status A" exist and publish. 0 warnings/errors (only the flash_chip note),
no bus-off, Dropped 0, 641 frame counter contiguous (#1-#337), all 74 0x649 messages passed the frame-count check.

### Boot timeline (up = seconds since boot)
- up 20.0 / 21.5 our two GetProfile SYSOP sends: no Ack, no reply (nothing at all on the bus yet).
- up 24.6-26.7 four header-only exchanges on 0x649 (C2 0A 30 00 2D ... / 80 0A 30 00 00 00 04 05, 0.53 s apart).
- up 31.5 the UX360 boots: three UnitID messages on 0x641 (model, serial, build 12.02). Unit Model/Serial/Firmware fill.
- up 31.9 (0.2 s later) the SC360 full-state burst starts (certificate blob first, then IndoorSettings ... ZoningInfo,
  DemandResponse, ZoneStatus E/HcStatus), last message up 37.9. North zone temp 72 F already showed at up 29.4 (0x490).
- up 41.4 our 3rd GetProfile SYSOP: lone end-marker frame + Ack {"Ack":"200"} on 0x641 40 ms after the send, and
  the SystemOpStatus reply (A "A", B "A", C "HP Stage 1", D "31", E "42.00", F "TA_INV_HI") starts 85 ms after the
  send began. System Mode "heat" and both climate cards = HEAT at 14:33:30-31 (up 42-43 s).
- up 87 the UX360 itself sends 9 GetProfile requests (THERMOSETTINGS ... ODSETTINGS incl. SYSOP); the SC360 answers
  HiSettings/OutdoorSettings/WeatherData/OdStatus etc., but no SystemOpStatus.
Conclusion: the burst is triggered by the thermostat boot (UnitID), not by our requests (our two earlier sends were
10 s before it and unanswered). Our GetProfile is still what delivers the system mode: SystemOpStatus.B is not part
of the burst, so mode_known only becomes true at the first Acked retry (up 41 s here; with boot_wait_max_s 20 the
first two sends are early and silent).

### OFF at the wall unit is per ZONE, not the system mode
UX360 -> SC360 on 0x641 (9 frames, 14:37:46.965-47.030, declared 48, final 0x87, end marker C5):
  {"ZoneSettings":{"Put":{"1":{"ZoneMode":"0"}}}}
- Message type ZoneSettings/Put, zone key "1" = North, field ZoneMode. "0" = zone off; the burst shows "2" for the two
  configured zones (and "0" for the unused zones 3-6), so "2" = on/following the system. Nothing else is sent with it
  (no setpoints). SystemOpStatus.B (system mode, codes A heat / B cool / C off) did NOT change.
- SC360 answers 0.43 s after the end marker: ZoneSettings Update {"1":{"ZoneMode":"0"}} (HDR C2 0A 30 00 33, final 0x88,
  marker D5), then ZoneStatus.1 HoldText "" (47.8), HcStatus "1" (48.4), SystemOpStatus.D 2 (48.5), IndoorStatus.1.D
  "A" (49.5), HcStatus "C" (49.6), SystemOpStatus.C "--" (49.7 = stage ended), OdStatus CompDemandPercent 0 (50.8),
  HcStatus zone 1 "4" / zone 2 "4" (51.6 / 53.4), compressor B 0 (52.7), blower E 0 (53.7), HcStatus "1" (53.8),
  SystemOpStatus.A "D" (53.9), D 0 (14:38:05.7).
- HA before v8.6: both cards stayed HEAT (North card HEAT/FAN/IDLE), i.e. the OFF did not reach the entity. Gap: the
  parser published ZoneMode only to the global "Zone Mode" text sensor (first zone found) and the climate used only the
  system mode. Fixed in v8.6: ZoneSettings.N.ZoneMode is parsed per zone (ZoneData.zone_mode), the zone's card shows OFF
  when its ZoneMode is "0" and follows the system mode otherwise, new diagnostic "Zone N Mode Code", legacy "Zone Mode" =
  zone 1. Host-tested on the real messages (the climate wiring itself is only compile-tested).
- Reference vectors: hosttest/real_frames.h ux360_puts_v12_modeoff() (Bedrooms Put and the OFF Put, raw frames). Tests:
  reassembly, byte-for-byte encoder match, the 0x649 answer headers/markers, the ZoneMode parser.
- Our current write code differs (NOT changed): zone yaml set_mode_action sends {"SystemMode":{"Put":{"B":"A|B|C"}}} (from
  the original code; never seen on this bus) for ANY card, and the same for all zones; the wall unit sends
  {"ZoneSettings":{"Put":{"<zone>":{"ZoneMode":"0"}}}} for a zone OFF. Not yet observed: the UX360's message for the
  system mode (heat/cool/off) and the Put that turns a zone back on (expected ZoneMode "2", unverified).

### Bedrooms to 71 (14:35:49.975) and what stopped
Same SpOverride Put template: {"SpOverride":{"Put":{"2":{"Csp":"79","Hsp":"71","HoldType":"1","Source":"1"}}}}
(14 frames, Csp stays 79). SC360: ZoneStatus Update {"2":{"Hsp":"71"}} at +0.5 s, SpOverride Update {"2":{"Hsp":"71"}} at
+0.1 s, ZoneStatus.2.H 71.00 (temp 72 -> 71) at 14:35:51.5. Heating did NOT stop: system demand D 41 -> 12 (14:35:52.6)
-> 7 (14:37:00), HP Stage 1 and the compressor (OdStatus B 52/51) ran until the North OFF; stage "--" at 14:37:49.7,
compressor 0 at 14:37:52.8. Zone dampers (ZoneStatus.N.E): North 25 -> 82-100 at 14:35:52-14:36:12 while Bedrooms 100 ->
68-77 -> 100 at 14:37:43. Bedrooms (temp 71 = setpoint 71) was already satisfied, North was HcStatus "3" (calling) from
14:34:05 to 14:37:49, so the bus shows the call ending 2.7 s after the North OFF but not which zone kept it alive.
Per-zone indicators exist after all: in the burst ZoneStatus.2 had F "A", G "89", HcStatus "3" (heating) while zone 1 had
F "B", G "", HcStatus "1" (idle) - the v7 note "F is B for every zone, G always empty" only held for South's idle
snapshots. Meaning (observed only): HcStatus 0 unused, 1 idle/holding, 3 heating call, C and 4 transition values
(C at call start/end, 4 during blower run-on). The derived card action was not changed.

### v8.6 changes
Parser/entities only (writes still blocked, can_tx_enabled "false"): per-zone ZoneMode -> card mode, "Zone N Mode Code".
Both boards compile; host tests pass.

## v8.7: Bedrooms card OFF after reboot (North v8.6 log, 15:08:18-15:12:00 CST 12/9, read-only)
Symptom: North card OFF (correct, North zone is ZoneMode 0), Bedrooms card also OFF although Bedrooms is heating
(Nexia climate.bedrooms = heat). HA: both grand_north cards off since the board start 15:08:18; "Zone 1/2 Mode Code",
setpoints, System Mode unknown.

What the log contains: boot (~15:08:09, "safe mode successful" 15:09:08). Our 5 GetProfile SYSOP sends (up 20, 22, 42, 62,
82 s) were ALL Acked on 0x641 within ~30 ms but NONE got a SystemOpStatus reply. Only two 0x649 messages in 3.5 min:
15:08:58 ScheduleSettings Update WeeklySchEnable "0" (previous logs: "1") and 15:08:58 ZoneStatus.2 HoldText "".
No burst, no UnitID, no ZoneSettings, no SystemOpStatus. Dropped 0, 0 warnings/errors, no bus-off.
So the system mode reply did NOT arrive after this boot.

Cause: not a zone-index or parsing error. The v8.6 rule itself is right, but the board only knows a zone's ZoneMode and the
system mode from messages received since ITS OWN boot. After a board reboot with no full-state burst and no SystemOpStatus
reply, both are unknown; the climate cards start in OFF and are only updated when the system mode is known, so both show
OFF. The zone-mode parse and the mode rule were checked: nothing writes zone 1's mode into zone 2.

Changes (v8.7):
- resolve_zone_mode() (trane_json.h): a zone is OFF only if its OWN ZoneMode is explicitly 0; any other value and "not seen
  yet" (-1) follow the system mode; if neither is known the result is "unknown" and the card is left as it is.
  The zone interval uses it (an explicit zone OFF is now also applied when the system mode is unknown, which v8.6 skipped).
- ZoneSettings is also parsed from 0x641 (the wall unit's own Put), so a zone OFF/on from the wall unit is followed even if
  the SC360's 0x649 echo is missed.
- Empty/non-numeric ZoneMode = not reported (-1), follows the system mode.
- Host test: the exact two-message sequence of this log; it proves that this log carries no mode information (both unknown),
  and that with the earlier state (zone 1 "0", zone 2 "2", system HEAT) zone 1 = OFF and zone 2 = HEAT; plus the rule cases.
- Limitation: a climate entity cannot show "unknown" for its mode, so until the SC360 sends SystemOpStatus or ZoneSettings
  the cards still display OFF. The real fix for this situation is getting the state: the SC360 answered GetProfile with an
  Ack but no data here, whereas after the thermostat boot (previous log) the burst and SystemOpStatus arrived. Not changed.

## v8.8: last-known state kept in flash + fallback GetProfile requests (after the North v8.6 no-data boot, read-only)
Problem: after a StampPLC reboot the SC360 often sends nothing (2 of 3 North boots: no burst, our SYSOP GetProfile Acked but
unanswered), so the cards showed OFF / no setpoints. `can_tx_enabled` stays "false"; nothing here writes a setting.

### 1. Persist the last-known state (substitution `state_persist`, default "true")
- Saved in flash (one ESPHome preferences record, about 44 bytes): system mode (SystemOpStatus.B as heat/cool/off),
  per-zone ZoneMode (0 = zone off, 2 = on), per-zone Hsp/Csp (whole degrees F).
- Boot: `esphome: on_boot` only READS flash and seeds `g_zone[]` / `g_pr` (restored mode becomes the "last-known" system mode).
  The zone cards show the restored mode and setpoints within ~2 s, before any CAN frame arrives. The restored values are
  never treated as live: the SYSOP retries and the fallback requests still run, and `State Source` says "restored".
- Live bus data always overrides: a field that has a live value is never touched by a seed, and the parsers overwrite seeded
  values (host-tested both orders). Unknown fields never overwrite stored ones.
- Flash wear: writes only when mode/zone modes/setpoints differ from what is stored; the change must be stable for
  `state_save_settle_s` (default 20 s, so the whole boot burst is ONE write) and writes are at least `state_save_min_s`
  (default 300 s) apart, i.e. at most 12 writes/hour even if the wall unit keeps changing setpoints; a flap that returns to
  the stored value writes nothing. ESPHome's preferences layer additionally flushes to NVS at most every 60 s, so a change
  made in the last ~minute before a power cut is lost (harmless: the next live message corrects it).
- If the bus goes silent the last value stays as "last known" (not live); live data replaces it when the bus returns.
- Diagnostic text sensor **State Source** (SC360 device, diagnostic). Examples:
  `restored (saved 28 min ago); no live update since boot (up 85 s); mode restored; zone modes live 0 restored 2; setpoints live 0 restored 2`
  and `live (last live update <1 min ago); mode live; zone modes live 2 restored 0; setpoints live 2 restored 0`
  (ages are coarse minutes so the text rarely changes; "save time unknown" = clock not valid yet).
- Restored/live split: "live" means a message arrived on the bus since this boot; a value that came from flash only counts as restored.

### 2. Fallback GetProfile requests (substitution `fallback_requests`, default "true")
- Runs on a 1 s tick. Conditions: the boot SYSOP request was sent, CAN traffic is arriving, and the state is still missing
  (no live SystemOpStatus.B, or no live ZoneMode for zone 1). It then waits `fallback_after_s` (30 s) after the boot SYSOP
  request (about up 50 s) and sends `{"GetProfile":"<NAME>"}` for the next entry of `fallback_profiles`
  ("ZONESTATE,THERMOSETTINGS,INDOORSTATE,ODSTATE" - all four are among the nine profiles the UX360 itself requests at
  boot), one every `fallback_gap_s` (15 s), at most `fallback_max_requests` (4) per boot, and stops the moment the state arrives.
  The other UX360 boot profiles (TECHAPPSETTINGS, WEATHERDATA, NOTIFICATIONDATA, ODSETTINGS) are not about zone state; add them
  to `fallback_profiles` if you want them. Names are validated (A-Z, 0-9, _ only).
- Goes through `can_transmit_json` like SYSOP: payloads that start with `{"GetProfile"` pass the TX gate when
  `can_request_state` is "true" even with `can_tx_enabled` "false"; the script waits for a quiet bus (`can_tx_quiet_ms`), and
  skips (logs) if it never goes quiet. Same byte format as the UX360 (encoder verified byte-for-byte against its real frames
  for THERMOSETTINGS, TECHAPPSETTINGS, WEATHERDATA, SYSOP, ODSETTINGS; the other names use the identical rule).
- Logging (tag `trane_fb`): `No SystemOpStatus/ZoneMode NN s after our boot SYSOP request: fallback request 1/4 ZONESTATE`, then 3 s
  later `Fallback GetProfile ZONESTATE: ANSWERED|NO REPLY (n new 0x649 message(s) within 3 s); state still missing: yes|no`.
  Text sensor **Fallback Requests** (diagnostic) keeps `sent 2/4 - ZONESTATE: no reply, THERMOSETTINGS: answered`.
  "Answered" = any 0x649 message arrived within 3 s (not necessarily the requested profile).
- Caveat: which profile makes the SC360 emit ZoneSettings / SystemOpStatus is not verified. In the 14:34 North boot the UX360's
  own nine requests were answered with HiSettings, OutdoorSettings, DateSettings, SensorSettings, TechAppAccess, WeatherData,
  Notifications, OdStatus ... but no ZoneStatus/ZoneSettings, so ZONESTATE may well return nothing; the log will show.

### Other changes
- The SYSOP retry interval (20 s, max 4) now stops on a LIVE mode (`g_pr.sys_mode_live`), not on `mode_known` (which is true
  for a restored mode).
- `parse_zone_settings()` (trane_json.h) is the single ZoneSettings parser for 0x649 and 0x641; it records liveness.
- Host test (hosttest/test.cpp): seeding + invalid records, live-over-restored priority in both orders, SaveGate (settle,
  min interval, coalescing, no write when unchanged, flap), State Source text, the no-data boot parsed from the real
  `logs/north_v8_6.log` (zone 1 OFF, zone 2 HEAT, system HEAT, nothing live, state missing -> fallback due), fallback schedule
  (first at +30 s, then every 15 s, 4 max, list/cap limits, stops when state arrives, silent bus, millis() wrap).
  `esphome config` + `esphome compile` pass for both boards (North/South, RAM 35 %, flash 28 %).

### New substitutions (defaults)
`state_persist "true"`, `state_save_settle_s "20"`, `state_save_min_s "300"`, `fallback_requests "true"`, `fallback_after_s "30"`,
`fallback_gap_s "15"`, `fallback_max_requests "4"`, `fallback_profiles "ZONESTATE,THERMOSETTINGS,INDOORSTATE,ODSTATE"`.
Unchanged: `can_tx_enabled "false"` (verified in both board configs), write code untouched.

### What to look for after flashing North
1. First boot of v8.8: `No valid saved state in flash` (nothing to restore yet). After the SC360 gives mode/zone data (or after you
   touch a setpoint), `Saved state to flash: ...` appears ~20 s later, once.
2. Next reboot: `Restored last-known state from flash: ...` right at boot; the cards show the saved mode/setpoints at once;
   `State Source` = `restored (...)`, then flips to `live (...)` when the bus delivers.
3. On a no-data boot: SYSOP at up ~20 s (acked), then `trane_fb` lines at up ~50, 65, 80, 95 s with ANSWERED / NO REPLY, and
   `Fallback Requests` text. On a healthy boot (burst + SYSOP reply) there should be NO fallback lines.
4. Health: `CAN JSON Dropped` 0, no bus-off / error-passive, `CAN Last TX` showing the GetProfile sends only.

Changed vs v8.7: config/stamplc-base.yaml, config/stamplc-zone.yaml, custom_components/trane_zone/trane_json.h,
custom_components/trane_zone/trane_zone_climate.h, hosttest/test.cpp, README.md, template.diff.

## v8.9: zone turned ON while the system mode is unknown (North v8.8 first-boot log, logs/north_v8_8.log, 15:32:57-15:38:27 CST 12/9, read-only)
What the log shows (v8.8 first boot, nothing in flash yet):
- 15:32:57 boot. No UnitID, no burst, no SystemOpStatus; the SC360 sent NO 0x649 message at all until 15:36:24 (3.5 min).
- Our requests (can_tx_enabled "false", GetProfile only): SYSOP at up 21, 22, 42, 62, 82 s, fallback ZONESTATE (up 51 s), THERMOSETTINGS
  (66 s), INDOORSTATE (81 s), ODSTATE (96 s) = 9 frames sent, 0 skipped, 0 blocked. Only 3 of the 9 got the usual 0x641
  `{"Ack":"200"}` (SYSOP #1, SYSOP #3, ZONESTATE); no 0x649 reply to any of them: all four fallback requests = NO REPLY.
- 15:36:23.7 the wall unit's zone-on Put on 0x641, 15:36:24.4 the SC360's echo on 0x649, 15:36:24.43 Ack on 0x641. Both were parsed
  correctly (Zone 1 Mode Code "2", State Source "zone modes live 1"). Dropped 0, no warnings/errors, no bus-off, wifi connected.
- First-boot save: v8.8 wrote an all-unknown record at 15:33:09 (bug, fixed); the real save came at 15:38:09 (zone 1 mode 2).
Why the cards stayed OFF: zone 1's own ZoneMode was live "2", but the system mode was unknown (no restored value on a first boot, no
SYSOP reply). resolve_zone_mode() returns "unknown" for that and the zone package then leaves the card at its startup OFF. Design
flaw of v8.7/v8.8, not a parse problem. Bedrooms (zone 2): its ZoneMode was never reported, so nothing is known about it.

Changes (v8.9):
- Inferred system mode: when no live / restored / last-known system mode exists, `infer_system_mode()` picks one from evidence:
  (1) SystemOpStatus.C stage text containing "Cool" -> COOL; (2) any zone HcStatus "3" -> HEAT; (3) outdoor air temperature
  below `infer_heat_below_f` (65) -> HEAT, otherwise COOL; (4) nothing -> unknown. It is used ONLY for a zone whose own ZoneMode is
  explicitly on (> 0); a zone with an unknown ZoneMode is never switched on by inference; an explicit own "0" is always OFF.
  The real mode (live, restored from flash, or last known) always wins; the first SystemOpStatus.B replaces the inference.
  Inferred modes are not saved to flash and do not count as live, so SYSOP retries and fallback requests keep running.
  State Source then reads e.g. `mode INFERRED (outdoor air 60 F < 65 F); zone modes live 1 restored 0; ...`; ESPHome log:
  `System mode unknown: inferring HEAT from ...`. In the 15:36 case: outdoor air 59.9 F -> North card = HEAT.
  Substitutions: `infer_system_mode "true"` (set "false" for the old v8.8 behaviour), `infer_heat_below_f "65"`.
  Limitation: the outdoor-temperature rule is a heuristic (65 F split); in shoulder seasons it can guess wrong until the real mode arrives.
- No more all-unknown flash record (`state_has_data`): nothing is written until at least one value is known.
- Test vectors: hosttest/real_zone_on.h = the real zone-ON frames (0x641 Put `{"ZoneSettings":{"Put":{"1":{"ZoneMode":"2"}}}}`, 0x649
  Update echo, Ack `{"Ack":"200"}`), completing the zone template with the zone-OFF messages ("0" = off, "2" = on). Host tests:
  reassembly + encoder byte match, parsing, v8.8 failure reproduced then fixed, evidence order, explicit OFF/unknown zones, real
  mode wins, inference not saved/not live, State Source text, no blank save, restore-then-infer. All pass; both boards compile.
- Not changed: write code, can_tx_enabled "false", fallback requests (still default on).

Trane cloud (facts from HA, 12/9): HA's Nexia coordinator logged `503 Service Temporarily Unavailable` from tranehome.com at
07:01:29, 08:37:50, 15:02:23 and 15:34:24 CST. All Nexia entities (every zone, North and South) have been unavailable since
15:34:24. Three of the four errors happened before/without any transmit from this board (the North board first ran at 13:50 and
only sends GetProfile reads). Nothing on the CAN bus indicates cloud state (the SC360 sent no notification/connectivity message in this log).

## v8.10: setpoints from the UX360's own SpOverride Put, restored setpoints, UnitID replay groundwork (read-only, can_tx_enabled "false")
Symptom (North v8.9): the North card shows the inferred HEAT with no setpoint, so HA draws a full orange arc without a handle.

### 1. Setpoints from 0x641
- The 0x641 handler already parsed the UX360's `{"SpOverride":{"Put":{"<zone>":{"Csp","Hsp",...}}}}` since earlier versions (same range checks
  30 < v < 100, marks live). v8.10 moves that code into one shared, host-tested function `parse_zone_setpoints()` (trane_json.h) used by the
  0x641 handler and the 0x649 SpOverride branch, so both behave identically. Host test: all seven real 0x641 Put vectors in hosttest/real_frames.h
  reassemble and give zone 1 Hsp 71 / Csp 76 and zone 2 Hsp 73 / Csp 79; a Put for one zone never touches another; a Put with only Hsp keeps Csp.
- So the missing setpoint is not a parsing gap: the SC360 sent no burst, and the UX360 only sends SpOverride when someone changes a setpoint.
  After a board reboot with no burst there is simply no setpoint on the bus until the next setpoint change (or until flash has one).

### 2. Restored / saved setpoints
- Fixed a v8.8 flaw in the zone package: `show_restored` required `live_update_ms == 0`, so a live ZoneMode (e.g. the zone-on) switched it off and
  restored setpoints were never applied to the card while the bus had no JSON. Now `show_restored = !ok && restored` (live values overwrite restored
  ones in g_zone, so this cannot hide live data).
- Setpoint-only save (system mode unknown): `state_has_data()` counts setpoints, so such a record is saved and restored. Host tests cover the
  restore of a setpoint-only record, no rewrite when unchanged, and a live Put overriding a restored setpoint.
- The card targets come from `card_setpoints()`: the zone's own Hsp/Csp (live or restored) when both are known, otherwise NAN/NAN.

### 3. Unset target rendering
- ESPHome's climate component already drops NAN targets before sending the state to HA, so the target is really "unset"; the full orange arc is how
  HA's thermostat card draws heat mode with no target. No cleaner standard ESPHome option was found. Nothing is faked; left as is.
  The setpoints will appear once the SC360 sends a burst, or once a wall-unit setpoint change is seen, or from flash after one good session.

### 4. UnitID replay experiment (prepared, NOT enabled)
- Substitutions: `unitid_replay "false"` (default), `unitid_replay_after_s "45"`.
- When "true" and this is the North board (`zone_label` "North"; on any other board it logs a warning and never sends): if by 45 s after boot the
  SC360 has sent no 0x649 message and no UnitID was received on 0x641, replay ONCE the three UnitID messages the North UX360 sent at its boot
  (logs/north_modeoff.log 14:33:19.866-20.097 CST; model, serial, build 12.02). The 26 frames are stored raw in `NORTH_UNITID_REPLAY`
  (trane_json.h) and were checked byte for byte against the log, including the stale bytes after the NUL. They are sent raw on 0x641 (3 ms between
  frames, 10 ms between messages). At most one decision per boot; if a burst arrives while waiting for a quiet bus the replay is cancelled.
- Gate: independent of `can_tx_enabled` / `can_request_state` (it is not a settings write), but uses the same quiet-bus rule (`can_tx_quiet_ms`); if the
  bus is never quiet within 30 s it is dropped. Log tag `trane_uid`: `UnitID replay experiment ARMED ...`, `UnitID REPLAY sent (experiment, once per boot) ...`,
  `UnitID replay result: ...` (10 s later). Diagnostic text sensor **UnitID Replay** shows the status ("off" when disabled).
- Host tests: exact bytes (26 frames equal the log; encoder agrees up to the NUL), disabled -> never, wrong board -> never, due once at 45 s and
  never again, quiet-bus wait / give-up, burst before or at the due time -> not sent.
- RISK: the controller may treat the replay as a thermostat rejoin (in the 14:33 log the UX360's own UnitID was followed ~2 s later by the SC360's
  full state burst, including a large certificate transfer). Possible effects: the SC360 re-runs its boot exchange, drops/re-establishes sessions with
  the real thermostat, or reports the thermostat as restarted. Only North's own UnitID is used; never put South's UnitID on North (different firmware
  09.04 / serial). Enable only deliberately, one boot at a time, watching the log for bus-off and for the SC360's reaction.

Changed vs v8.9: config/stamplc-base.yaml, config/stamplc-zone.yaml, custom_components/trane_zone/trane_json.h, hosttest/test.cpp, README.md, template.diff.

## v8.11: UX360 reboot test + v8.10 saved-state check (read-only, can_tx_enabled "false", unitid_replay "false")
Two North logs were analysed: logs/north_ux360_reboot.log (firmware **v8.9**; the owner rebooted the wall unit at 16:02:15 CST) and
logs/north_v8_10.log (firmware **v8.10**, second flash, board reboot at about 16:07:17 CST to test the saved state). Times below are CST.
Note: the host timestamps of the first seconds after a board boot are the moment the log client attached, not the device time; the
"CAN Last TX ... up Ns" text is the reliable uptime reference. The device log of the first seconds is also not reliably captured.

### A. Wall-unit reboot (log A, v8.9)
- 16:02:11 the UX360 menu/RemoveProfile (WEATHERDATA, ZONESTATE, SYSOP, ODSETTINGS), 16:02:13.9 `{"SystemCmd":"Reboot"}`. It was silent for ~108 s, then
  `{"RC":"ExtResetPin"}` 16:04:02.85 and **UnitID x3 (model, serial, build 12.02) on 0x641 at 16:04:02.97-03.12**.
- ~79 s later (the Trane cloud was down at that time; probably unrelated) the SC360 sent the certificate transfer (16:05:22.4; not reproduced here)
  and the **full burst 16:05:24.3-28.9**: ZoneSettings (zones 1 and 2 ZoneMode "2", zones 3-6 "0", so **Bedrooms ZoneMode was present**),
  SpOverride/ZoneStatus setpoints (zone 1 Hsp 71 / Csp 76, zone 2 Hsp 71 / Csp 79), IndoorSettings/IndoorStatus, ActiveAlarms, PresetSettings.
  SystemOpStatus.B is **not** part of the burst.
- 16:05:41 the UX360 sent its own 9 GetProfile requests (THERMOSETTINGS, TECHAPPSETTINGS, WEATHERDATA, NOTIFICATIONDATA, INDOORSTATE, ZONESTATE,
  SYSOP, ODSETTINGS ... ODSTATE) and the SC360 answered them; **SystemOpStatus.B = "A" (heat)** came at 16:05:43.4 as the answer to the UX360's SYSOP.
  Our own SYSOP retries (4 x 20 s after boot) were long used up and unanswered before; we sent none at that moment.
- Cards: before the burst North showed the **inferred** HEAT (outdoor air 59 F < 65 F, zone 1 restored "on") without targets; Bedrooms showed OFF
  (its zone mode was unknown) until 16:05:26.6, then HEAT 71/79; North got its 71/76 targets at 16:05:27. System Mode live at 16:05:43, State Source "live"
  from 16:05:28; the state was saved to flash at 16:06:08 (system mode 1, zone 1 mode 2 71/76, zone 2 mode 2 71/79).
- No errors, no bus-off, no dropped JSON (CAN JSON Dropped stayed 0). One `max_frames_per_loop=50 ... deferring` warning at 16:02:12 (the UX360's
  reboot flurry); frames are deferred to the next loop pass, none were lost, but v8.11 raises the limit to 64 (= rx_queue_len).

### B. Saved-state check (log B, v8.10)
- The restore itself works: the first State Source we could see (16:07:51) says "mode restored; ... zone modes live 6 restored 0; setpoints live 6
  restored 0 - some values still restored", i.e. the system mode (heat, saved at 16:06:08) was still the restored one and became **live at 16:07:57.7**
  (our 3rd SYSOP, sent at up 41 s, was answered 0.17 s later with SystemOpStatus.B "A"). State Source went "live ... mode live" at 16:08:01.
- The "Restored last-known state from flash" line and the first card publishes happen in the first seconds after the boot, before the log client
  attaches, so they are **not in either log**. Indirect evidence only: no fallback requests, no "inferring" line, and the first North card dump (16:07:47.7)
  already shows HEAT 71/76. v8.11 therefore adds one INFO line per card at 30 s uptime (`<card> card at 30 s uptime: mode ..., targets lo/hi (State Source: ...)`).
- This time the thermostat session started late: the UX360's own UnitID x3 arrived at up ~24 s (16:07:40.8), the burst 2.2 s later (16:07:43.1-46.8).
  Same pattern as the earlier 14:33 boot (UnitID, burst 2.2 s later). Our boot SYSOP requests at up 15 s and 21 s got no answer, the third (up 41 s) did.

### C. What this says about UnitID
- UnitID on 0x641 is the UX360 announcing a new session; the SC360 then sends certificate + burst, and the thermostat then asks for all its profiles.
  Seen in 3 sessions (14:33, 16:04, 16:07): UnitID first, burst after (2.2 s, 79 s (cloud outage), 2.2 s). It was **absent** in board-only reboots where the
  thermostat did not restart (15:08, 15:32, 15:58). That is a strong correlation; it is not proven that the SC360 needs the UnitID to produce a burst
  (we never sent one), and the SC360 does answer the UX360's own requests at any time.
- SYSOP: our request was answered only inside such a fresh session (14:33, 16:07 B), the UX360's own SYSOP request is always answered. Unanswered
  requests happen when no new session started, so the answer is **tied to a session, not provably to the UnitID frame itself**.
- Recommendation: **keep `unitid_replay "false"`**. Persistence (v8.8-v8.10) plus the inference already fill both cards after a board reboot, live data
  replaces them as soon as a session starts, and a replayed UnitID could look like a thermostat rejoin to the SC360. The code stays in as prepared
  groundwork; do not enable it.

### Fixes in v8.11
1. **Preset HOME on a card without targets** (log A, 16:03:23 onward): `refresh_preset_()` treated NAN == NAN as equal, so an unset target matched an
   unset preset. New `preset_matches()` (trane_json.h) never matches NAN; used by the climate component. Host test with the real Home preset vector (70/78).
2. **SYSOP read retries re-armed per thermostat session** (read-only GetProfile, same 20 s retry interval, same TX gate): a received UnitID gives a fresh
   budget (`getprofile_rearm()`), and the first ZoneSettings burst of a session gives ONE extra try if the budget is used up and the system mode is still not live.
   Nothing is sent by the new code itself; nothing is sent when the mode is already live. Host tests cover all branches.
3. `esp32_can max_frames_per_loop: 64` (was the default 50).
4. Diagnostic: one `card at 30 s uptime` log line per card (see B).
Not changed: all write code, `can_tx_enabled "false"`, `unitid_replay "false"`, fallback requests (unchanged; the cloud outage is not a reason to turn them off).

Verification: host tests pass (`g++ -std=c++17 -I. -I../custom_components/trane_zone -o test test.cpp`, run in hosttest/); `esphome config` valid and `esphome compile`
succeeds for stamplcnorth and stamplcsouth. Not tested on hardware.
Changed vs v8.10: config/stamplc-base.yaml, config/stamplc-zone.yaml, custom_components/trane_zone/trane_json.h, trane_zone_climate.cpp, hosttest/test.cpp, README.md, template.diff.
v8.11 warning fixes (the owner's edits, checked 16:30 CST): the 30 s card log in config/stamplc-zone.yaml now writes "${zone_name} Zone" in the format string instead of the deprecated `c->get_name().c_str()`, and the CAN Last TX buffer in config/stamplc-base.yaml is `char st[160]` (was 96, format-truncation warning). Clean rebuilds of stamplcnorth and stamplcsouth with ESPHome 2026.11.1 (full ninja clean, plus a re-run of the compiler on main.cpp and trane_zone_climate.cpp with extra deprecation warnings) show no compiler warnings from config/ or custom_components/; only the four configuration-level notices from external/built-in components (rx8130 register_action, ota password, ili9xxx deprecated) remain.

## v8.12: both-zones-off test (logs/north_zones_off.log, v8.11 firmware) + draft zone-mode write (read-only, can_tx_enabled "false")
North board rebooted about 16:26:13 CST (CAN Last TX "up 20s" at 16:26:33). At 30 s uptime both cards logged "mode HEAT, targets 71/79 (Bedrooms) / 71/76 (North)",
State Source "restored (saved 20 min ago)". Times CST.

### What the owner did (ZoneSettings Puts on 0x641, UX360 wall unit)
| time | 0x641 Put | 0x649 SC360 echo (Update) |
|---|---|---|
| 16:27:12.4 | zone 1 (North) ZoneMode "0" | 16:27:12.9 zone 1 "0" |
| 16:27:39.0 | zone 2 (Bedrooms) ZoneMode "0" | 16:27:40.0 zone 2 "0" |
| 16:28:49.3 | zone 2 (Bedrooms) ZoneMode "2" | 16:28:50.3 zone 2 "2" |
| 16:29:19.5 | zone 1 (North) ZoneMode "2" | 16:29:20.5 zone 1 "2" |
So both zones were off from 16:27:39 to 16:28:49 (about 70 s). He set Bedrooms back to heat at 16:28:49 and North at 16:29:19 (about 30 s apart), not both at 16:29:00.
System mode: after the first zone (North) was off nothing about SystemOpStatus was sent. Only when the LAST zone (Bedrooms) went off did SystemOpStatus.B = "C" (off) arrive
(16:27:40.3, 1.3 s after the Put), with SystemOpStatus A "C", C "--". When Bedrooms went back on (North still off) SystemOpStatus.B = "A" (heat) arrived (16:28:50.6),
with A "D", C "--". The North-on at 16:29:19 changed nothing in SystemOpStatus. So the system mode follows the zones: off only if all zones are off, otherwise the
system's heat/cool setting. ZoneMode "2" = zone ON (the card shows HEAT because the system is in heat); no cool case was captured. HcStatus per zone went 1 -> 0 -> 1 with the zone.
Both cards: North OFF at 16:27:14, Bedrooms OFF at 16:27:40, Bedrooms HEAT at 16:28:52, North HEAT at 16:29:20. Actions: the climate dumps show IDLE; "HVAC Action Reason"
went "system off" (16:27:40.6) and back to "idle" (16:28:52.5).
Saved state: 16:27:36 saved "system mode 1, zone1 mode 0, zone2 mode 2" (North off, Bedrooms still on). No later save in the log (min interval 300 s).
Vectors: hosttest/real_zones_off.h (4 Puts on 0x641 and 4 echoes on 0x649, raw frames as logged).

### Bedrooms current temperature missing
- Zone 1 room temperature comes from the periodic 0x490 frame (float, bytes 0-3); zones 2-6 only from `ZoneStatus.N.H` on 0x649. In the earlier burst logs
  ZoneStatus.2.H = "71.00" was in the burst and the Bedrooms card showed 71.
- This log has 11 complete 0x649 messages: the four ZoneSettings echoes, two ZoneStatus HcStatus updates, two SystemOpStatus pairs. No ZoneStatus with an "H" field, no burst
  (no UnitID, no certificate) and none of our GetProfile requests (SYSOP x5, fallback ZONESTATE / THERMOSETTINGS / INDOORSTATE) was answered. So the SC360 simply has not sent
  zone 2's temperature since the board reboot. It is not a parser gap (the parser reads H for zones 2-6) and not a restore gap (current temperature is not persisted, which is fine).
  It should appear with the next burst / periodic ZoneStatus that carries H. Nothing was changed for it.
- North 73 F: comes from 0x490, not from JSON.

### Errors
No errors, no bus-off, CAN JSON Dropped 0. CAN Frames Ignored rose 16 -> 67 (frames of IDs we do not decode).

### Draft mode write (implemented behind the TX gate, NOT enabled)
- `set_mode_action` in config/stamplc-zone.yaml no longer builds `{"SystemMode":{"Put":{"B":"A|B|C"}}}`. It builds the UX360-identical
  `{"ZoneSettings":{"Put":{"<zone>":{"ZoneMode":"<code>"}}}}` through `zone_mode_put_json()` (trane_json.h): OFF -> "0", HEAT -> "2". COOL / HEAT_COOL return an empty payload
  (nothing is sent, a warning is logged). COOL is no longer advertised as a supported mode of the zone cards.
- Setpoint write aligned to the UX360 template: `sp_override_put_json()` = `{"SpOverride":{"Put":{"<zone>":{"Csp":..,"Hsp":..,"HoldType":"1","Source":"1"}}}}`
  (was Hsp before Csp and HoldType from `${hold_type}` = "2").
- The TX gate is unchanged: with can_tx_enabled "false" every write is blocked and logged as "CAN TX disabled ... not sent".
- Host tests: the 4 captured Puts (zone 1/2, off/on) are rebuilt by `zone_mode_put_json()` and encoded; frames are byte-exact against the log (stale bytes after the NUL ignored);
  the 4 echoes parse to the right zone; unverified modes / bad zone numbers give an empty string; the setpoint builder matches the captured UX360 SpOverride Puts byte for byte.
- Open point: mode verification compares the card mode with the requested mode. A HEAT request on a zone while the system is in cool would show COOL and be reported as not confirmed.

Verification: host tests pass; `esphome config` valid and compile succeeds for stamplcnorth and stamplcsouth, no compiler warnings. Not tested on hardware.
Changed vs v8.11: config/stamplc-zone.yaml, custom_components/trane_zone/trane_json.h, trane_zone_climate.cpp, hosttest/test.cpp, hosttest/real_zones_off.h (new), README.md, template.diff.

## v8.13: restart question + cooling capture (logs/north_v8_12_cool.log, v8.12 firmware) + per-zone mode (read-only, can_tx_enabled "false", unitid_replay "false")
Times CST. The log starts at 16:48:51 (no boot lines: the log client attached after the flash) and ends at 16:57:14.

### A. Does our board's boot / flash make the UX360 restart?
**Short answer: probably yes, in about half of the boots; the logs cannot show the mechanism.**
Tool: `tools/bootcheck.py <log>` lists, per log, the estimated board boot (from `CAN Last TX ... up Ns`) and every UX360 event (UnitID, RemoveProfile, Reboot, RC) with the board uptime.
What the logs show (14 board boots whose log covers the boot, plus this flash, whose log starts too late):
- A UX360 "session restart" (UnitID x3 = model, serial, build; then certificate, burst of settings, and the UX360's own 9 GetProfile requests about 55 s later) starts
  **24-31 s after the board boot** in 8 of 14 boots (South v7, v8, v8.1, v8.2, v8.3, v8.4_bw20; North 14:32 (modeoff) and 16:07 (v8.10)).
  It did not happen in 6 (South v8.4; North v8.4, v8.6, v8.8, ux360_reboot-boot, zones_off).
- Outside of a board boot, a UnitID (session restart) never appears in any long log (setpoints 10 min, this log 8 min, ...), except v7's 2nd UnitID 66 s after a v7 transmit
  (v7 used the old legacy framing that later caused bus-off; fixed in v8).
- The delay is tied to the board boot, not to our first transmit: in South v8 the UnitID came 35 s BEFORE our first TX (UnitID 11:31:22, first TX 11:31:57). With
  `can_tx_enabled "false"` the only frames we ever send are GetProfile requests, at board uptime 15-24 s; in North v8.10 our first TX (16:07:31.8) preceded the UnitID
  (16:07:40.7) by 9 s, in South v8 it followed it. So our TX is not required for it (it cannot be excluded as a contributor in every case).
- It is NOT the sequence of a deliberate UX360 reboot. That one (north_ux360_reboot.log) is: RemoveProfile x4 -> `{"SystemCmd":"Reboot"}` -> about 108 s of silence ->
  `{"RC":"ExtResetPin"}` -> UnitID x3 -> certificate -> burst. On board boots there is no RemoveProfile/Reboot/RC before the UnitID, and the UnitID comes 25-30 s after the board boot,
  not 110 s. So the UX360 did not reboot its MCU; it restarted its communication session with the SC360 (re-announce) - what its screen shows as "initializing". (A fast hardware
  reset cannot be excluded from the logs alone.)
- "RC":"ExtResetPin" is the UX360's own report of its last reset cause after a commanded reboot ("external reset pin"). It appears only in the deliberate-reboot log, never on a board boot,
  and it is not evidence that something external reset it. It means nothing for the board-boot case.
- This log (16:48:51 on) holds no boot: the 16:49:13 GetProfile x9 from the UX360 and the RemoveProfile/GetProfile pairs at 16:49:26-43 are what the UX360 does when someone uses
  its screens (it re-subscribes its profiles; no Reboot, no RC, no UnitID in the window). If the restart the owner saw happened, it was before 16:48:51 (about 25-30 s after our boot at
  about 16:47:5x), which fits the pattern, but this cannot be verified from the log.
- No bus errors in any v8.x log: no error-passive, no bus-off, CAN JSON Dropped 0 except one deliberate 1536-byte EquipSummary discard in this log (16:49:30). But the first 20-30 s of
  a boot are not captured reliably and the TWAI error counters are not logged, so a short disturbance at TWAI start is not excluded.
- Power: INA226 Bus Voltage reads a steady 23.86 V at 60 s sampling: that cannot show a short dip, and nothing in the logs says whether the board shares its supply with the thermostat.

Possible mechanisms (not distinguishable from logs): (1) the TWAI controller starting in normal mode on a live bus (it ACKs frames from the first frame on; a controller that joins
in the middle of a frame can disturb it); (2) a glitch on the CAN TX pin (GPIO42 is a JTAG pad, floating during reset/OTA reboot) or transceiver (SIT1044, 5 V domain, not isolated -
M5Stack schematic) powering up; (3) ground/power coupling: the StampPLC CAN transceiver is NOT galvanically isolated and the PWR-CAN connector power pins are the board's input
supply, so a shared or floating supply/ground can disturb the bus when the board starts (Wi-Fi start is a current step); (4) the UX360 reacting to a new node ACKing.
Because the effect is probabilistic (about 50 %), it depends on the bus state (which frame is on the wire) when the board starts.

Recommended tests (in this order, nothing risky; each: note whether a UnitID appears 24-31 s after the boot and the UX360 shows "initializing"; at least 6 boots per case):
1. HA restart button (software restart, no compile/flash) vs. flash. Same chance in both = it is the boot, not OTA.
2. Listen-only boot test (new, see below): `can_mode: "LISTENONLY"` in the board file, flash once, then press the restart button 6 times. In this mode the controller sends
   no ACKs, no error frames and nothing else; every script's TX path is skipped. UnitID after boots anyway => not our ACK/TX/TWAI traffic -> look at power/ground/pin glitches.
   No UnitID in any boot => the ACK/TWAI start is the trigger -> keep a delayed TWAI start as the next change. Switch back to NORMAL afterwards.
3. Power: confirm the StampPLC has its own 24 V DC supply (not the thermostat/SC360 24 V), GND not tied to the thermostat other than via the CAN GND wire; try the boot with the CAN
   plug removed and re-insert it 60 s later (UX360 reaction on plug-in vs. on boot).
4. Compare "Reset Reason" (new diagnostic text sensor): power-on / software restart (OTA, restart button) / brownout / watchdog. A brownout or watchdog on our board would show up there.
No firmware behaviour change was made for this (nothing is clearly justified yet); only two diagnostics were added.

New in v8.13 for this: substitution `can_mode` (default "NORMAL"; "LISTENONLY" for test 2; the TX gate and the UnitID replay refuse to send in any other mode) and the "Reset Reason"
text sensor (`debug:`; also logged at boot).

### B. Cooling capture (logs/north_v8_12_cool.log)
UX360 Puts on 0x641 and SC360 echoes on 0x649 (byte-exact vectors: hosttest/real_zones_cool.h; the 0x649 middle frames are not in this log, only HDR/FIN/ENDMARK):
| time | 0x641 Put | SC360 echo (0x649) | SystemOpStatus.B (0x649) |
|---|---|---|---|
| 16:54:50.6 | zone 1 (North) ZoneMode "3" | 16:54:51.3 zone 1 "3" | no change (stays "A") |
| 16:55:20.9 | zone 2 (Bedrooms) ZoneMode "3" | 16:55:21.5 zone 2 "3" | 16:55:22.5 `{"D":"0","B":"B"}` (cool) |
| 16:55:33.9 | zone 1 ZoneMode "2" | 16:55:34.6 zone 1 "2" | 16:55:35.6 `{"B":"A"}` (heat) |
| 16:55:46.0 | zone 2 ZoneMode "2" | 16:55:46.7 zone 2 "2" | no change ("A") |
Model: **ZoneMode is per zone: "0" off, "2" heating, "3" cooling.** Each Put changes only that zone (the wall unit does not copy it to the other zones, so mixed
heat/cool is possible, as the owner saw). The SC360 derives the system mode SystemOpStatus.B from the zones: "C" only when every zone is off (earlier log), "B" (cool) only when every zone
that is on is cooling, otherwise "A" (heat). So B is not a per-zone mode, and in a mixed state it says "heat". "Auto" (the owner: the UX360 has Auto, Heating, Cooling, Off) was not
used in the capture: its code is unknown (probably "1" or "4", NOT assumed). No SystemMode Put, no other message type came with a mode change.
The v8.12 cards followed the system mode: during the mixed state North stayed HEAT after it had gone to cool (16:54:50-16:55:22) and showed the system mode afterwards.

### C. v8.13 changes
- `resolve_zone_mode()` (trane_json.h): the card shows its OWN ZoneMode: "0" -> OFF, "2" -> HEAT, "3" -> COOL. Only "not seen yet" (-1) or an unmapped code (Auto?) falls back to
  the system mode (SystemOpStatus.B, live/restored/last known); the inferred system mode (v8.9) is now used only for an unmapped "on" code. `ZMODE_*` (card mode) is not the wire code:
  `zone_card_mode_from_code()` maps between them.
- Write (still blocked by the TX gate): HEAT -> "2", COOL -> "3", OFF -> "0" through `zone_mode_put_json()`; HEAT_COOL (Auto) still sends nothing (code unknown) and is not exposed.
  COOL is advertised on the zone cards again.
- Mode confirmation now compares the card with its own ZoneMode, so a HEAT request while the system reports cool is confirmed (the v8.12 open point is gone).
- Zone action: a zone that is OFF shows action OFF; a zone in the other mode than the running system (mixed zones) shows IDLE.
- Saved state: unchanged (stores the wire digit 0/2/3; any 0-9 is accepted). A restored "3" shows COOL; an unmapped digit follows the system mode.
- Host tests: Puts for cool rebuilt byte-exact (frames and JSON) from the captured vectors; echoes parse (HDR/FIN checked against the captured frames); the timeline of the capture
  (mixed zones, B lagging) gives the right card mode at each step; saved-state round trip with a cool zone; changed expectations of the v8.8-v8.9 tests documented in test.cpp.

### D. Errors
No bus-off or error-passive, CAN JSON Dropped 1 (the 1536-byte EquipSummary at 16:49:30, over the 1500-byte limit; harmless), no other warnings or errors.

Verification: host tests pass; `esphome config` valid; compile of stamplcnorth and stamplcsouth (see the final report for warnings). Not tested on hardware.
Changed vs v8.12: config/stamplc-base.yaml (can_mode, debug reset reason), config/stamplc-zone.yaml, custom_components/trane_zone/trane_json.h, trane_zone_climate.cpp, hosttest/test.cpp,
hosttest/real_zones_cool.h (new), README.md, template.diff, tools/bootcheck.py (not in the zip).

### v8.13a: restart buttons
Added a top-level `button:` section to config/stamplc-base.yaml: `- platform: restart`, name "${zone_label} Trane Restart" (North Trane Restart / South Trane Restart), and `- platform: safe_mode`, name "${zone_label} Trane Safe Mode Boot", entity_category config. The safe-mode button boots the board once into safe mode (no components/CAN work), so it is only for recovery, not for the boot tests. Use the restart button for the "HA restart vs flash" and LISTENONLY tests. No button section existed before and none is in the packages (base/zone includes), so there is no conflict. `esphome config` valid and both boards compile (only the pre-existing ESPHome warnings). Not deployed.

## v8.14: clean CAN stop for OTA / reboot, termination check, per-zone action from HcStatus (writes still blocked)
Times CST.

### Evidence
- 12/9 ~17:2x: OTA flash of v8.13a to North -> the North UX360 showed "System communication lost, please wait while the system reconnects" (no log).
- 12/9 17:37:39: "North Trane Restart" button (soft restart, no flash; logs/north_restart_button.log, v8.13a): the UX360 did NOT lose communication.
  The log covers board uptime 0-73 s after the restart: no UnitID, no certificate/burst, no RemoveProfile/Reboot, no 0x649 JSON at all (CAN JSON Messages 0),
  only the SC360's Ack to each of our GetProfile requests (up 20/22/42/50/62/65 s). No warnings, CAN JSON Dropped 0. So no re-announce in the 24-31 s window.
  Reset Reason in the log = "software via esp_restart" - that is the reason of the boot BEFORE the button press (the OTA reboot), shown in the config dump
  when the log client attached at 17:37:30; the value after the button boot was published before the client reconnected (expected the same text). Debug
  also stored "reboot source: web_server" for the button press.
- So the disturbance belongs to the OTA itself (or OTA + reboot), not to a plain reboot. During an OTA the TWAI controller stayed in normal mode
  (ACKing, error-active) while ESPHome erased/wrote flash with the cache disabled (TWAI ISR not in IRAM -> delayed; RX FIFO overruns) for 20-60 s.
  Which exact wire effect (error frames, stuck ACKs, overrun handling) cannot be seen without a scope or the SC360/UX360 error counters.

### Firmware (substitution `can_safe_shutdown`, default "true"; "false" = v8.13 behaviour)
- CAN stack: ESPHome `esp32_can` = ESP-IDF TWAI driver (installed with the _v2 API as controller 0). `ESP32Can` is `final` with a private handle, so the new
  `custom_components/trane_zone/can_safety.h` uses the handle-less IDF calls (`twai_get_status_info()`, `twai_stop()`, `twai_start()`), which act on the
  same controller-0 driver object. The driver is not uninstalled (ESPHome's canbus loop keeps using it; a stopped driver just returns no frames).
- `can_safe_stop()`: wait up to 100 ms until none of our frames is queued/in the TX buffer, `twai_stop()` (controller to reset mode: no ACKs, no error frames,
  TX recessive), then drive the TX pin (GPIO42) high as a plain GPIO output with pull-up. Logs a warning with the TX/RX error counters.
  Called from: `ota: on_begin` (ESPHome/dashboard OTA: runs synchronously just before the image area is erased; web_server OTA: ESPHome fires it
  deferred, after the erase has begun - so prefer the normal ESPHome OTA), `esphome: on_shutdown` (every software reboot: end of OTA,
  restart button, safe-mode button, HA reboot). While stopped, the TX script and the UnitID replay refuse to send (logged).
- `can_resume()`: on `ota: on_error` / `on_abort` (the board keeps running after a failed OTA): wait (max 500 ms) for 1 ms of recessive on RX, give GPIO42
  back to the TWAI TX signal, `twai_start()`.
- Boot: on_boot priority 1000 (before the canbus setup at 800) drives GPIO42 high; at priority 790 the controller ESPHome just started is stopped again and
  held for `can_boot_hold_ms` (default 2000), then started on an idle bus. (The TWAI controller also waits for 11 recessive bits before it takes part.)
- Not fixable in software: from the reset until ESPHome's on_boot runs (ROM + bootloader, ~0.3-1 s) GPIO42 is an unconfigured input (ESP32-S3: no pull at
  reset). That is safe on this board: the SIT1044 TXD pin has an internal pull-up (IIL -30..-260 uA at 0 V, "open TXD = H") and a TXD dominant time-out
  (0.8-6.5 ms) that releases the bus if TXD is held low. A hardware pull-up is therefore optional (if wanted: 10 kOhm from G42 / TXD to 3.3 V). STB is tied to
  GND on the board (always normal mode), so there is no standby/silent pin to drive. GPIO43 (CAN RX) is also U0TXD: the ROM/bootloader prints on it at boot,
  which only fights the transceiver's RXD output through R12 100 Ohm and does not reach the bus.

### Hardware - check first: the 120 Ohm termination switch
The StampPLC has a "PWR-CAN 120 Ohm termination resistor switch" (S1, MSK12C02, R1 120 Ohm between CANH and CANL; M5Stack usage guide + IO schematic).
The Trane bus already has its own termination. If S1 is ON, the bus has an extra 120 Ohm (2 x 120 -> 3 x 120 = 40 Ohm instead of 60 Ohm): lower signal
margin, more sensitivity to any disturbance. How to check: power OFF the HVAC and the board, unplug the board's CAN connector, measure CANH-CANL on the
StampPLC side: ~120 Ohm = switch ON (set it OFF), open = OFF. Then measure CANH-CANL on the Trane side of the cable: ~60 Ohm = two terminations (correct),
~120 Ohm = only one (then the board's terminator may be wanted ON - ask before changing), ~40 Ohm = three (one too many).
Also: the transceiver is NOT isolated (5 V domain, board GND). The NDR-120-24 output is floating; use only CANH/CANL (+ the Trane bus reference/common if
the bus has one) and never the XT30 power pins (they are the board's 24 V input). If problems remain: an isolated CAN transceiver (e.g. M5Stack CAN Unit with
CA-IS3050G on a Grove port, or an ISO1050/ADM3053 module) in place of the on-board PWR-CAN.

### Zone action from HcStatus (`zone_action_mode` default now "hcstatus")
Evidence (ZoneStatus.N.HcStatus with the system in "HP Stage 1"): 14:33:23 North "1", Bedrooms "3"; 14:34:05 North "3" at 72 F / Hsp 71 (the 0.5 F setpoint
rule calls that idle); 16:53:52-54 North "1" -> "C" while Bedrooms stayed "3" and the North damper (ZoneStatus.1.E) fell 85 -> 25 % as Bedrooms rose to 100 %;
end of cycle both "4" (SystemOpStatus.A "E"), then both "1"; zone off -> "0"; wall-unit start "9". So HcStatus is the SC360's per-zone call:
"3" = calling, "1"/"C"/"4"/"0"/"9" = not calling. Nexia's "Heating" on North at 72/71 matches the SC360 calling for North (HcStatus "3"), which our setpoint
rule (heat only when temp <= Hsp + 0.5) showed as Idle. The zone action now follows HcStatus; an unseen/unknown code (e.g. right after boot before the burst,
or the cooling-call code, not captured yet) uses the old setpoint rule. "setpoint" and "system" are still selectable.

Verification: host tests pass (new: HcStatus mapping and real ZoneStatus messages); esphome config valid; stamplcnorth and stamplcsouth compile, only the pre-existing ESPHome warnings.
Not tested on hardware. Changed vs v8.13a: config/stamplc-base.yaml, config/stamplc-zone.yaml, custom_components/trane_zone/can_safety.h (new),
trane_zone_climate.h, trane_json.h, hosttest/test.cpp, README.md, template.diff. New log: logs/north_restart_button.log. Schematic: hwdocs/ (not in the zip).

## v8.15: v8.14 flash results, Bedrooms card without a temperature, saved zone temperatures, schedule-off check (writes still blocked)
Times CST. Logs: logs/north_v8_14_flash1.log (first v8.14 boot, flashed over v8.13a) and logs/north_v8_14_flash2.log (v8.14 over v8.14). `can_tx_enabled` "false", `unitid_replay` "false".

### A. Flash results
- Flash 1 (17:50:52 boot; the old v8.13a OTA still ran, no clean stop): UX360 "System communication lost". The log shows the re-announce: UnitID x3 at board up 25-26 s,
  burst from up 28 s (17:51:17-17:51:23), the UX360's own GetProfile set later. As expected for the old firmware.
- Flash 2 (17:56:32 boot, v8.14 stops the controller first): no communication error, no UnitID, no burst, no RemoveProfile, in the whole 63 s that the log covers
  (the UnitID window 24-31 s is inside it). CAN JSON Messages 0 (the SC360 sent nothing but Acks to our 6 GetProfile requests), Dropped 0, no warnings.
- Was the safe stop confirmed in the log? NOT directly. The log client attaches about 9 s after the reboot (first line 17:56:40 for a boot at 17:56:32), so the old firmware's
  "CAN safe stop (OTA begin)" line (printed before the reboot) and the boot-hold lines (up 1-3 s) are never in a log. Indirect evidence: no comm error, CAN works after the
  hold (our first TX at up 20 s, Acks received). v8.15 adds the diagnostic text sensor **"CAN Safety"**: "previous run: ... | this run: ..." (the events are also kept in RTC RAM
  across the software reset, so the next boot reports e.g. "[up 61s] OTA begin: stop ok, 0 frame(s) left"; "none recorded" after a power cycle).
  Read it in HA after the next flash. First boot on v8.15 shows what the v8.14 run did only if it was a software reset - v8.14 did not write the note, so the first v8.15 boot says "none recorded".
- Flash 1 log has one "canbus took a long time for an operation (51 ms)" warning at 17:51:18.5 (the burst processing); nothing else.

### B. Bedrooms card shows "Heat" instead of a temperature
- Cause: current_temperature of the Bedrooms card is NaN. Zone 1 (North) gets its temperature from 0x490 every few seconds; zones 2-6 only from `ZoneStatus.N.H`, which
  the SC360 sends in the boot burst and then only when the value changes (14:35:51 zone 2 H=71.00 was the only periodic one in the earlier logs). After flash 2 no JSON at all arrived
  (see A), so zone 2's temperature stayed NaN; the sensor "Bedrooms Zone Temp" was unavailable. The HA thermostat card then shows the hvac mode text ("Heat") where the temperature goes.
- Restored state and inference WERE applied to zone 2: at 30 s uptime "Bedrooms Zone card: mode HEAT, targets 71/79 (State Source: restored (saved 29 min ago); zone modes live 0 restored 6; setpoints live 0 restored 6)".
  Inference was not needed (system mode restored). The temperature is simply not part of the saved state (v8.8-v8.14 saved mode and setpoints only).
- Other sources searched in all logs: `North Remote Temp Sensor 1` (0x3D0, wireless sensor, published every few seconds, 71.2-73.0 F) does not match zone 2's H (14:33 H=72.00 vs 71.4; 14:35 H=71.00 vs 72.3;
  17:51 H=71.00 vs 71.2): not reliable as zone 2's temperature, not used. 0x5C9/0x5C1 are unidentified. No periodic ZoneStatus with H apart from changes.
- Fix (v8.15): the last live zone temperatures are kept in a separate flash record (`SavedTemps`, tenths of a degree F; own write gate) and shown on the **card only** while the zone has no live value
  and the record is not older than `zone_temp_max_age_h` (default 12 h; needs a valid clock now and at the save time; an undated or future record is ignored). The "Zone Temp" sensors stay live-only
  (honest NaN), nothing in the control logic uses it. Write gate (flash wear): first save 2 min after a live temperature exists, then only when a zone moved >= 1.0 F and at least `zone_temp_min_save_min`
  (60) min since the last write, plus a refresh every `zone_temp_refresh_h` (3 h) so the record never gets older than the limit while the temperature is steady (max about 24 writes a day).
  "State Source" gets "; zone temperatures restored N (no live value yet)" while a restored value is on a card. Switch off with `zone_temp_persist: "false"`. The first boot after flashing v8.15 has no
  record, so the Bedrooms card still lacks the temperature until the first burst/live H after that boot; later boots show it at once.
- North card action: at 17:51:20 the SC360 reported HcStatus "1" for both zones (idle, SystemOpStatus A "D"), so North 72 vs setpoint 71 = Idle is what the SC360 says too (no call). After flash 2 no HcStatus
  was received, so the old setpoint rule was used: 72 F > 71 + 0.5 -> Idle; also consistent. Bedrooms: Idle, consistent with HcStatus "1".

### C. Scheduling turned off at the UX360 (North) - what changed in the messages
- `{"ScheduleSettings":{"Update":{"WeeklySchEnable":"1"}}}` (North 14:33 log; South and all older logs "1") became **"0"** on North: first seen 15:08 (v8_6 log), then in every later North burst
  (16:05, 16:07, 17:51). So the change was made between 14:38 and 15:08.
- `ZoneStatus.1.HoldText` was "Holding Permanently" in the 14:33 burst (zone 1) and is "" in every burst since: that is the "permanent hold" message that went away.
- `SpOverride.Update` is unchanged: zones 1 and 2 `"Source":"1","HoldType":"1"` (zones 3-6 HoldType "0"), same values at 14:33 and 17:51 (Csp/Hsp are different because the owner changed them).
- Not captured: a UX360 SpOverride/ZoneSettings Put made AFTER scheduling was turned off (the only captured SpOverride Puts are from 14:06-14:14, before the change; the later Puts are ZoneMode only).
  So whether the UX360 still sends HoldType "1" with schedule off is unknown. Our template (HoldType "1", Source "1") is the one captured and the SC360 still holds HoldType "1" for the active zones, so it
  still makes sense; with scheduling off a hold flag has no visible effect. Writes stay blocked; before enabling writes capture one setpoint change on the UX360 with scheduling off and compare byte for byte
  (hosttest/real_zones_* style test).

### D. Other changes in v8.15
- `esphome: project` name "stampplc.trane" version "8.15" (device info).
- Host tests: new vectors from flash1 (ZoneStatus burst with zone 2 H 71.00 and HcStatus "1"/"1", SpOverride burst), SavedTemps/TempGate/card_temperature tests (gate timing, staleness, clock rules, corrupt records).

Verification (v8.15): host tests pass; `esphome config` valid; stamplcnorth and stamplcsouth compile with only the pre-existing ESPHome warnings. Not tested on hardware.
Changed vs v8.14: config/stamplc-base.yaml, config/stamplc-zone.yaml, custom_components/trane_zone/{trane_json.h,can_safety.h}, hosttest/test.cpp, README.md, template.diff.
New logs: logs/north_restart_button.log, logs/north_v8_14_flash1.log, logs/north_v8_14_flash2.log (not in the zip).

## v8.15a: North setpoint-change capture (logs/north_v8_15_setpoints.log, "Project stampplc.trane version 8.15"), "Relieving air" status (writes still blocked)
Times CST. Board boot 18:17:56 (OTA reboot, Reset Reason "Reboot request from esphome.ota"); log 18:18:06-18:21:02. No UnitID, no burst: the SC360 sent only
small updates (IndoorStatus, ZoneStatus Hsp, SpOverride, SystemOpStatus D, OdStatus).

### A. UX360 SpOverride Puts on 0x641 (all four, scheduling off)
| time | zone | Put |
|---|---|---|
| 18:18:53.2 | 2 Bedrooms | `{"SpOverride":{"Put":{"2":{"Csp":"79","Hsp":"73","HoldType":"1","Source":"1"}}}}` |
| 18:19:03.4 | 1 North | `{"SpOverride":{"Put":{"1":{"Csp":"76","Hsp":"70","HoldType":"1","Source":"1"}}}}` |
| 18:19:13.6 | 2 Bedrooms | `{"SpOverride":{"Put":{"2":{"Csp":"79","Hsp":"71","HoldType":"1","Source":"1"}}}}` |
| 18:19:21.5 | 1 North | `{"SpOverride":{"Put":{"1":{"Csp":"76","Hsp":"71","HoldType":"1","Source":"1"}}}}` |
No other Puts in the log (no ZoneSettings/SystemMode). Each Put is 14 frames: HDR `C2 0A 30 00 51 00 00 00` (declared 81 = 80 chars + NUL), sequence 01..0B,
final `8C 7D 7D 7D 00 31 22 7D` (NUL, then stale 31 = ASCII "1"), end marker `CD` (= C1 + 4*(7-4)).
**Our `sp_override_put_json()` + native framing reproduces all four byte for byte** (JSON key order Csp, Hsp, HoldType, Source; HoldType "1", Source "1";
header length; sequence bytes; final frame; end marker). Only the stale bytes after the NUL and in the end marker differ, as in every earlier comparison.
HoldType "1" with scheduling off = unchanged from the earlier captures (14:06-14:14). No new fields appeared.
SC360 on 0x649 after each Put: `{"ZoneStatus":{"Update":{"<z>":{"Hsp":".."}}}}` ~0.6-0.9 s later, then `{"SpOverride":{"Update":{"<z>":{...}}}}` ~0.1-0.3 s after that
(the first one 18:18:54 has only Hsp; the three later ones carry Csp, Hsp, Source). The UX360 then acknowledges on 0x641 (`21 0A 30 00 0E ...` + `{"Ack":"200"}`).
Vectors: hosttest/real_spoverride_v815.h.

### B. v8.15 behavior in this log
- CAN Safety sensor: it is in the config dump, but no state of it appears in the log (other text sensors do, e.g. State Source at 18:18:38). Not explained;
  the events themselves are logged only in the first seconds, which are not captured. Check the entity in HA (diagnostic). Not changed.
- Bedrooms temperature: still missing. No burst arrived, our fallback GetProfile requests ZONESTATE / THERMOSETTINGS / INDOORSTATE got "no reply" (only ODSTATE answered),
  so no ZoneStatus.H for zone 2. 18:20:08 "Saved zone temperatures to flash: zone1 72.0 zone2 0.0 F": zone 1 was saved (from 0x490), zone 2 had no live value and there was no earlier
  saved value for it (first boot of v8.15) - so the card cannot show it yet. It will be saved as soon as a burst or change delivers H.
- Setpoint tracking: both cards followed the changes: Bedrooms heat setpoint 73 (18:18:54) -> 71 (18:19:14); North 70 (18:19:04) -> 71 (18:19:23).
- Action: Bedrooms HEATING (18:18:54, 18:19:14), North IDLE (18:19:04, 18:19:23). No HcStatus was received (no burst), so the fallback setpoint rule was used:
  North 72 F vs heat setpoint 70/71 -> idle. Bedrooms has NO temperature, so the setpoint rule cannot run and the card shows the system action (heating).
  That matches the owner (Bedrooms heating) but is not verified per zone.
- Fallback requests: ZONESTATE, THERMOSETTINGS, INDOORSTATE got no reply; ODSTATE answered.

### C. "Relieving air" (North)
- The log has no ZoneStatus HcStatus / damper E for either zone (only Hsp changes) and no other frame that could carry it (raw logs of other IDs are off).
  So this log cannot show the field.
- Earlier logs, system heating and one zone calling: North HcStatus went "1" -> "C" while its damper E was 25-29 % and the other zone was "3" (calling):
  north_modeoff 14:33:26, north_setpoints 14:13:51 (E 29), north_v8_12_cool 16:53:54 (E 25 -> the North damper had been closing 85 -> 25 % before). In the two bursts
  with damper demand G, zone 2 had G "89" and zone 1 G "". So "C" is the most likely value behind "Relieving air" - a non-calling zone with a partly open damper taking excess air.
  It is PROBABLE, not proven: no log caught HcStatus and the UX360 text at the same moment.
- Code: the action rule already treats "C" as not calling (idle), so the North card shows Idle, not Heating. New diagnostic text sensor "Zone N Status" translates HcStatus:
  3 calling, C "relieving air" (confirmed 12/9: UX360 showed "Relieving air"), 1 idle, 4 end of cycle, 0 zone off, 9 starting up, else unknown. To confirm: watch "Zone 1 Status" while the UX360 shows
  "Relieving air" for North, and a burst or a change of HcStatus must arrive (a restart that gets a burst, or a change of the zone status).

### D. Safe first write test (template is byte-exact)
Only after the owner agrees (writes are blocked now). Flip `can_tx_enabled: "true"` in config/stamplcnorth.yaml only (South stays "false"), flash North.
Test one small setpoint change on ONE zone, e.g. North heat setpoint 71 -> 72 in HA, and watch: `TX native ...` frames (compare with hosttest/real_spoverride_v815.h),
the SC360 echo on 0x649 (`ZoneStatus.1.Hsp "72"`), the UX360 screen value, no bus-off / error-passive, no UX360 "communication lost".
Revert: set the setpoint back (72 -> 71) and put `can_tx_enabled: "false"` again.

Verification: host tests pass (4 new SpOverride vectors byte-exact, zone status text tests); esphome config valid; both boards compile (see the report for warnings).
Changed vs v8.15: config/stamplc-zone.yaml, config/stamplc-base.yaml (version), custom_components/trane_zone/trane_json.h, hosttest/test.cpp, hosttest/real_spoverride_v815.h (new), README.md.

## v8.16: "Request Full Status (experimental)" probe, placeholder temperature option (both OFF by default; TX still blocked in the source)

Setpoint writes (SpOverride Put) and zone mode writes (ZoneSettings Put, Off/Heat) are verified on North with
`can_tx_enabled: "true"` (logs/north_first_write.log, logs/north_mode_write.log: byte-exact with the UX360, SC360 Ack +
0x649 echo, no errors). The source still ships `can_tx_enabled: "false"`.

### Why the cards miss temperatures / setpoints after our board boots
- The SC360 sends the FULL state (ZoneSettings, ZoneStatus with Csp/Hsp/HcStatus/H for every zone, SpOverride, ...) only
  ~2 s after the UX360 announces itself (UnitID x3), i.e. after a UX360 restart. Our board's boot does not cause one.
- After that, ZoneStatus.N.H (zone temperature, zones 2-6) is sent ONLY when it changes (1 F steps). It is not periodic:
  in the logs zone 2 got 0-2 updates per 5-10 min log. Zone 1 temperature comes from 0x490 (the UX360 sensor), which is why
  "South Zone" / "North Zone" have a temperature and Bedrooms / Upstairs / Master may not.
- Setpoints arrive only in the full dump or when someone changes them. With no saved state (first boot of a firmware with
  state saving, v8.8+) a card has no setpoints: South's "South Zone" and "Upstairs Zone" cards.
- GetProfile behaves like "subscribe": a GetProfile for a profile the 0x641 side is already subscribed to gets NO reply
  (all our boot fallback ZONESTATE/SYSOP/INDOORSTATE requests: "no reply"). RemoveProfile = "unsubscribe".
- Evidence for the fix (logs/north_v8_12_cool.log, North UX360 12.02): 16:49:29 CST the UX360 sent
  `{"RemoveProfile":"ZONESTATE"}`, `{"RemoveProfile":"SYSOP"}`; 16:49:43 `{"GetProfile":"ZONESTATE"}`, `{"GetProfile":"SYSOP"}`;
  the SC360 answered within 0.9 s with the full ZoneSettings (203 bytes), the full ZoneStatus (596 bytes: Csp/Hsp/HcStatus/H
  of all 6 zones) and the full SystemOpStatus. No RemoveProfile has been seen on South (UX360 09.04) yet.
- Risk: the UX360 and our board both use CAN ID 0x641, so our RemoveProfile also stops the zone updates TO THE UX360 until
  the GetProfile that follows (in the UX360's own sequence they stopped for 14 s). We send the Get ~0.2 s after the Remove,
  and re-send it once if the full answer has not arrived after `status_probe_window_s` (6 s).

### The probe (opt-in)
Substitution `status_probe_enabled` (default "false"). The button **Request Full Status (experimental)** works only when
`status_probe_enabled` AND `can_tx_enabled` are both "true"; otherwise it logs "NOT sent - disabled (...)". One candidate per
press, chosen with the select **Status Probe Candidate** (default since v8.17g: **2 ZONESTATE+SYSOP refresh (Remove+Get)**); at most one manual send every 30 s.
The automatic boot refresh is described under "Automatic at boot" below.
Every probe message is logged (`[trane_probe] probe msg n/N: ...`), every 0x649 message in the watch window is logged
(`probe reply window +x.x s: 0x649 <Key> (<bytes>)`), and the result goes to the **Status Probe** text sensor
("ANSWERED" / "no expected answer", the list of messages, "GetProfile re-sent").

| # | Candidate | Sends | Expected | Evidence | Risk |
|---|-----------|-------|----------|----------|------|
| 1 | ZONESTATE refresh | RemoveProfile ZONESTATE, GetProfile ZONESTATE | full ZoneSettings + ZoneStatus | UX360 did it, SC360 answered (North) | UX360 misses zone updates for ~0.2 s; if the Get were lost: until the re-sent Get |
| 2 | ZONESTATE+SYSOP refresh | Remove ZONESTATE, Remove SYSOP, Get ZONESTATE, Get SYSOP | + full SystemOpStatus | the exact UX360 sequence | same, plus system status |
| 3 | SYSOP refresh | Remove SYSOP, Get SYSOP | full SystemOpStatus | same capture | same, system status only |
| 4 | GetProfile ZONESTATE only | GetProfile ZONESTATE | probably nothing (control); also re-subscribes if needed | many "no reply" | none (sent many times) |
| 5 | No-op setpoint Put zone 1 | SpOverride Put with zone 1's LIVE setpoints | maybe nothing (unchanged), only zone 1 | Puts verified; unchanged-value echo unknown | a write; refused unless the setpoints were seen live this boot |

Not implemented: a JSON "Get" verb (`{"ZoneStatus":{"Get":{}}}`) - no Get verb appears in ANY log (verbs seen: Put, Update,
Deleted, GetProfile, RemoveProfile, UnitID, SystemCmd, RC, Ack), so the SC360's reaction is unknown. UnitID replay stays the
separate v8.10 option (`unitid_replay`, North only): it makes the SC360 start a new session for the UX360's identity -
highest risk (the earlier "System communication lost" was tied to UX360 session disruption). `SystemCmd`/`RC` never.

### Test procedure for the owner (North first)
1. In `stamplcnorth.yaml` substitutions add `can_tx_enabled: "true"` and `status_probe_enabled: "true"`; flash North.
2. Start the log BEFORE pressing (`esphome logs stamplcnorth.yaml`), have the UX360 screen in view.
3. Leave Status Probe Candidate at the default **2 ZONESTATE+SYSOP refresh (Remove+Get)**, press **Request Full Status (experimental)** once. Wait until about 2 minutes after boot so the automatic check has finished.
4. Expected within ~1 s: `probe reply window ... ZoneSettings (203)`, `... ZoneStatus (596)`; Bedrooms gets its temperature;
   "Status Probe" = "...: ANSWERED ...". Watch the UX360 for 1-2 min: zone values must keep updating, no "communication lost".
5. If no answer: the board re-sends the GetProfile once; if the UX360 then looks frozen, press with candidate **4** (after 30 s)
   or restart the UX360. Send the log either way.
6. Only after 1 works on North: South (UX360 09.04) the same way. Then revert `status_probe_enabled` / `can_tx_enabled` as wanted.

### Placeholder temperature (opt-in, `zone_temp_placeholder`, default "false")
With "true", a card with NO temperature (no live, no saved value) shows its active setpoint (heat -> Hsp, cool -> Csp, else the
midpoint) so the thermostat card draws a number instead of "Heat". Not recommended: it is not a measurement, HA records it as
the zone's current temperature (history, statistics, automations comparing temperature to setpoint would see "at setpoint"),
and it hides the real problem. The zone action never uses it. Prefer the probe; the saved temperature (v8.15) covers reboots
once a real value has been seen.

### Other notes
- "CAN Safety" and "Zone N Status" are published once ~2-10 s after boot (before the log client attaches) and then only on
  change, so they rarely appear in captured logs; read them in HA.
- Host tests: probe message lists, RemoveProfile frames byte-exact vs the UX360's (16:49:29), gates/rate limit, answer
  detection with the real 16:49:44 ZoneSettings/ZoneStatus/SystemOpStatus, Get re-send, placeholder. `esphome config` and
  `esphome compile` pass for both boards (ESPHome 2026.11.1).

## v8.16a: North test of "Request Full Status" (logs/north_v8_16_probe.log) - it worked; automatic at boot (opt-in)

### Result (North, v8.16, TX + status_probe enabled; no communication error on the UX360)
- Candidate **1 ZONESTATE refresh** was sent: `{"RemoveProfile":"ZONESTATE"}` at 19:35:27.876 CST (7 frames `C2 0A 30 00 1E ..`,
  `85 7D 00 00..`, end marker `D5`), then `{"GetProfile":"ZONESTATE"}` at 19:35:27.927 (6 frames, end marker `C5`). Both are
  byte-exact with the UX360's own Remove/Get frames (north_v8_12_cool.log 16:49:29 / 16:49:43), except the known stale-byte
  padding after the NUL. Difference: the UX360 left 14 s between its Remove and its Get; we left ~50 ms, and it worked.
- SC360 answer: full ZoneSettings (203 bytes) at +0.3 s, full ZoneStatus (596 bytes) at +0.9 s, both acknowledged with Ack 200 on
  0x641. ZoneStatus has all 6 zones; zone 2 (Bedrooms): Csp 79, Hsp 71, HcStatus "1", H 71.00. Bedrooms card at 19:35:30.555:
  HEAT, Idle, 71 F, targets 71/79 - fully populated. Status Probe = "1 ZONESTATE refresh (Remove+Get): ANSWERED; 2 msg(s):
  ZoneSettings(203) ZoneStatus(596)".
- No SystemOpStatus came (it belongs to the SYSOP profile): State Source still says "mode restored" (system mode). The zone
  cards use their own ZoneMode (all 6 live), so this does not affect them.
- Side effects: no UX360 message on 0x641 (no duplicate Get, no UnitID / re-announce), no retry by the probe, no errors other
  than the harmless "took a long time for an operation" warnings (web_server 103 ms, canbus 60-99 ms during the long ZoneStatus).
- "Saved state to flash" at 19:35:57 (zone modes + setpoints). Temperatures are NOT saved yet: the temperature record waits
  2 min after the first live temperature (settle) - the log ends at 19:36:00.
- The boot fallback (GetProfile ZONESTATE/THERMOSETTINGS/INDOORSTATE) keeps going because it waits for SystemOpStatus.B; it is
  harmless (no reply).

### Automatic at boot (`status_probe_on_boot`, default "true" since v8.17g)
`status_probe_on_boot` defaults to "true", but the automatic refresh still runs only when `status_probe_enabled` AND
`can_tx_enabled` are both "true". Those two defaults remain "false". Set `status_probe_on_boot: "false"` in a board file to
turn off only the automatic refresh.

The board sends candidate **2 ZONESTATE+SYSOP refresh (Remove+Get)** at most once per boot, regardless of the value chosen in
**Status Probe Candidate**: RemoveProfile ZONESTATE, RemoveProfile SYSOP, GetProfile ZONESTATE, GetProfile SYSOP.

- Check: not needed if at least one of this board's zones (`status_probe_zones`: North 2, South 3) has a live mode or setpoint
  AND a live `SystemOpStatus.B` (the system mode) has arrived. If either is missing, the refresh is due. Restored values do not
  count as live. Once both have been seen together, the boot check ends for that boot.
- Timing: at least `status_probe_boot_after_s` (30) seconds after our boot SYSOP request, and after the fallback GetProfile
  sequence. With the defaults and no replies, the fallback sends at 30, 45, 60 and 75 s after the boot request; the refresh
  waits `fallback_gap_s` (15) more seconds after the last one and for its verdict, so it fires about 90 s after the boot request
  (about 110 s after power-on if the boot request went out at 20 s). If `fallback_requests` is "false", it fires after
  `status_probe_boot_after_s`.
- It runs after the fallback because plain GetProfile requests do not remove a subscription and may recover the state without
  disturbing the UX360.
- It waits while a UX360 UnitID was seen in the last 10 s, while another probe is active or less than 30 s old, and while CAN
  messages are still queued. If the CAN bus is not OK when it becomes due, it is skipped for this boot.
- While any probe is active, fallback requests and SYSOP retries pause. After the automatic refresh, no further fallback
  requests are sent in that boot.
- Only one automatic refresh per boot: every RemoveProfile briefly interrupts the subscription shared with the UX360, and one
  candidate 2 refresh restored live status on both boards on 12/29/2026. If the expected answer is missing after
  `status_probe_window_s` (6 s), the existing probe watcher re-sends only the two GetProfile requests, once.
- "Status Probe" shows "auto-sent at boot: 2 ZONESTATE+SYSOP refresh (Remove+Get) - watching", then the result.

### South plan (UX360 09.04, historical v8.16a)
No RemoveProfile has ever been seen from the South UX360, so the SC360 09.04 behaviour is unproven. Test manually first:
flash South with `status_probe_enabled: "true"` and `can_tx_enabled: "true"` for the test (revert both afterwards), logger running, press once with candidate 1, capture 2-3 min, check the UX360 screen.
Only if it answers and the UX360 stays fine, enable `status_probe_on_boot`.
Update 12/29/2026: a manual candidate 2 restored live status on both North and South running v8.17f.

## v8.16b: South probe test (logs/south_v8_16_probe.log) and North candidate 2 (logs/north_v8_16_probe_c2.log)

### South (UX360 09.04), v8.16a, TX on, status_probe_enabled on
- Firmware 8.16a. The probe WAS sent: 19:59:32.124 CST "Request Full Status: sending candidate '1 ZONESTATE refresh'",
  RemoveProfile ZONESTATE (7 frames, 19:59:32.315) + GetProfile ZONESTATE (6 frames, 19:59:32.356); 19:59:39.079 the retry
  GetProfile ZONESTATE. Frames are the same as North's (header C2 0A 30 00, native framing). Status Probe = "1 ZONESTATE
  refresh (Remove+Get): no expected answer; 0 msg(s); GetProfile re-sent". No automatic boot probe ran (status_probe_on_boot false).
- No Ack on 0x641 at all in the whole log (older South logs have many Ack 200 frames). After every one of our transmissions the
  0x641 log shows one `C1 00 00 00 00 00 00 00` frame 5-30 ms later; C1 is not a valid end marker of our messages (our end markers
  are C5/D5/CD) - probably a mangled echo of our own end marker.
- 0x649: 4 messages, each = HDR `C2 0A 30 00 9C 00 00 00` (declared 156 bytes) then, 0.5 s later, ONE frame `80 0A 30 00 00 00 04 05`
  (no middle frames, no end marker). A valid 155-byte ZoneSettings on South (v7.log 11:02:49) is the same header followed by
  ~22 middle frames and FIN `97 7D ...`. So these are not valid SC360 JSON messages (0 "msg ok", "CAN JSON Messages" 0).
  The same HDR/FIN pair pattern is in north_modeoff.log 14:33:13-15 (before the UX360 re-announce) - origin unknown.
- "entered error-active" 19:59:32.384 right after the probe (the controller had been in an error state before).
- Conclusion: our board receives almost nothing valid from the South bus and nothing acknowledges our frames: it looks like a bus
  problem on South (receive path / wiring / termination / bitrate), not a profile-name or CAN-ID difference. South's UX360 uses
  the same IDs 0x641/0x649 and the same profile names (THERMOSETTINGS ... ZONESTATE, SYSOP, ODSTATE) and sends UnitID x3 before the
  SC360's full dump (older logs v8.log, v8_3.log). No per-board profile substitution was added.
- South saved state: "zone modes live 0 restored 6; setpoints live 0 restored 0" - no setpoints saved, hence no setpoint handles.

### North candidate 2 (ZONESTATE+SYSOP)
- 20:06:21.9 CST: 4 messages queued back to back. Only msg 1 (RemoveProfile ZONESTATE) was sent. Msg 2 lost 2 frames, msgs 3 and 4
  lost all 6 frames ("send to standard id=0x641 failed with error 2"), then "Bus off" 20:06:22.170, cleared 20:06:23.176.
- 20:06:28.3 the probe re-sent GetProfile ZONESTATE and SYSOP (ok); SC360 answered ZoneSettings (203) +0.3 s and ZoneStatus (596)
  +0.8 s. No SystemOpStatus. Status Probe = "no expected answer; 2 msg(s): ZoneSettings(203) ZoneStatus(596); GetProfile re-sent".
- System mode was already "mode live" since the UX360 re-announce at 20:04:18 (UnitID), i.e. before the press.
- Cause of the bus-off: the quiet-bus wait only looked at RECEIVED 0x641/0x649 frames, not at our own TX, so queued messages
  followed each other ~11 ms apart. v8.16b: our own transmission now counts as bus activity, so the next queued message waits
  can_tx_quiet_ms (150 ms). Candidate 2 is NOT recommended as default or boot candidate (4 messages, bus-off risk, no SYSOP answer).
- Timing: fallback 4/4 GetProfile ODSTATE 19:59:32.080; probe RemoveProfile 19:59:32.315 and GetProfile 19:59:32.356 (5 ms after the RemoveProfile finished).
  North's successful candidate 1 had the same 10-50 ms spacing and still got its answer, so spacing does not explain the South result (South showed no
  send failures and no bus-off). The v8.16b fix (150 ms after our own TX) does not apply to South's problem.

## v8.16b South follow-up (logs/south_v8_16b_probe.log, 20:25-20:27 CST, no code change)
Same result as v8.16a: probe sent (20:26:46, Remove+Get ZONESTATE, 13 frames, TX ok), no answer, "CAN JSON Messages 0", "Dropped 0", "Frames Ignored 9", boot SYSOP + all four fallbacks "NO REPLY".
This flash had can_raw_log OFF (only 1 trane_raw line), so the C1/Ack/HDR-FIN pattern cannot be checked in it.
- Our RX works: 0x380/0x387/0x38F/0x490 data keeps arriving at the old rate; TX is accepted (no bus-off, "queued ok", 12 calls, blocked 0); TWAI/canbus block, pins, bitrate and queue lengths are identical to v8.4 except the substitution for pins/mode (same values 42/43/NORMAL).
- v8.14+ (boot hold, safe stop, GPIO42 handling) is not the cause: the same v8.16/8.16a code gets full dumps on North (19:35, 20:04, 20:06) and South's own saved state is time-stamped ~18:03 (right after the v8.15a flash), i.e. South had live data on v8.15a.
- The same "no answer" state is already in South's v8.4 log (12:36-12:38, before v8.14): our GetProfile SYSOP got `C1` (+ the Ack for the first 3) and later `C1` only; no UX360 UnitID followed. README v8.13 A counted 6 of 14 boots without a UX360 re-announce.
- 0x649 `C2 0A 30 00 9C` (156 B = South ZoneSettings 155 B + NUL) followed 0.5 s later by `80 0A 30 00 00 00 04 05`, 4 times at 0.52 s, is the SC360 starting a message and giving up (no middle frames); the same pair (declared 45 B) is in north_modeoff.log 14:33:13 and was followed 5 s later by the UX360 UnitID (session restart). So it looks like the SC360 trying to push to a UX360 that is not listening - not a truncated frame on our side.
- Acks on 0x641 are not a reliable "SC360 acks our GetProfile" signal: in the working South boot (v8_4_bw20) our GetProfile at 12:47:29 got no C1 and no Ack; the dump started only when the UX360 re-announced (12:47:38).
Hypotheses, ranked: (1) South SC360/UX360 session is stuck/not responding (needs a UX360 re-announce); (2) intermittent boot-time disturbance (README v8.13 A) put it there; (3) UX360 FW 09.04 - unlikely as the only cause: the same 09.04 gave full dumps in v7..v8_4_bw20; (4) our firmware - no evidence.
Decisive test: power-cycle the South UX360 + SC360 (or its breaker, ~10 s) with can_raw_log "true" and the board running, and watch for UnitID x3 + dump. Dump arrives = firmware fine; no dump = look at the UX360 screen / bus wiring.

## v8.16c: SystemOpStatus.A vs .B (South "System Op Status A" = "D"), Zone Status C = "relieving air"
Logs: logs/south_v8_16b_recovered.log (20:52-20:53 CST), logs/north_v8_16b.log (20:49-20:50 CST), both v8.16b.
- Neither log contains a SystemOpStatus message ("Last JSON 649" only shows ZoneSettings / ZoneStatus / OdStatus / IndoorStatus),
  so the "D" the owner sees on South's "System Op Status A" is the last value that sensor received (it keeps its value).
- Full SystemOpStatus examples from older logs: {"A":"D","B":"A","C":"--","D":"0","E":"45.00"} (South v7..v8_4_bw20), {"A":"A","B":"A","C":"HP Stage 1","D":"31"}
  (North 14:33:30), {"A":"E","C":"--"} then {"A":"D","C":"--"} (North 14:37:51/54), {"A":"C","C":"--"} (North 16:27:41), {"A":"I","B":"A",..} (UX360 reboot 16:05:43).
- B is the system MODE: A heat, B cool, C off. A is the system ACTIVITY, not the mode:
  A = running (with C "HP Stage 1"), D = idle / standby (C "--"; zone HcStatus "1" idle), E = short end-of-cycle phase (~2 s, both zones HcStatus "4"),
  C = system off, I = startup after a UX360 reboot. South D with all zones idle and zone modes 2 (heat) = idle in heat mode. This is consistent in every occurrence found.
- Display: "System Op Status A" is a diagnostic text sensor that shows the raw code; it does not feed the mode. The mode comes only from B; if B is unknown/other code
  the parser leaves g_sys known mode unchanged (and the cards use their own ZoneMode). Change: an unknown B code was published as the bare letter on "System Mode";
  it now shows "unknown (code X)" (helper sysop_mode_text in trane_json.h).
- Zone N Status: HcStatus C now reads "relieving air" (was "relieving air? (probable, code C)"); confirmed on North 12/9 (UX360 "Relieving air", zone 2 calling "3").
- Tests: host tests pass (new cases for sysop_mode_from_code / sysop_mode_text / sysop_activity_text / "relieving air"); North and South compile.
  can_tx_enabled stays "false".

## v8.17: SC360 alarms, alarm/stale entities (Part of the 12/10 work; nothing flashed yet)
Version string "8.17" (esphome.project.version). `can_tx_enabled` is still "false" in the shipped source (the shipped board files do not override it).

### Alarm format (from every log in logs/, both boards: 12 Update + 9 Deleted messages)
```
{"ActiveAlarms":{"Update":{"1796842056.000":{"AlarmId":"SOP 004.00","Origin":"SERIAL0001","Reported":"1796842056","Level":"2","B":"1"},
                           "1796842056.001":{"AlarmId":"SOP 004.02","Origin":"SERIAL0001","Reported":"1796842056","Level":"2","B":"1"}}}}
{"ActiveAlarms":{"Deleted":["1796842056.000","1796842056.001"]}}
{"ActiveAlarms":{"Update":{}}}
```
* Map key = `Reported` + "." + a 3-digit index (.000, .001). The later `Deleted` list names the same keys.
* `AlarmId` "SOP 004.00" and "SOP 004.02": always together, in all 11 events (10 logs; v7 has two). No other AlarmId anywhere in the logs.
* `Origin` = the unit serial: SERIAL0001 (South) and SERIAL0002 (North).
* `Reported` = unix epoch seconds, matches wall clock (1796835762 = 12/9 11:02:42 CST = when the log was captured). `Level` = "2" every time. `B` = "1" in all 11 Updates; there is NO message with a different B and no "0"/cleared form, so B does not tell active from cleared.
* The clear is the separate `Deleted` list. In 9 events a Deleted message is in the log, 2.5-25 s after the Update (v7 2.7 s and 10.6 s, v8 11 s, v8_1 18.5 s, v8_2 3 s, v8_3 11 s, north_modeoff 25 s, north_v8_14_flash1 2.8 s, north_v8_16_probe_c2 2.5 s). The other two events (north_v8_10, v8_4_bw20) have no Deleted line in the log (log cut off or line not captured), so a clear is not proven for them.
* `{"ActiveAlarms":{"Update":{}}}` appears once (north_ux360_reboot.log 16:05:25, after the UX360 reboot): "no alarms" snapshot, treated as "all cleared".
* Origin: SERIAL0001 = South (v7..v8_4_bw20 logs), SERIAL0002 = North (north_* logs).
* Timing vs the first log line (= when the log capture started, which was at or right after a board boot/flash/connect; times CST 12/9): the alarm `Reported` time is 12-17 s after the first line in 9 of 11 events (v7 12 s, v8 13 s, v8_1 16 s, v8_2 14 s, v8_3 14 s, v8_4_bw20 17 s, north_modeoff 17 s, north_v8_10 12 s, north_v8_14_flash1 14 s); north_v8_16_probe_c2 is 42 s after, and v7 has a second event at 11:03:47 (77 s after the first line, 65 s after the first alarm). The Update message reaches the ESP 4-8 s after `Reported` (typically 12-25 s after the first log line).
* 17 of the 28 logs contain no ActiveAlarms message at all (e.g. v8_4, north_v8_4/6/8, which still have 8-40 mentions of 0x649). So SOP 004 is not on every boot/connect. Only the empty Update was seen after the UX360 reboot test.
* Reading (inference, not decoded): SOP 004.00/.02 level 2 happen in the first ~15 s after a connect/boot of our board and clear within seconds; nothing in the logs says what the SOP code means. "Trane Alarm Count" will show if they also appear WITHOUT a board boot (count > 0 while uptime is long) or at other times.

### New entities (device "<North|South> Trane Controller"; predicted HA ids: `<domain>.attic_<north|south>_trane_controller_<name>`)
| Name | Type | Notes |
|---|---|---|
| Trane Last Alarm | text sensor | "SOP 004.02 L2" (id + " L" + level). Keeps its value after a clear. unknown until the first alarm since boot |
| Trane Last Alarm Level | sensor | 2 |
| Trane Last Alarm Origin | text sensor (diagnostic) | unit serial |
| Trane Last Alarm Time | text sensor, device_class timestamp (diagnostic) | ISO 8601 UTC of `Reported`; a text sensor because a float sensor cannot hold an epoch exactly |
| Trane Alarm Count | sensor, total_increasing (diagnostic) | alarm entries received since boot (a typical event = 2: SOP 004.00 + SOP 004.02). Not decremented by a clear |
| Trane Alarm Active | binary_sensor, problem (diagnostic) | see alarm_active_mode below |
| Trane Data Stale | binary_sensor, problem (diagnostic) | see below |
| Trane Data Age | sensor, min (diagnostic) | minutes since the last complete 0x641/0x649 JSON message; unknown before the first one |

Substitutions (defaults in stamplc-base.yaml, override in a board file): `alarm_active_mode` "cleared", `alarm_active_window_min` "60", `stale_after_min` "720", `stale_boot_grace_min` "5".
* `alarm_active_mode: "cleared"` (default): Alarm Active is on while an alarm was received and not yet listed in a `Deleted` message (or "no active alarms" Update), but never longer than `alarm_active_window_min` after the last Update (guard against a missed Deleted). Because B never changes and the clear is the Deleted message, this is the protocol state; with today's traffic it is on for ~3-25 s at a board boot that raises the alarm (up to the 60 min window if the Deleted message is missed).
* `alarm_active_mode: "window"`: on for `alarm_active_window_min` (60) after ANY alarm Update, cleared or not (use it if you want an alarm to stay visible for an hour).
* Each alarm message also logs one INFO line `trane_alarm: ActiveAlarms: ...`.

### Trane Data Stale: why the default is 720 min, not 10
HA statistics of `CAN JSON Messages` (5-minute buckets, 12/9 20:00 - 12/10 12:45) show the JSON traffic is event driven, not periodic: North had a 120 min stretch with 0 complete messages (12/10 01:20-03:15), South 70 min (12/9 22:35) and has had NONE since 12/10 10:06 (2.5 h and counting at 12:45), while its raw frames (outdoor temp, pressure, supply air temp) kept updating and CAN Bus OK stayed on. Hourly counts at night are 0-4. A 10 minute window would be on most of the day. 720 min (12 h) has not been exceeded in the data available (about 1.5 days of counters); lower it only after watching "Trane Data Age" for a while.
`Trane Data Stale` is on when (a) no complete 0x641/0x649 message since boot and uptime >= `stale_boot_grace_min` (5; first messages normally arrive 12-48 s after boot) - this is the stuck-session case of 12/9 evening, (b) the CAN bus is silent (CAN Bus OK off) after data had arrived, or (c) the last message is older than `stale_after_min`.

### Tests
`hosttest/test.cpp` (build: `g++ -std=c++17 -I. -I../custom_components/trane_zone -o test test.cpp`, run in hosttest/) gained: alarm parser on the brief's v7 message; all 11 real Updates (2 alarms, level 2, B "1", both serials, key = Reported.index) + the empty Update; all 9 real Deleted messages; the AlarmTracker on a real v8_3 Update/Deleted pair (count, last alarm text, active in both modes, window edge, clear keeps "last"), missed-Deleted expiry, millis() wrap, truncated/garbage input, B "0"/level 3/missing level; data_stale (grace, bus, window edges, the 12/10 South 159 min idle shown as fine at 720 and a false alarm at 10, wrap), data_age_min. Real messages: hosttest/real_alarms.h (copied from logs/). Result: all host tests pass; `esphome config` valid and `esphome compile` OK for stamplcnorth and stamplcsouth (only the pre-existing ESPHome warnings; RAM 35.9 %, flash 28.5 %).
Changed vs v8.16c: config/stamplc-base.yaml (version, 4 substitutions, 2 note_json_complete() hooks, alarm tracker block, 8 entities), custom_components/trane_zone/trane_json.h (alarm parser/tracker, data_stale), hosttest/test.cpp, hosttest/real_alarms.h (new), README.md, template.diff. Not tested on hardware.

## v8.17c: IDF 6.1 build fix + two diagnostic version sensors (12/18/2026)
* `custom_components/trane_zone/can_safety.h`: ESP-IDF 6.x (ESPHome 2026.12.1 uses 6.1.1) moved `soc/twai_periph.h` to `hal/twai_periph.h` and renamed `twai_controller_periph_signals.controllers[0].tx_sig` to `twai_periph_signals[0].tx_sig`. The header and name are now chosen with `__has_include`, so it builds on ESPHome 2026.11.x (IDF 5.5) and 2026.12.1 (IDF 6.1.1). Same signal value (TWAI_TX_IDX = 116 on the ESP32-S3). This fix was first shipped in the zip named `esphome_trane_v8_17b.zip`, whose version string still said "8.17a".
* New diagnostic text sensors on the main StampPLC device (no `device_id`, next to "CAN Safety" / "Reset Reason"):
  * "StampPLC Config Version" (`text_sensor..._stamplc_config_version`): substitution `stamplc_config_version`, "8.17c".
  * "Trane Firmware Version" (`text_sensor..._trane_firmware_version`): substitution `trane_firmware_version`, default "unknown" in stamplc-base.yaml; North board file sets "v12", South "v9".
* `esphome.project.version` "8.17c". `can_tx_enabled` stays "false".
* Verified: `esphome config` and `esphome compile` OK for stamplcnorth and stamplcsouth with ESPHome 2026.12.1 / ESP-IDF 6.1.1 (only the existing warnings). Not flashed.

## v8.17d: "Trane Firmware Version" read live from the Trane (12/18/2026)
* The hardcoded `trane_firmware_version` substitution ("v12" North / "v9" South, added in 8.17c) is removed from stamplc-base.yaml and both board files.
* The diagnostic text sensor "Trane Firmware Version" (main StampPLC device, `update_interval: never`, no lambda) is now published with the same value as the SC360 "Config Version" (`VersionDetails.ConfigPropertiesVersion` on 0x649). This is the only place `config_version` is published, and there is no restored value (template text sensors are not saved to flash), so it stays `unknown` until a live VersionDetails message arrives.
* Value seen in the logs: North `12.2.0`; South `80` (logs v7, v8..v8_4_bw20 and southlog, e.g. 11:02:51 on 12/9). So South shows "80" whenever its SC360 sends VersionDetails, and `unknown` only while it sends none.
* `esphome.project.version` and `stamplc_config_version` = "8.17d". `can_tx_enabled` stays "false".
* Verified: `esphome config` and `esphome compile` OK for stamplcnorth and stamplcsouth on ESPHome 2026.12.1 / ESP-IDF 6.1.1. Not flashed.

## v8.17e: Zone status "waiting to start" for HcStatus "A" (12/29/2026)
* `custom_components/trane_zone/trane_json.h`: `zone_status_text()` now shows `waiting to start` for `ZoneStatus.N.HcStatus` "A" (previously `unknown (code A)`). In the HA history this is the pre-start state, usually ending about 5 minutes after the compressor stopped. Display only; `zone_call_from_hcstatus()` is unchanged.
* `esphome.project.version` and `stamplc_config_version` = "8.17e". `can_tx_enabled` stays "false".
* Verified: host tests pass; `esphome config` and `esphome compile` OK for stamplcnorth and stamplcsouth on ESPHome 2026.12.3 / ESP-IDF 6.1.1, with no build fixes needed. Not flashed.

## v8.17f: remove old 0x283 indoor temperature sensors and legacy alarm slots (12/29/2026)
* Removed Indoor Temp 1 (`indoor_temp`), Indoor Temp 2 (`indoor_temp2`), the 0x283 decoder, and the unused Trace 0x283 (Indoor Temps) sensor (`trace_283`). 0x283 remains in the known-ID list.
* The display's "Indoor" line now shows Zone 1 temperature (`zone1_temp`, °F: North or South zone), or `Indoor: --` when no finite value is available.
* Removed the five legacy Active Alarm slots and the legacy ActiveAlarms block that fed them. The v8.17 alarm tracker (Trane Last Alarm, Alarm Count, Alarm Active) and Alarm DB Version remain.
* Keeps the v8.17e `waiting to start` label for HcStatus "A".
* `esphome.project.version` and `stamplc_config_version` = "8.17f". `can_tx_enabled` stays "false".
* Verified: host tests pass; `esphome config` and `esphome compile` OK for stamplcnorth and stamplcsouth on ESPHome 2026.12.3. Not flashed.

## v8.17g: automatic boot refresh with candidate 2 (12/29/2026)
* Reuses `status_probe_on_boot` and `probe_boot_tick()`. The automatic boot probe now sends candidate 2 (ZONESTATE+SYSOP refresh)
  once per boot after the fallback GetProfile sequence, if live zone state or live SystemOpStatus.B is missing. See
  [Automatic at boot](#automatic-at-boot-status_probe_on_boot-default-true-since-v817g).
* `status_probe_on_boot` defaults to "true"; it still requires `status_probe_enabled: "true"` and `can_tx_enabled: "true"`.
* **Status Probe Candidate** starts at **2 ZONESTATE+SYSOP refresh (Remove+Get)**.
* `esphome.project.version` and `stamplc_config_version` = "8.17g". `can_tx_enabled` stays "false".
* Verified: host tests pass; `esphome config` and `esphome compile` OK for stamplcnorth and stamplcsouth on ESPHome 2026.12.3. Not flashed.

## v8.18: Zone status "auxiliary heat" for HcStatus "6" (12/30/2026)
* custom_components/trane_zone/trane_json.h: zone_status_text() shows "auxiliary heat" for ZoneStatus.N.HcStatus "6", seen when the heat pump and electric heat run together.
* zone_call_from_hcstatus() and zone_status_from_hcstatus() treat "6" as calling, like "3". The climate action therefore no longer uses the unknown-code temperature fallback for "6".
* config/stamplc-base.yaml: inferred-mode detection also treats "6" as evidence of heating, like "3". Other codes are unchanged.
* esphome.project.version and stamplc_config_version = "8.18". The base default can_tx_enabled stays "false".
* Added live/stamnorth.yaml and live/stamplcsouth.yaml, copied unchanged from the live boards saved on 12/29/2026. Keep the existing live board files when installing.
* Verified: host tests pass; esphome config and esphome compile OK for stamplcnorth and stamplcsouth on ESPHome 2026.12.3. Live board overrides also pass esphome config. Not flashed.
