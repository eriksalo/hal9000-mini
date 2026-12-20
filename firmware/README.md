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

## Flash

```powershell
.\flash.ps1 -Port COM7
```

## First boot

1. The device opens a WiFi hotspot; join it and give it your WiFi.
2. It asks HAL for settings. HAL does not know it yet, so the device shows a six-digit code.
3. Type the code into the Devices panel of HAL's dashboard (`http://<hal-host>:8080`).
4. The device receives the WebSocket URL and token and is ready: say the wake word.

## Not done yet

- The eye. Stock firmware shows its own emoji face. The server already sends the eye stream
  to firmware that announces `features.hal_eye` in its hello; the display class that draws
  HAL's eye from it is still to be written.
- The wake word is the stock "Hi, ESP". "Hello, HAL" needs either ESP-SR's custom phrase
  (`CONFIG_USE_CUSTOM_WAKE_WORD`) or a trained model.
