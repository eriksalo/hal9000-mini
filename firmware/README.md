# Mini firmware

The mini runs [xiaozhi-esp32](https://github.com/78/xiaozhi-esp32) firmware, built from a
pinned upstream commit for the Waveshare ESP32-S3-Touch-AMOLED-1.75, and talks to headless
HAL (`backend_pipecat/hal_headless.py` in the `hal9000` repo).

| File | What it is |
|---|---|
| `upstream.env` | Upstream repo, pinned commit, ESP-IDF Docker image, board |
| `hal-mini.json` | Our build variant of the stock board (device AEC on, OTA URL set) |
| `patches/` | Our changes to upstream sources (round-screen layout), applied on every build |
| `build.sh` | Fetches upstream, applies the overlay, builds in Docker, writes `out/hal-mini-<commit>.bin` |
| `flash.ps1` | Flashes that image over USB from Windows with PlatformIO's esptool |

## Build

On any machine with git and Docker (no local ESP-IDF needed; the ESP-IDF image is about 13 GB):

```bash
HAL_OTA_URL=http://<hal-host>:8090/xiaozhi/ota/ ./build.sh     # add --dry-run to see the steps
```

`HAL_OTA_URL` is where the device asks HAL for its settings. Use the tunnel hostname
(`https://<host>/xiaozhi/ota/`) once there is one, so the mini works off the home network.
It can also be changed later on the device's WiFi setup page without reflashing.

The build writes three images to `out/`; copy them to `out/` on the PC that flashes.

## Flash

```powershell
.\flash.ps1          # update app + assets, keeps WiFi settings and pairing
.\flash.ps1 -Full    # first flash of a new board (erases its settings)
```

## First boot

1. The device opens a WiFi hotspot; join it and give it your WiFi.
2. It asks HAL for settings. HAL does not know it yet, so the device shows a six-digit code.
3. Type the code into the Devices panel of HAL's dashboard (`http://<hal-host>:8080`).
4. The device receives the WebSocket URL and token and is ready: say "Hi, ESP" (the letters).

## What we change in upstream

- **The eye link** (`board/hal_link.cc`): a standing connection to HAL for the eye, so the
  dashboard's Eye buttons work any time.
- **Screen off**: after five minutes (`EYE_BLANK_SECS` on HAL) with no wake word and nobody in
  view, the panel is switched off. Either one brings it back at full brightness; so do a
  conversation started with the button and a dashboard click. Other sounds do not. Setup and
  error text stays lit. The stock dimming after 60 seconds is removed.
- **Direct drawing**: with no text on screen the eye goes straight to the panel, already turned,
  at about 12 frames a second. With text showing (setup, errors, the start-up hint) it goes
  through LVGL at about 4. The stock idle clock is hidden for that reason, and because it
  would stay lit when the eye goes dark. Live figures: `GET /api/hal/eye` on HAL.
- **The eye** (`board/hal_eye.cc`): HAL's lens, drawn procedurally into a full-screen image and
  driven by the `hal_eye` messages headless HAL sends to firmware that announces
  `features.hal_eye`. It replaces the stock emoji face. A port of the big HAL's display
  (`hal9000/esp32_display/src/main.cpp`): same looks per state and emotion.
- **Text**: only system messages (pairing code, WiFi setup, upgrades) and unusual statuses are
  shown, laid out to fit the round panel. No subtitles.
- **Name**: whoever HAL recognizes is named low on the eye, drawn into the eye itself so it
  does not slow it down.
- **Wake word**: "Hi, ESP" (say the letters), recognized on the device by ESP-SR WakeNet
  (`HAL_WAKE_WORD` picks another WakeNet model). The eye turns to listening at once. A custom
  phrase through MultiNet7 (`HAL_WAKE_WORD=custom`, "hello hal") builds, but recognized nothing
  on the device, not even MultiNet's own stock commands (esp-sr 2.4.7, Dec 2026).
  Test it without speaking: `POST /api/hal/devices/test-audio` on HAL plays a recording into the
  microphone path, and the eye stats count `wakes`.

## Update over the network

Raise `PROJECT_VER` in the patch, build, and copy `out/hal-mini-app.bin` to
`data/firmware/hal-mini.bin` on the HAL host. The mini installs it at its next boot
(from 2.7.0: press Restart in the dashboard's Devices panel).
This updates the app only. The wake word model, fonts and sounds are in the assets: copy
`out/hal-mini-assets.bin` to `data/firmware/` as well and, once the new app runs,
`POST /api/hal/devices/update-assets {"device_id": ...}`; or use `flash.ps1` over USB.

## Screen orientation

The picture is turned 90 degrees counter-clockwise for the case, by
`lv_display_set_rotation` in the board file's `SetupUI`. The CO5300 cannot swap its axes,
so LVGL rotates in software.
