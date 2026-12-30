# UX360 firmware 09.04 vs 12.02

Reference installation: **North** runs UX360 firmware **12.02**, **South** runs **09.04**.
According to Trane (as reported by the owner), firmware 12 is a slow rollout that was not sent to
all devices. The same StampPLC firmware runs on both boards; there is no per-firmware switch.

## Same on both

- CAN framing, CAN IDs and JSON message types and fields (development notes, "v12 vs 09.04").
- HcStatus code `6` (auxiliary heat) was seen on both systems (Dec 30, 2026).
- The candidate 2 status refresh restored live status on both boards (Dec 29, 2026).

## Differences found

| Topic | North (12.02) | South (09.04) |
|---|---|---|
| Zones | 2 (North, Bedrooms); board sets nothing, `status_probe_zones` default `"2"` | 3 (South, Master, Upstairs); board sets `status_probe_zones: "3"` |
| "Trane Firmware Version" (live `VersionDetails.ConfigPropertiesVersion`) | `12.2.0` | `80` in the captured logs (not `09.04`) |
| `UnitID` at the start of a boot burst | Not seen in the first North log (4 min) | Sent on 0x641 at the start of every boot burst in the early logs |
| Stuck session | - | South was seen in a state where the SC360 answered no requests and sent only abandoned 0x649 header/final frame pairs. A full HVAC power cycle fixed it on Dec 9; on Dec 10 using the South UX360 panel cleared it. Judged not caused by the StampPLC firmware |

## Open / uncertain

- Whether the missing full-state burst seen on the first North flash was a firmware 12 change or
  simply a thermostat that did not restart during that log was left open in the notes; later
  releases (saved state, fallback requests, status probe) address the symptom on both boards.
- South is planned to be upgraded to firmware 12 by a service call. After that, re-check the
  points above.
