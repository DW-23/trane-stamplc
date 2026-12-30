# Troubleshooting

## Zone values unknown after a reboot

The SC360 sends full state mainly after a request or a UX360 session start. Check **State Source**,
**Fallback Requests**, **Status Probe** and **CAN JSON Messages**. The automatic boot refresh needs
`status_probe_enabled: "true"` and `can_tx_enabled: "true"`. See [status-probe.md](status-probe.md).
Restored values from flash are shown until live data arrives.

## Blower and compressor unknown after a reboot

Since 8.19, "Indoor Blower Speed", "Compressor Demand" and "Compressor Frequency" show their last decoded value
once CAN traffic is seen after a reboot (`CAN Bus OK` on), until the SC360 sends a new value. Before 8.19 they stayed
unknown until the system next started, changed or stopped. They stay unknown if the bus never comes up, and they go
unknown (as before) if the bus is lost later. The log shows `Loaded last-known blower/compressor values from flash`
at boot and `Restored ... from flash` when they are published.

## Stuck session (seen on South)

Symptoms: almost no valid JSON, 0x649 messages that are only a header and a final frame, requests
not answered. In earlier cases a UX360 panel interaction or a full HVAC power cycle cleared it.
This was judged to be the Trane session, not the StampPLC firmware.

## CAN JSON Dropped climbs with every message

The framing assumption may be wrong: try `can_strict_sequence: "false"`.

## UX360 shows "communication lost" after an OTA flash

Seen on Dec 9, 2026 after an OTA, but not after a plain restart. Since 8.14 the firmware stops the
CAN controller cleanly before OTA and software reboots (`can_safe_shutdown`, default `"true"`).
Prefer the normal ESPHome OTA over the web-server upload: the web-server OTA hook runs after the
flash erase has begun.

## CAN termination

The StampPLC has a switchable 120 Ω termination resistor, and the Trane bus has its own
termination. With power off and the board's CAN connector unplugged, measure CANH-CANL on the
StampPLC side: about 120 Ω means the switch is ON. On the Trane side of the cable, about 60 Ω
means two terminations (normal), about 120 Ω means one, about 40 Ω means three.

## Trane Data Stale

The JSON traffic is event driven; healthy boards had 2-2.5 hours without a complete message, so
the default `stale_after_min` is 720. Watch **Trane Data Age** before lowering it.

## "Zone N Status" shows unknown (code X)

The code is not in the table in [protocol.md](protocol.md). Note what the system and stage were
doing at that time before assigning a meaning.

## Build problems

See the warnings listed in [flashing.md](flashing.md#build-warnings-seen). 8.17c fixed a build
failure with ESP-IDF 6.1 (`soc/twai_periph.h` moved).
