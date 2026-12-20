# HAL 9000 Mini

A printed scale model of HAL built around a Waveshare ESP32-S3-Touch-AMOLED-1.75.

**Current direction (Dec 2026):** the board is a thin client. It runs xiaozhi-esp32 firmware
(wake word, echo cancellation, Opus audio over WebSocket) and talks to the same HAL brain as
the big HAL, running headless in a container (`backend_pipecat/hal_headless.py` in the
[hal9000](https://github.com/eriksalo/hal9000) repo). See [firmware/](firmware/README.md)
and [docs/plan.md](docs/plan.md).

Everything below this line, and the PlatformIO project in `src/`, `include/` and
`xiao_camera/`, is the original tap-to-talk firmware. It is kept for reference and is no
longer the plan.

---

# Original firmware (legacy)

A miniature HAL 9000 AI companion using ESP32-S3 hardware with cloud-based voice processing.

## Hardware

### Main Unit (Waveshare ESP32-S3-Touch-AMOLED-1.75)
- 466x466 circular AMOLED display (CO5300)
- Dual microphone array (ES7210)
- Speaker (ES8311)
- Touch screen (CST9217)
- Power management (AXP2101)
- WiFi for cloud API access

### Camera Unit (Optional - XIAO ESP32-S3 Sense)
- OV2640 camera module
- Communicates via ESP-NOW

## Features

- **Voice Interaction**: Tap the eye to speak, HAL responds with synthesized voice
- **HAL 9000 Personality**: Calm, polite, helpful AI responses
- **Vision** (with camera): Ask "What do you see?" for image analysis
- **Animated Eye**: State-based animations (idle pulse, listening, thinking, speaking)

## Cloud Services Required

| Service | Purpose | Sign Up |
|---------|---------|---------|
| OpenAI | Whisper STT | https://platform.openai.com |
| Anthropic | Claude AI | https://console.anthropic.com |
| ElevenLabs | TTS Voice | https://elevenlabs.io |

## Setup

### 1. Install PlatformIO
Install [PlatformIO IDE](https://platformio.org/install/ide) for VS Code or use the CLI.

### 2. Configure Secrets
Copy `include/secrets.h.template` to `include/secrets.h` and fill in:
- WiFi credentials
- API keys for OpenAI, Anthropic, and ElevenLabs
- XIAO MAC address (if using camera)

### 3. Build & Upload Main Unit
```bash
cd hal_9000_mini
pio run -t upload
```

### 4. Build & Upload Camera (Optional)
```bash
cd xiao_camera
# First, update waveshareMac[] in main.cpp with your Waveshare's MAC
pio run -t upload
```

## Usage

1. **Power on** - HAL eye shows startup animation, then idle pulse
2. **Tap the eye** - HAL enters listening mode (brighter animation)
3. **Speak** - HAL records your voice
4. **Release or wait** - Recording stops on silence detection
5. **HAL responds** - Eye shows thinking animation, then speaks response

### Gestures
- **Tap**: Start/stop recording
- **Long press**: Request camera capture (if connected)
- **Swipe up/down**: Volume control

## Project Structure

```
hal_9000_mini/
├── platformio.ini          # Main unit build config
├── include/
│   ├── config.h            # Pin definitions, settings
│   ├── hal_states.h        # State machine enums
│   ├── lv_conf.h           # LVGL configuration
│   └── secrets.h           # API keys (gitignored)
├── src/
│   ├── main.cpp            # Entry point, state machine
│   ├── display/            # Display & eye animation
│   ├── audio/              # Recording & playback
│   ├── touch/              # Touch input handling
│   ├── cloud/              # API clients (Whisper, Claude, ElevenLabs)
│   └── comm/               # ESP-NOW camera communication
└── xiao_camera/            # Camera unit project
    ├── platformio.ini
    └── src/main.cpp
```

## Troubleshooting

### Display not working
- Check QSPI pin connections
- Verify AXP2101 power rails are enabled

### No audio
- Check I2S pin configuration
- Verify codec I2C addresses (ES7210: 0x40, ES8311: 0x18)

### API errors
- Check WiFi connection
- Verify API keys in secrets.h
- Check serial monitor for error messages

### Camera not connecting
- Verify MAC addresses match on both devices
- Both must use same ESP-NOW channel
- Check serial output on both devices

## License

MIT License - See LICENSE file
