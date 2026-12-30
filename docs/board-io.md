# Board I/O (non-CAN hardware)

This page describes the hardware, other than the Trane CAN bus, that
[`packages/stamplc-base.yaml`](../packages/stamplc-base.yaml) reads or drives. It is taken from that
YAML as of 8.19. Where the YAML does not say what is physically connected, this page says so.
Statements marked **inferred** are not stated explicitly in the YAML. Defaults marked as ESPHome defaults
come from ESPHome 2026.12.3, not from the YAML.

Buses and expanders:

- I2C: SDA `GPIO13`, SCL `GPIO15`, `scan: false`.
- SPI: clock `GPIO7`, MOSI `GPIO8`, MISO `GPIO9`.
- **AW9523** `aw9523_1`, I2C address `0x59`: relays, Inputs 1/3/6/7/8 and the iWave-R alarm.
- **PI4IOE5V6408** `pi4ioe5v6408_1`, I2C address `0x43`: buttons A-C, LCD backlight and the three LED channels.
- `aw9523`, `lm75b` and `rx8130` are loaded from the external component source `Beormund/esphome-m5stamplc`.

An expander channel number is not an ESP32 GPIO number. For example, AW9523 channel 5 (iWave-R alarm)
and ESP32 GPIO5 (Leak Sensor 1) are different pins. `${zone_label}` in entity names is replaced by the
board's `zone_label`, such as `South`.

## Overview

| Entity name | ID | Hardware / pin | Type | What it means |
|---|---|---|---|---|
| `${zone_label} Leak Sensor 1` | `leak_sensor_1` | ESP32 GPIO5 | binary sensor, `moisture` | On = wet |
| `${zone_label} Leak Sensor 2` | `leak_sensor_2` | ESP32 GPIO4 | binary sensor, `moisture` | On = wet |
| `${zone_label} iWave-R Alarm` | `iwave_alarm` | AW9523 channel 5 | binary sensor, `problem` | On = fault |
| Input 1 | `i1` | AW9523 channel 4 | binary sensor | General input; connected device not stated |
| Input 3 | `i3` | AW9523 channel 6 | binary sensor | General input; connected device not stated |
| Input 6 | `i6` | AW9523 channel 13 | binary sensor | General input; connected device not stated |
| Input 7 | `i7` | AW9523 channel 14 | binary sensor | General input; connected device not stated |
| Input 8 | `i8` | AW9523 channel 15 | binary sensor | General input; connected device not stated |
| Button A | (none) | PI4IOE5V6408 channel 2 | binary sensor | Main display page and timed backlight |
| Button B | (none) | PI4IOE5V6408 channel 1 | binary sensor | Switch display page |
| Button C | (none) | PI4IOE5V6408 channel 0 | binary sensor | Beep |
| Relay 1 | `r1` | AW9523 channel 0 | switch | Relay output; connected load not stated |
| Relay 2 | `r2` | AW9523 channel 1 | switch | Relay output; connected load not stated |
| Relay 3 | `r3` | AW9523 channel 2 | switch | Relay output; connected load not stated |
| Relay 4 | `r4` | AW9523 channel 3 | switch | Relay output; connected load not stated |
| `${zone_label} Attic Temp` | `ds1` | DS18B20 `ds1_address`, 1-Wire GPIO1 | temperature sensor, °F | Attic temperature |
| `${zone_label} HVAC Return Temp` | `ds2` | DS18B20 `ds2_address`, 1-Wire GPIO1 | temperature sensor, °F | HVAC return temperature |
| `${zone_label} HVAC Duct Temp` | `ds3` | DS18B20 `ds3_address`, 1-Wire GPIO1 | temperature sensor, °F | HVAC duct temperature |
| Temperature | (none set) | LM75B, I2C | diagnostic temperature sensor, °F | LM75B temperature (inferred: board temperature; the YAML only names it "Temperature") |
| Current, Power, Bus Voltage, Shunt Voltage | (none set) | INA226, I2C | diagnostic sensors | Current, power and voltage readings |
| LCD Backlight | `lcd_backlight` | PI4IOE5V6408 channel 7 | switch | Display backlight |
| Select LED Color | `select_led_color` | `led_red` / `led_green` / `led_blue`: PI4IOE5V6408 channels 6 / 5 / 4 | config select | Sets the three LED switches |
| (no entity) | `vdu` | ST7789V display, SPI | display | Two-page local display |
| (no entity) | `buzzer`, `buzzer_1` | LEDC output `GPIO44` | buzzer | Plays the short double beep |
| (no entity) | `rx8130_time` | RX8130 RTC | time | Real-time clock |
| (no entity) | `pin3_output_high` | ESP32 GPIO3 | power supply | Enabled at boot; purpose not stated |

## Leak sensors 1 and 2

| Entity | ID | Pin |
|---|---|---|
| `${zone_label} Leak Sensor 1` | `leak_sensor_1` | ESP32 GPIO5 |
| `${zone_label} Leak Sensor 2` | `leak_sensor_2` | ESP32 GPIO4 |

Both are direct ESP32 GPIOs, not expander channels. Both use `mode: INPUT_PULLUP` and `inverted: true`,
with `device_class: moisture` and icon `mdi:water-alert`. Filters, in order: `delayed_on: 500ms`,
then `delayed_off: 2s`.

- **Wet:** the GPIO is low. When the logical state stays on for 500 ms, the entity turns on, and
  display page 0 shows **WET** under "Leak1" or "Leak2".
- **Dry:** the GPIO is high. When the logical state stays off for 2 s, the entity turns off and the
  display shows **Dry**.

**Probes in the reference installation:** [Seeed Grove Water Sensor](https://www.seeedstudio.com/Grove-Water-Sensor.html)
modules (they replaced LS2600 probes that gave trouble). Seeed's
[wiki](https://wiki.seeedstudio.com/Grove-Water_Sensor/) says the sensor trace has a weak 1 MΩ
pull-up and that water shorts it to the grounded trace, so the signal is **LOW when wet** and HIGH
when dry. That matches the `INPUT_PULLUP` + `inverted: true` setup above.

Seeed lists the module's working voltage as 4.75-5.25 V, but the ESP32-S3 GPIOs are 3.3 V. The
signal only reaches the module's supply voltage through the 1 MΩ pull-up, and the internal
pull-up also holds it at 3.3 V; still, check what supply your Grove connection provides and prefer
powering the module from 3.3 V so the dry level never exceeds the GPIO's rating. Neither leak sensor has an `on_press`, `on_release` or `on_state`
action. The only other place in the base package that reads them is the display. The base package has
no leak action that switches a relay or sounds the buzzer.

## iWave-R alarm

`${zone_label} iWave-R Alarm` (`iwave_alarm`) reads **AW9523 channel 5**. Its mode is written as
`mode: INPUT_PULLUP`. It does **not** set `inverted`, so the entity turns on when the channel reads high.
`device_class: problem`. Filters, in order: `delayed_on: 5s`, then `delayed_off: 10s`.

- On: display page 0 shows **FAULT** under "iWave".
- Off: the display shows **Clear**.

**Wiring in the reference installation:** the iWave-R ion generator's alarm output is two brown
wires. One goes to any StampPLC **COM** terminal and the other to screw terminal **In2** (top row,
position 2). In the firmware, terminal In2 is read through **AW9523 channel 5**; it is not an
ESP32 GPIO.

With the alarm contact closed to COM the channel reads low and the entity shows **Clear**; an open
contact reads high and shows **FAULT**. That fits an alarm contact that is closed in normal operation
and opens on a fault (inferred from the YAML logic and the reference board showing Clear in normal
operation; check your iWave-R model's manual). If your alarm contact works the other way, add
`inverted: true` with `!extend` (see below). The sensor has no actions.

## Inputs 1, 3, 6, 7 and 8

| Entity | ID | AW9523 channel |
|---|---|---|
| Input 1 | `i1` | 4 |
| Input 3 | `i3` | 6 |
| Input 6 | `i6` | 13 |
| Input 7 | `i7` | 14 |
| Input 8 | `i8` | 15 |

All five use `mode: {input: true}`. None sets `inverted`, a pull-up, a `device_class` or a filter.
Their only action is `on_state` -> `component.update: vdu` (redraw the display), although the display
lambda does not draw these inputs or the relays.

The YAML does not explain why there are no entities for Inputs 2, 4 and 5, and it does not label any
channel as those inputs. The AW9523 channels it uses are:

- 0-3: Relay 1-4
- 4: Input 1
- 5: iWave-R Alarm
- 6: Input 3
- 7-12: not referenced by any AW9523 pin in the base package
- 13-15: Input 6, 7 and 8

AW9523 channel 5 is screw terminal **In2**, which the reference installation uses for the iWave-R
alarm, so there is no separate "Input 2" entity. The leak sensors use ESP32 GPIO5 and GPIO4, and
nothing in the YAML assigns them to Inputs 4 or 5.

## Buttons A-C

All three buttons are PI4IOE5V6408 inputs with `inverted: true` and `mode: {input: true, pullup: true}`,
so a low level is a press. They have no filters and no `on_release` actions; all actions are `on_press`.
The beep is `double_beep`, the RTTTL string `two_short:d=4,o=5,b=100:16e6,16e6`, played on `buzzer_1`.

**Button A** (channel 2), in order:

1. Turn on `lcd_backlight`.
2. Set `current_display_page` to `0`.
3. Update the display.
4. Delay `5min`.
5. Turn off `lcd_backlight`.
6. Play the double beep.

So Button A's beep happens at the end of the 5-minute delay, not when it is pressed.

**Button B** (channel 1), in order:

1. Toggle `current_display_page` between 0 and 1: `(id(current_display_page) + 1) % 2`.
2. Update the display.
3. Play the double beep.

**Button C** (channel 0): plays the double beep. No other action.

## Relays 1-4

"Relay 1" to "Relay 4" (`r1`-`r4`) drive AW9523 channels 0-3, each as an output without `inverted`.
Each has `restore_mode: RESTORE_DEFAULT_OFF`. Each relay's only action is `on_state` ->
`component.update: vdu`.

Neither package nor the `trane_zone` component switches these relays or reads their state elsewhere.
The YAML and its comments do not say what is wired to them. There is no `interlock` setting on them.

## Backlight, LEDs and other board outputs

- **"LCD Backlight"** (`lcd_backlight`): PI4IOE5V6408 channel 7, output, `inverted: true`,
  `restore_mode: ALWAYS_ON`. It starts on; Button A turns it off 5 minutes after a press.
- **`led_red`, `led_green`, `led_blue`**: PI4IOE5V6408 channels 6, 5 and 4, outputs, all `inverted: true`.
  None has a `name`. Red is `ALWAYS_ON`; green and blue are `ALWAYS_OFF`.
- **"Select LED Color"** (`select_led_color`): a config select, `optimistic: true`, initial option `Green`.
  Options in order: Black, Red, Green, Yellow, Blue, Magenta, Cyan, White. On a new value, red gets bit 1,
  green bit 2 and blue bit 4 of the option index.
- **`pin3_output_high`**: a `power_supply` on GPIO3 with `ignore_strapping_warning: true` and
  `enable_on_boot: true`. Its purpose is not stated.
- **UART**: TX `GPIO0` (`ignore_strapping_warning: true`), RX `GPIO39`, 9600 baud, even parity. No other
  component in the base package refers to this UART.

## Temperatures, power and clock

### DS18B20 probes

Three `dallas_temp` sensors share `one_wire_bus`, a `gpio` 1-Wire bus on **GPIO1**. The YAML comment above
them reads "Temperature Sensors Attic/Return/Duct".

| Entity | ID | Address |
|---|---|---|
| `${zone_label} Attic Temp` | `ds1` | `${ds1_address}` |
| `${zone_label} HVAC Return Temp` | `ds2` | `${ds2_address}` |
| `${zone_label} HVAC Duct Temp` | `ds3` | `${ds3_address}` |

All three have `update_interval: 30s`, `unit_of_measurement: "°F"`, `device_class: temperature`,
`state_class: measurement` and `accuracy_decimals: 1`. Their filter publishes `NAN` if the reading is
`<= 0` or `> 120` (in °C, before conversion), and otherwise converts to °F with `x * 1.8 + 32.0`.
This filter therefore discards temperatures at or below 0 °C (32 °F).

### LM75B

"Temperature" is an `lm75b` sensor, `update_interval: 60s`, `entity_category: diagnostic`. Its only
filter converts °C to °F, and `unit_of_measurement` is `"°F"`. The YAML sets no I2C address; ESPHome
2026.12.3 resolves the default `0x48`.

### INA226

The `ina226` sensor sets `shunt_resistance: 0.01` and `max_current: 8.192`. It publishes four diagnostic
sensors without filters: "Current", "Power", "Bus Voltage" and "Shunt Voltage". The YAML sets no address
and no update interval; ESPHome 2026.12.3 resolves the defaults `0x40` and `60s`. The YAML does not say
which power circuit the INA226 measures.

### RX8130 clock

- `rx8130` time `rx8130_time` updates every `30 min` and redraws the display on time sync.
- `sntp` time `sntp_time` uses timezone `US/Central`. On each SNTP sync it writes the time to the RX8130
  (`rx8130.write_time`) and redraws the display.
- An SNTP `on_time` cron, `0 * * * * *` (every minute), also redraws the display.
- The display takes its date and time from `rx8130_time`.

## Display

`vdu` is an `ili9xxx` display, `model: ST7789V`, `rotation: 90`, 135 x 240 with width offset 52 and
height offset 40, `dc_pin: GPIO06`, `cs_pin: GPIO12`, `invert_colors: true`, `color_order: bgr`.
Fonts: `font1` (Roboto, 15) and `wifi_icons` (Material Symbols Outlined, 18).

`update_interval: never` means the display does not redraw on its own timer. It redraws on:
every minute (SNTP cron), RX8130 and SNTP time syncs, presses of Button A or Button B, and state changes
of the four relays and Inputs 1/3/6/7/8.

The page is held in `current_display_page`, which starts at `0` and is not restored after a reboot.
**Button A** goes to page 0; **Button B** switches between pages 0 and 1. Button C does not change the page.

**Page 0** (comment: "Main sensors"):

- Date and time (`%a %d %b %I:%M %p`) from the RTC, if the time is valid.
- Wi-Fi icon, green when connected and red when not.
- Three columns labelled **Attic**, **Return**, **Duct**, showing `ds1`, `ds2` and `ds3` in °F.
- Three columns labelled **Leak1**, **Leak2**, **iWave**, showing `WET`/`Dry`, `WET`/`Dry` and `FAULT`/`Clear`.

**Page 1** (comment: "Air Handler + Heat Pump"); all of these come from CAN data:

| Left column: Air Handler | Right column: Heat Pump |
|---|---|
| Supply: `supply_air_temp` | Out Coil: `outdoor_coil_temp` |
| HX: `supply_air_temp2` ("Heat Exchanger Temp") | Out Air: `outdoor_air_temp` |
| Indoor: `zone1_temp` | Disch: `discharge_temp` |
| Blower: `indoor_blower` (%) | Suction: `suction_temp` |
| | Press: `refrig_pressure` (PSI) |

Since 8.17f, the **Indoor** line shows the zone 1 temperature (`zone1_temp`, North or South) in °F.
It shows `Indoor: --` when that sensor has no state or its value is not finite. Other display lines print
the sensor value directly with `%.0f`.

## Build message about polling mode

ESPHome prints a message like this for some binary sensors:

```text
INFO GPIO binary_sensor 'Input 1': Pin is not an internal GPIO, falling back to polling mode.
```

This is normal. In the YAML, Inputs 1, 3, 6, 7 and 8 and the iWave-R alarm are on the **AW9523** expander,
and Buttons A-C are on the **PI4IOE5V6408** expander, not on internal ESP32 GPIOs. ESPHome reads such pins
by polling. The message is informational (`INFO`) and needs no change. The two leak sensors are on
direct ESP32 GPIOs and do not produce this message.

## Adapting for your installation

Put overrides at the top level of your own board file. See the
[ESPHome packages documentation](https://esphome.io/components/packages/): `- id: !extend <id>` changes
an existing entry, and `- id: !remove <id>` removes it. If your board file already has a `sensor:`,
`binary_sensor:` or other section, add the entries to that section instead of creating a second one.
Buttons A-C have no IDs in the base package, so they cannot be addressed by ID this way; edit a fork of
the base package to change them.

### Rename an entity or remove an unused input

Validated with `esphome config` on ESPHome 2026.12.3:

```yaml
binary_sensor:
  - id: !remove i1          # remove "Input 1"

switch:
  - id: !extend r2
    name: "Garage Fan"
    restore_mode: RESTORE_DEFAULT_ON

sensor:
  - id: !extend ds1
    name: "Garage Temp"
    update_interval: 60s
```

Be careful with lists such as `filters`. ESPHome concatenates lists when merging packages. In a test,
extending `leak_sensor_1` with new filters appended them after the original `delayed_on: 500ms` and
`delayed_off: 2s` filters; it did not replace them. Extending an entry with `filters: !remove` removes
its filters (also validated). To replace filters entirely, edit a copy of the base package.

### Hide entities without removing them

If you only want to stop an entity from appearing in Home Assistant, set `internal: true`. The pin is
still read and the display still shows it. Validated with `esphome config`:

```yaml
binary_sensor:
  - id: !extend leak_sensor_1
    internal: true
  - id: !extend leak_sensor_2
    internal: true
  - id: !extend iwave_alarm
    internal: true
```

### Remove the leak sensors and the iWave-R alarm

The display lambda reads `leak_sensor_1`, `leak_sensor_2` and `iwave_alarm`. Removing only the sensors
fails validation with `Couldn't find ID` errors for the removed sensors. You must also replace the
display lambda. The following example removes all three sensors and supplies a replacement lambda,
copied from the base package with the leak and iWave lines deleted.

```yaml
binary_sensor:
  - id: !remove leak_sensor_1
  - id: !remove leak_sensor_2
  - id: !remove iwave_alarm

display:
  - id: !extend vdu
    lambda: |-
      auto w = it.get_width();

      if (id(current_display_page) == 0) {
        // === PAGE 0: Main sensors ===
        if (id(rx8130_time).now().is_valid()) {
          it.strftime(8, 5, id(font1), Color(orange), "%a %d %b %I:%M %p", id(rx8130_time).now());
        }

        // WiFi icon - dynamic right edge
        if (id(wifi_1).is_connected()) {
          it.print(w - 25, 5, id(wifi_icons), id(green), "\uef10");
        } else {
          it.print(w - 25, 5, id(wifi_icons), id(red), "\uef13");
        }

        // Three columns - dynamic positioning
        int col1 = w * 0.10;   // ~24px
        int col2 = w * 0.40;   // ~96px
        int col3 = w * 0.70;   // ~168px

        it.print(col1, 32, id(font1), Color(orange), "Attic");
        it.print(col2, 32, id(font1), Color(orange), "Return");
        it.print(col3, 32, id(font1), Color(orange), "Duct");

        it.printf(col1, 52, id(font1), "%.0f°F", id(ds1).state);
        it.printf(col2, 52, id(font1), "%.0f°F", id(ds2).state);
        it.printf(col3, 52, id(font1), "%.0f°F", id(ds3).state);

      } else {
        // === PAGE 1: Air Handler + Heat Pump ===
        int left  = w * 0.06;   // ~14px
        int right = w * 0.52;   // ~125px

        it.print(left,  5, id(font1), Color(orange), "Air Handler");
        it.print(right, 5, id(font1), Color(orange), "Heat Pump");

        it.printf(left,  25, id(font1), "Supply: %.0f°F", id(supply_air_temp).state);
        it.printf(left,  43, id(font1), "HX: %.0f°F",     id(supply_air_temp2).state);
        // v8.17f: Zone 1 temperature (North / South), in °F; NAN before the first reading or when the CAN bus is down.
        const float indoor = id(zone1_temp).state;
        if (id(zone1_temp).has_state() && std::isfinite(indoor))
          it.printf(left,  61, id(font1), "Indoor: %.0f°F", indoor);
        else
          it.print(left,  61, id(font1), "Indoor: --");
        it.printf(left,  79, id(font1), "Blower: %.0f%%",  id(indoor_blower).state);

        it.printf(right, 25, id(font1), "Out Coil: %.0f°F", id(outdoor_coil_temp).state);
        it.printf(right, 43, id(font1), "Out Air: %.0f°F",  id(outdoor_air_temp).state);
        it.printf(right, 61, id(font1), "Disch: %.0f°F",    id(discharge_temp).state);
        it.printf(right, 79, id(font1), "Suction: %.0f°F",  id(suction_temp).state);
        it.printf(right, 97, id(font1), "Press: %.0f PSI",  id(refrig_pressure).state);
      }
```

This exact example was validated with `esphome config` on ESPHome 2026.12.3, and the resulting
configuration no longer contained these three sensors. To remove only some of them, leave the others
in place and copy back their display lines.

A replacement lambda is a snapshot. If a later release changes the display, copy the `display:` lambda
from that release's base package again and make the same edits.

### If you have no DS18B20 probes

Behavior checked with ESPHome 2026.12.3:

- **Leaving out a `ds1_address`, `ds2_address` or `ds3_address` substitution fails configuration** while
  the corresponding sensor remains in the configuration. The base package has no defaults for these, and
  validation reports, for example, `Expected integer, but cannot parse ${ds1_address} as an integer.`
  An empty value also fails.
- **Keeping the placeholder address `0x0000000000000000`, or setting an address that is not connected,
  passes configuration validation.** At runtime, according to ESPHome's source code: if address 0 is used
  and no 1-Wire device is found, the sensor logs `No devices, can't auto-select address` and publishes
  nothing, so the entity stays unknown. If a configured probe does not answer, a read publishes `NAN`.
  This runtime behavior was checked in the source, not on a board with the probes disconnected.
  If exactly one probe is connected, a sensor with address 0 auto-selects that probe, so use real
  addresses when any probe is connected.

Choose one of these:

1. Keep the placeholder addresses. The simplest option; unused entities remain.
2. Keep the placeholder addresses and hide the entities with `!extend` and `internal: true` on `ds1`,
   `ds2` and `ds3` (validated with `esphome config`).
3. Remove the three sensors completely. Add the following to your board file; you can then delete the
   three `ds*_address` substitutions. Validated with `esphome config`.

```yaml
sensor:
  - id: !remove ds1
  - id: !remove ds2
  - id: !remove ds3

one_wire: !remove

display:
  - id: !extend vdu
    lambda: |-
      auto w = it.get_width();

      if (id(current_display_page) == 0) {
        // === PAGE 0: Main sensors ===
        if (id(rx8130_time).now().is_valid()) {
          it.strftime(8, 5, id(font1), Color(orange), "%a %d %b %I:%M %p", id(rx8130_time).now());
        }

        // WiFi icon - dynamic right edge
        if (id(wifi_1).is_connected()) {
          it.print(w - 25, 5, id(wifi_icons), id(green), "\uef10");
        } else {
          it.print(w - 25, 5, id(wifi_icons), id(red), "\uef13");
        }

        // Three columns - dynamic positioning
        int col1 = w * 0.10;   // ~24px
        int col2 = w * 0.40;   // ~96px
        int col3 = w * 0.70;   // ~168px

        it.print(col1, 82, id(font1), Color(orange), "Leak1");
        it.print(col2, 82, id(font1), Color(orange), "Leak2");
        it.print(col3, 82, id(font1), Color(orange), "iWave");

        it.printf(col1, 102, id(font1), "%s", id(leak_sensor_1).state ? "WET" : "Dry");
        it.printf(col2, 102, id(font1), "%s", id(leak_sensor_2).state ? "WET" : "Dry");
        it.printf(col3, 102, id(font1), "%s", id(iwave_alarm).state ? "FAULT" : "Clear");

      } else {
        // === PAGE 1: Air Handler + Heat Pump ===
        int left  = w * 0.06;   // ~14px
        int right = w * 0.52;   // ~125px

        it.print(left,  5, id(font1), Color(orange), "Air Handler");
        it.print(right, 5, id(font1), Color(orange), "Heat Pump");

        it.printf(left,  25, id(font1), "Supply: %.0f°F", id(supply_air_temp).state);
        it.printf(left,  43, id(font1), "HX: %.0f°F",     id(supply_air_temp2).state);
        // v8.17f: Zone 1 temperature (North / South), in °F; NAN before the first reading or when the CAN bus is down.
        const float indoor = id(zone1_temp).state;
        if (id(zone1_temp).has_state() && std::isfinite(indoor))
          it.printf(left,  61, id(font1), "Indoor: %.0f°F", indoor);
        else
          it.print(left,  61, id(font1), "Indoor: --");
        it.printf(left,  79, id(font1), "Blower: %.0f%%",  id(indoor_blower).state);

        it.printf(right, 25, id(font1), "Out Coil: %.0f°F", id(outdoor_coil_temp).state);
        it.printf(right, 43, id(font1), "Out Air: %.0f°F",  id(outdoor_air_temp).state);
        it.printf(right, 61, id(font1), "Disch: %.0f°F",    id(discharge_temp).state);
        it.printf(right, 79, id(font1), "Suction: %.0f°F",  id(suction_temp).state);
        it.printf(right, 97, id(font1), "Press: %.0f PSI",  id(refrig_pressure).state);
      }
```
