# StampPLC Trane UX360 / SC360 reader (ESPHome)

ESPHome firmware for **M5Stack StampPLC** boards (ESP32-S3) that read the CAN bus of a
**Trane ComfortLink II / UX360 thermostat + SC360 system controller**, and optionally send
setpoint and zone-mode changes back. Each zone is exposed to **Home Assistant** as a climate
entity, together with zone status, system stage, temperatures, airflow and diagnostics.

Current release: **8.18** (see [CHANGELOG.md](CHANGELOG.md)).

> **Unofficial project.** This project is not affiliated with, endorsed by or supported by
> Trane Technologies. "Trane", "ComfortLink", "UX360", "SC360" and "Nexia" are trademarks of
> their respective owners. Connecting anything to an HVAC control bus is **at your own risk**:
> a misbehaving node can disturb communication between the thermostat and the controller.
> The base package ships with CAN transmit **off** by default (see [Safety](#safety-can-transmit)).

## Acknowledgements

This project is based on [dewbot6/esphome-trane](https://github.com/dewbot6/esphome-trane) by
Andrew Snodgrass (MIT license), which was itself inspired by and structurally modeled after
[esphome-econet](https://github.com/esphome-econet/esphome-econet). The StampPLC board drivers
(`aw9523`, `lm75b`, `rx8130`) come from
[Beormund/esphome-m5stamplc](https://github.com/Beormund/esphome-m5stamplc).

## What it does

- Listens on the Trane CAN bus at **50 kbit/s** and reassembles the multi-frame JSON messages
  on CAN IDs **0x649** (system broadcast) and **0x641** (requests / writes), plus binary
  sensor frames (outdoor, supply air, refrigerant, room temperature/humidity, ...).
- Creates one **climate entity per zone** (heat / cool / off, heat and cool setpoints,
  current temperature, HVAC action), with write verification.
- Publishes per-zone status decoded from the SC360's `ZoneStatus.N.HcStatus`
  (see [docs/protocol.md](docs/protocol.md)).
- Keeps the last-known mode, setpoints and zone temperatures in flash so cards are not empty
  after a reboot, and can ask the SC360 to re-send its full status (status probe / boot refresh).
- Reports SC360 alarms (`ActiveAlarms`) and data freshness (Trane Data Stale / Data Age).
- Optionally **writes** zone setpoints and zone modes using messages byte-identical to the
  ones the UX360 itself sends. Writes only happen when CAN transmit is enabled.

It was built to replace the cloud-based Trane Nexia integration with local control.

## Hardware

| Item | Notes |
|---|---|
| Board | M5Stack **StampPLC** (ESP32-S3, 8 MB flash), one per Trane system |
| CAN transceiver | On-board **PWR-CAN** port, SIT1044 transceiver. TX = **GPIO42**, RX = **GPIO43** (from the base package comments) |
| Termination | The StampPLC has a switchable **120 Ω** termination resistor. The Trane bus already has its own termination; see [docs/troubleshooting.md](docs/troubleshooting.md#can-termination) |
| Power | In the reference installation the StampPLC has its own 24 V DIN-rail supply, separate from the thermostat's 24 VAC |
| HVAC | Trane UX360 thermostat + SC360 controller, multi-zone. Reference install: **North** (UX360 firmware 12.02, zones North + Bedrooms) and **South** (UX360 firmware 09.04, zones South + Master + Upstairs) |
| Board drivers | [Beormund/esphome-m5stamplc](https://github.com/Beormund/esphome-m5stamplc) external components (`aw9523`, `lm75b`, `rx8130`), pulled from GitHub by the base package |

![StampPLC, 24 V power supply and terminal blocks on a DIN rail](docs/images/install.jpg)

*Reference installation: an M5Stack StampPLC mounted on a DIN rail next to a 24 V DIN-rail power
supply (label reads NDR-120-24). Lever-style DIN terminal blocks are used to tap the ComfortLink II
bus wires.*

**CAN wiring to the Trane bus:** see [CAN Bus Connection](#can-bus-connection). The on-board
transceiver is not isolated.

The base package also reads three DS18B20 (1-Wire, GPIO1) temperature probes and the StampPLC's
own inputs, relays and display. See [docs/board-io.md](docs/board-io.md) for the pins and how to adapt or remove them.

### CAN Bus Connection

Tap the four-wire ComfortLink II bus at the SC360, the air handler, or any accessible point in
the daisy chain. Trane labels the bus terminals **R**, **DH**, **DL** and **B**:

| Trane terminal | Usual wire colour | Signal | Connect to |
|---|---|---|---|
| **R** | Red | 24 VAC system power | Not needed when the StampPLC has its own 24 VDC supply (see Power below) |
| **DH** | White | CAN High | StampPLC CAN **H** |
| **DL** | Green | CAN Low | StampPLC CAN **L** |
| **B** | Blue | Common / ground | Common reference (see note) |

The terminal names are Trane's. The colours are the usual thermostat-cable convention, not a
guarantee: always go by the terminal labels and check your own cable. The signal table follows the
[dewbot6/esphome-trane](https://github.com/dewbot6/esphome-trane) README (24VAC, H, L, GND).

**Before connecting, with all HVAC power off**, measure the resistance between DH and DL. A bus
that is already terminated at both ends reads about **60 Ω**, so leave the StampPLC's switchable
120 Ω CAN termination **off** for a mid-bus tap. Only turn it on if your tap is at the physical
end of the bus and the reading shows a missing terminator (about 120 Ω or open).

**Ground note:** the upstream notes share B (ground) with the ESP so the CAN transceiver has a
common reference. The StampPLC transceiver is not isolated; decide this for your installation and
check M5Stack's StampPLC documentation.

> The bus runs at **50 kbps**. This is configured in the YAML (`bit_rate: 50kbps`) — do not change it.

On the StampPLC, the CAN pins are set in `packages/stamplc-base.yaml`:
`can_tx_gpio: "42"` and `can_rx_gpio: "43"` (comment there: "StampPLC PWR-CAN pins
(SIT1044QTK/3: TXD <- G42 via 100R, RXD -> G43 via 100R; STB is tied to GND on the board)").
The terminal layout of the StampPLC PWR-CAN connector is not documented here; use M5Stack's
StampPLC pinout for which screw terminal is H, L and ground.

**Power:** the upstream project powers its AtomS3 from R (24 VAC) through a 24VAC→5VDC converter. The
reference StampPLC installation uses its own 24 V DIN-rail supply, separate from the thermostat's
24 VAC, and leaves the bus's red wire unconnected at the StampPLC bus connector. Power the
StampPLC only as M5Stack specifies for the StampPLC; do not assume the upstream power wiring
applies to it.

## Repository layout

```
components/trane_zone/   ESPHome custom component (climate platform, CAN JSON reassembly/encoding, CAN safety)
packages/                stamplc-base.yaml (shared board config) and stamplc-zone.yaml (one zone, included once per zone)
examples/                North and South board files that pull packages + component from GitHub at a tag
examples/local/          same board files, using the local checkout instead of GitHub
tests/                   host unit tests (plain C++ compiler, no hardware)
docs/                    protocol notes, substitutions, firmware 9 vs 12, flashing, troubleshooting
docs/release-notes-history.md   the original development notes (v1 - 8.18), kept for reference
```

ESPHome looks for git-sourced external components in a top-level `components/` folder, which is
why the component lives there instead of `custom_components/`.

## Quick start

1. Copy `examples/stamnorth.yaml` or `examples/stamplcsouth.yaml` into your ESPHome config
   folder (`/config/esphome` in the Home Assistant ESPHome add-on).
2. Set `trane_ref` to the release you want (for example `v8.19`). The component and every package
   use `${trane_ref}`, so updating later means changing only that one line.
3. Copy `secrets.yaml.example` to `secrets.yaml` next to the board file and fill in your own
   values. Never commit `secrets.yaml`.
4. Adjust the board substitutions: `device_name`, `friendly_name`, `zone_label`, the DS18B20
   addresses `ds1_address`..`ds3_address`, the zones, and `status_probe_zones` (number of zones).
5. In the ESPHome dashboard: **Validate**, then **Install**.

Minimal board file (3-zone South, matches [examples/stamplcsouth.yaml](examples/stamplcsouth.yaml)):

```yaml
substitutions:
  trane_ref: "v8.19"                  # release tag: the only line to change when updating
  device_name: "stamplcsouth"
  friendly_name: "Trane StamSouth"
  zone_label: "South"
  status_probe_zones: "3"
  ds1_address: "0x0000000000000000"   # your DS18B20 addresses
  ds2_address: "0x0000000000000000"
  ds3_address: "0x0000000000000000"

  wifi_ssid: !secret wifi_ssid
  wifi_password: !secret wifi_password
  fallback_password: !secret fallback_pass
  api_encryption_key: !secret stamplcsouth_api_key
  ota_password: !secret stamplcsouth_ota_password

external_components:
  - source: github://DW-23/trane-stampplc@${trane_ref}
    components: [trane_zone]
    refresh: never

packages:
  base:
    url: https://github.com/DW-23/trane-stampplc
    files: [packages/stamplc-base.yaml]
    ref: ${trane_ref}
    refresh: never
  zone1:
    url: https://github.com/DW-23/trane-stampplc
    files:
      - path: packages/stamplc-zone.yaml
        vars: { zone_num: "1", zone_name: "South" }
    ref: ${trane_ref}
    refresh: never
  zone2:
    url: https://github.com/DW-23/trane-stampplc
    files:
      - path: packages/stamplc-zone.yaml
        vars: { zone_num: "2", zone_name: "Master" }
    ref: ${trane_ref}
    refresh: never
  zone3:
    url: https://github.com/DW-23/trane-stampplc
    files:
      - path: packages/stamplc-zone.yaml
        vars: { zone_num: "3", zone_name: "Upstairs" }
    ref: ${trane_ref}
    refresh: never
```

For a 2-zone system, just omit `zone3` (and remove `status_probe_zones` or set it to "2", its default), and use that system's device and zone names. See [examples/stamnorth.yaml](examples/stamnorth.yaml).

Notes:

- A package loaded from GitHub cannot use `!secret`, so the base package reads the Wi-Fi and
  fallback-hotspot credentials from the substitutions `wifi_ssid`, `wifi_password` and
  `fallback_password`, which the board file sets from `!secret`.
- If the repository is **private**, ESPHome cannot download it without credentials. Use a local
  checkout (`examples/local/`) or the git `username`/`password` options of remote packages.
- To update, change the tag in all places and reinstall. See [docs/flashing.md](docs/flashing.md).

## Safety: CAN transmit

`can_tx_enabled` defaults to **"false"** in `packages/stamplc-base.yaml`: the board only
listens and decodes, and setpoint/mode changes from Home Assistant are not sent. The separate
`can_request_state` setting (default `"true"`) still allows the read-only boot
`{"GetProfile":"SYSOP"}` request and its retries while `can_tx_enabled` is `"false"`; it never
allows writes.

Setting `can_tx_enabled: "true"` in a board file allows the board to transmit:

- the boot `GetProfile` request and its retries, and the fallback `GetProfile` requests,
- setpoint writes (`SpOverride` Put) and zone-mode writes (`ZoneSettings` Put) from the climate entities,
- the status probe ("Request Full Status (experimental)") and the automatic boot refresh,
  which also need `status_probe_enabled: "true"`.

The reference installation runs both boards with `can_tx_enabled: "true"` and
`status_probe_enabled: "true"` (see `examples/`). Early logs showed bus-off / error-passive
events right after a badly framed transmit; release 8.0 introduced the native framing and a
quiet-bus wait to avoid this.

## Home Assistant entities

Entity names use the zone label (`North`/`South`) and zone names from the board file. Home
Assistant prefixes entity names with the device name, e.g. "North Trane Thermostat".

**Per zone** (`packages/stamplc-zone.yaml`, device "<label> Trane Thermostat"):

| Entity | Type |
|---|---|
| `<Zone> Zone` | climate |
| `<Zone> Zone Temp`, `Heat Setpoint <Zone> Zone`, `Cool Setpoint <Zone> Zone` | sensor (°F) |
| `Zone N Airflow`, `Zone N Demand Pct` | sensor |
| `Zone N State`, `Zone N HC Status`, `Zone N Status`, `Zone N Mode Code` | text sensor |
| `<Zone> Zone Write Status` | text sensor |

**Per board** (`packages/stamplc-base.yaml`), grouped into child devices
"<label> Trane Thermostat", "<label> Trane Controller", "<label> Trane Air Handler",
"<label> Trane Heat Pump", "<label> Trane Can Trace", "<label> Remote Temp Sensor 1/2":

- System: System Mode, System Demand Stage, System Demand Percent, System Op Status A / D / F,
  Zone Mode, HC Status, HVAC Action Reason, State Source, Schedule Enabled, Setpoint Source,
  Hold Text, Zone 1..6 Name.
- Thermostat: Indoor Humidity, Unit Model, Unit Serial, Unit Firmware.
- Air handler: Supply Air Temp, Heat Exchanger Temp, Indoor Blower Speed, Indoor Unit State,
  Supply Air Fault, Duct Static Pressure, Hum Control, Humidifier / Dehumidifier / Ventilator Status.
- Heat pump: Outdoor Coil Temp, Outdoor Air Temp, Discharge Temp, Suction Temp,
  Refrigerant Pressure, Compressor Demand, Compressor Frequency, Refrig Sensor B, OD Fault Code.
- Controller / diagnostics: SC360 Outdoor Temp, Temp Sensor 1..3, Config Version,
  Alarm DB Version, Trane Firmware Version (live from the SC360 `VersionDetails`),
  Trane Last Alarm (+ Level, Origin, Time), Trane Alarm Count, Trane Alarm Active,
  Trane Data Stale, Trane Data Age, CAN Bus OK, CAN JSON Messages, CAN JSON Dropped,
  CAN Frames Ignored, CAN Last TX, Last JSON 649, Last JSON 641, Fallback Requests,
  UnitID Replay, Last 0x490 Frame, Status Probe, CAN Safety, StampPLC Config Version, Reset Reason.
- Controls: Request Full Status (experimental) button, Status Probe Candidate select,
  "<label> Trane Restart", "<label> Trane Safe Mode Boot", Enable CAN Trace.
- [Board hardware](docs/board-io.md): relays 1-4, inputs, buttons A-C, leak sensors,
  iWave-R alarm, DS18B20 attic / return / duct temperatures, INA226 power, LM75B temperature.

The API also keeps the legacy actions `esphome.<device>_set_temperature` and
`esphome.<device>_set_mode`, routed through the zone-1 climate entity.

## Documentation

- [docs/protocol.md](docs/protocol.md) - CAN IDs, JSON messages, HcStatus code table
- [docs/status-probe.md](docs/status-probe.md) - status probe and automatic boot refresh (8.17g)
- [docs/board-io.md](docs/board-io.md) - non-CAN hardware: inputs, leak sensors, relays, temperatures and display
- [docs/substitutions.md](docs/substitutions.md) - all substitutions, defaults and meaning
- [docs/firmware-9-vs-12.md](docs/firmware-9-vs-12.md) - differences between UX360 firmware 09.04 and 12.02
- [docs/flashing.md](docs/flashing.md) - flashing and updating
- [docs/troubleshooting.md](docs/troubleshooting.md)
- [tests/README.md](tests/README.md) - running the host tests
- [CHANGELOG.md](CHANGELOG.md)

## License

MIT. See [LICENSE](LICENSE). It keeps the copyright notice of the upstream project
(Andrew Snodgrass) and adds David Wilson's.
