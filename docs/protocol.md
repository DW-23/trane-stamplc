# Protocol notes

Everything here comes from the source in this repository and the development notes in
[release-notes-history.md](release-notes-history.md). The protocol is not publicly documented by
Trane; meanings marked *inferred* were deduced from captured traffic and timing.

## Bus

- CAN, **50 kbit/s**, standard (11-bit) IDs. ESPHome `esp32_can` (ESP-IDF TWAI driver).
- Multi-frame JSON messages use a header frame `C2 0A 30 00 <len+1 LE16> 00 00`
  (declared length = JSON length + NUL), middle frames numbered `01`..`63`, a final frame
  `0x80 | frame count`, NUL-terminated JSON, then a zero-filled end-marker frame.
  The framing is the same on UX360 firmware 09.04 and 12.02.

## CAN IDs handled by the base package

| CAN ID | Content (as decoded) |
|---|---|
| `0x641` | JSON request / write channel: `GetProfile`, `RemoveProfile`, `SpOverride` Put (setpoints), `ZoneSettings` Put (zone mode), `UnitID` (model, serial, firmware; sent by the UX360 at startup), `Ack` |
| `0x649` | JSON broadcast channel from the SC360: `ZoneStatus`, `ZoneSettings`, `SystemOpStatus`, `OdStatus`, `IndoorStatus`, `ScheduleSettings`, `VersionDetails`, `ActiveAlarms`, ... |
| `0x308` | Supply air temperature (float) |
| `0x310` | Duct static pressure (float, inWC) |
| `0x380` | Outdoor air temperature |
| `0x381` | Suction temperature |
| `0x383` | Discharge temperature |
| `0x386` | Two floats; float 1 constant 50 °F (unknown), float 2 varies with refrigerant |
| `0x387` | Outdoor coil temperature |
| `0x38F` | Refrigerant pressure |
| `0x3D0` | Wireless remote sensors (aggregated by the SC360) |
| `0x410`, `0x430`, `0x450` | Temp Sensor 1, 2, 3 |
| `0x490` | UX360 room temperature (float, °F) + humidity (byte 4, %) |
| `0x5C9`, `0x5C1` | Unknown; raw bytes logged at DEBUG |
| any | Every frame counts as the "bus alive" heartbeat (CAN Bus OK) |

`0x283` (indoor temperatures) was decoded before 8.17f and removed because its readings did not
match real air temperatures. It is still in the known-ID list.

## JSON messages used for control

- Zone setpoints: `{"SpOverride":{"Put":{"<zone>":{"Csp":..,"Hsp":..,"HoldType":"1","Source":"1"}}}}`
  on 0x641, byte-identical to the UX360's own setpoint changes (verified against four captures).
- Zone mode: `{"ZoneSettings":{"Put":{"<zone>":{"ZoneMode":"<code>"}}}}` on 0x641.
  `0` = off, `2` = heat, `3` = cool. The UX360 "Auto" code has not been captured; Auto is disabled.
  Mode is **per zone**; one zone can be in heat while another is in cool.
- System mode: `SystemOpStatus.B` on 0x649: `A` = heat, `B` = cool, `C` = off. It is derived
  from the zones. `SystemOpStatus.A` is the system activity (`A` running, `D` idle/standby,
  `E` end of cycle, `C` system off, `I` startup after a UX360 reboot).
- The SC360 sends its full state (zones, setpoints, mode, names) mainly after a request or when
  the UX360 starts a session (`UnitID`). Otherwise mostly change updates arrive.

## ZoneStatus.N.HcStatus codes ("Zone N Status")

| Code | "Zone N Status" | Counts as calling? | Basis |
|---|---|---|---|
| `3` | calling | yes | observed: zone calling for heat |
| `6` | auxiliary heat | yes (since 8.18) | *inferred* from timing on Dec 30, 2026: all zones of a system changed 3 -> 6 in the same second the stage became `HP2+ID1` (heat pump + electric heat strips) and back to 3 when the strips stopped. Seen on South (firmware 9) and North (firmware 12). Not documented by Trane and not yet confirmed on the UX360 screen. Before 8.18 it showed `unknown (code 6)` and the zone action fell back to the temperature rule |
| `C` | relieving air | no | matched to the UX360 "Relieving air" damper state (North, Dec 9, 2026) |
| `1` | idle | no | observed |
| `4` | end of cycle | no | observed at end of cycle (SystemOpStatus.A "E") |
| `0` | zone off | no | observed when the zone is off |
| `9` | starting up | no | observed at wall-unit start |
| `A` | waiting to start | no | pre-start wait, usually ending about 5 minutes after the compressor stopped (compressor minimum off time) |
| other / unseen | `unknown (code X)` / `unknown` | falls back to the setpoint rule | |

With `zone_action_mode: "hcstatus"` (default since 8.14) the zone's heating/cooling action follows
HcStatus. An unknown or unseen code uses the setpoint rule (`zone_call_start_f` / `zone_call_stop_f`).
