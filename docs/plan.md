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
- Firmware build pipeline (`firmware/build.sh`); board flashed, on WiFi, paired, wakes and reaches HAL.
- Round-screen text layout.
- HAL's eye and the "Hello, HAL" wake phrase are written and build; see firmware/README.md.

## To do

1. Check the eye and "Hello, HAL" on the device; tune frame rate and wake threshold.
2. Speaker on the board's header; check echo cancellation and barge-in at real volume.
3. Cloudflare Tunnel hostname pointing at the device port (8090 only), then rebuild or
   re-point the device at it.
4. Case: mic channels from the rear mics to the front grille, sealed speaker chamber.

## Mechanical notes

- Mics are on the back of the board. Route two short, equal-length gasketed channels to the
  top rows of the front grille; fall back to rear holes if the routing is ugly.
- Speaker in its own sealed chamber, foam-decoupled from the board. Keep volume below
  distortion: echo cancellation only removes linear echo.
- The AMOLED will burn in under a static red eye: dim at idle, keep motion, blank when idle long.
- Touch will probably not work through the dome; use the wake word, a button, or the IMU.
