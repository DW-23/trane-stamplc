# Flashing and updating

## Before you start

- Back up your current ESPHome YAML files.
- Keep your **own** board files and `secrets.yaml`. Do not overwrite them with the examples
  unless you have checked the substitutions (DS18B20 addresses, TX/probe overrides).
- Keep the North dashboard filename as it is (in the reference installation the North board file
  in the ESPHome dashboard is `trane-stamnorth.yaml`).

## First install from GitHub

1. Copy `examples/stamnorth.yaml` / `examples/stamplcsouth.yaml` to your ESPHome folder.
2. Set `trane_ref` under `substitutions:` to the release tag (for example `"v8.19"`). The component
   `source:` and every package `ref:` use `${trane_ref}`, so an update is a one-line change.
3. Add the secrets listed in `secrets.yaml.example` to your `secrets.yaml`. Use the **same**
   API keys and OTA passwords the boards use today, otherwise Home Assistant has to re-pair the
   device and OTA needs the new password.
4. Add the three Wi-Fi substitutions (`wifi_ssid`, `wifi_password`, `fallback_password`) that
   point at your existing `!secret` entries. The old local layout read these secrets directly in
   the base file; the GitHub package reads them from substitutions.
5. The examples are based on the live board files and set `can_tx_enabled: "true"` and
   `status_probe_enabled: "true"`. The base default for both is `"false"`.
6. ESPHome dashboard: **Validate**, then **Install** (Wirelessly). Flash one board, check it,
   then the other. In earlier updates South was flashed first.

## Updating to a new release

Change `trane_ref` under `substitutions:` to the new tag in each board file, then Validate and
Install. The component source and every package ref follow it. With `refresh: never` ESPHome does
not re-check a tag, which is fine because a release tag never changes.

## After flashing, check

- **StampPLC Config Version** shows the new version.
- **CAN Bus OK** is on.
- Live zone status returns within about three minutes (the automatic boot refresh, if enabled).
  If not, check **Status Probe** and **CAN JSON Messages**.
- Zone climate cards show temperature and setpoints.

If old behaviour remains after an update, run **Clean Build Files** in the ESPHome dashboard and
install again.

## Build warnings seen

- `rx8130` "missing the synchronous= parameter" warnings come from the Beormund board package.
- The OTA password warning recommends OTA encryption instead of a password. Changing it affects
  how future updates authenticate, so treat it as a separate change.
- "Falling back to polling mode" lines are normal for inputs on the I/O expander.
- The legacy TWAI driver deprecation warning comes from ESPHome's `esp32_can`.
