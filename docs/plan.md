# HAL 9000 Mini: plan

Updated 2026-12-19. Replaces the earlier xiaozhi migration plan, whose server half
(`xiaozhi-esp32-server`) was dropped.

## Architecture

| Layer | What | Where |
|---|---|---|
| Device | xiaozhi-esp32 firmware on the Waveshare ESP32-S3-Touch-AMOLED-1.75: wake word, device echo cancellation, Opus over WebSocket | `firmware/` in this repo |
| Brain | The big HAL's Pipecat pipeline run headless: Deepgram Flux, Claude, Cartesia HAL voice, memory, tools, film clips | `hal9000/backend_pipecat`, Docker in a Proxmox container |
| Link | xiaozhi WebSocket protocol; OTA endpoint for settings; pairing by on-screen code | `hal9000/backend_pipecat/hal/device/` |

The brain never runs on the big HAL's Pi. The mini has its own copy of the person memory.

## Done

- Headless brain, container image, device endpoint, pairing, tested with a simulated device
  (`backend_pipecat/scripts/device_sim.py`) including a real conversation through the container.
- Firmware build pipeline (`firmware/build.sh`).

## To do

1. Flash the board, pair it, hold a conversation (bare board on the desk).
2. Speaker on the board's header; check echo cancellation and barge-in at real volume.
3. HAL's eye: a display class in the firmware that draws from the `hal_eye` stream
   (port of `hal9000/esp32_display/src/main.cpp`, LVGL 8 at 480 px, to LVGL 9 at 466 px).
4. "Hello, HAL" wake word on the device.
5. Cloudflare Tunnel hostname pointing at the device port (8090 only), then rebuild or
   re-point the device at it.
6. Case: mic channels from the rear mics to the front grille, sealed speaker chamber.

## Mechanical notes

- Mics are on the back of the board. Route two short, equal-length gasketed channels to the
  top rows of the front grille; fall back to rear holes if the routing is ugly.
- Speaker in its own sealed chamber, foam-decoupled from the board. Keep volume below
  distortion: echo cancellation only removes linear echo.
- The AMOLED will burn in under a static red eye: dim at idle, keep motion, blank when idle long.
- Touch will probably not work through the dome; use the wake word, a button, or the IMU.
