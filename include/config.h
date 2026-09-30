// HAL 9000 Mini - Hardware Configuration
// Pin definitions and settings for Waveshare ESP32-S3-Touch-AMOLED-1.75

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// =============================================================================
// Display Configuration (CO5300 QSPI AMOLED)
// =============================================================================
#define DISPLAY_WIDTH   466
#define DISPLAY_HEIGHT  466

// QSPI Display Pins
#define DISPLAY_QSPI_CLK    38
#define DISPLAY_QSPI_D0     4
#define DISPLAY_QSPI_D1     5
#define DISPLAY_QSPI_D2     6
#define DISPLAY_QSPI_D3     7
#define DISPLAY_QSPI_CS     12
#define DISPLAY_RST         39
#define DISPLAY_TE          -1  // Not used

// Display Power Enable
#define DISPLAY_POWER_EN    -1  // Controlled via AXP2101

// =============================================================================
// Touch Configuration (CST9217 via I2C)
// =============================================================================
#define TOUCH_I2C_SDA   15
#define TOUCH_I2C_SCL   14
#define TOUCH_I2C_ADDR  0x5A
#define TOUCH_INT       -1  // Interrupt pin (if available)
#define TOUCH_RST       -1  // Reset (controlled via AXP2101)

// =============================================================================
// Audio Configuration (ES7210 Mic + ES8311 Speaker)
// =============================================================================
// I2S Pins (shared bus)
#define AUDIO_I2S_MCLK      42
#define AUDIO_I2S_BCLK      9
#define AUDIO_I2S_LRCLK     45
#define AUDIO_I2S_DOUT      8   // Speaker data out
#define AUDIO_I2S_DIN       10  // Microphone data in

// Audio codec I2C addresses
#define ES8311_I2C_ADDR     0x18
#define ES7210_I2C_ADDR     0x40

// Audio settings
#define AUDIO_SAMPLE_RATE   16000
#define AUDIO_BITS          16
#define AUDIO_CHANNELS      1       // Mono for voice
#define AUDIO_BUFFER_SIZE   4096    // Bytes
#define AUDIO_RECORD_MS     5000    // Max recording time (ms)

// VAD (Voice Activity Detection) settings
#define VAD_THRESHOLD       500     // Amplitude threshold
#define VAD_SILENCE_MS      1500    // Silence before stopping
#define VAD_MIN_SPEECH_MS   300     // Minimum speech duration

// =============================================================================
// Power Management (AXP2101)
// =============================================================================
#define PMU_I2C_SDA     15  // Shared with touch
#define PMU_I2C_SCL     14
#define PMU_I2C_ADDR    0x34
#define PMU_IRQ         -1  // Interrupt pin

// =============================================================================
// ESP-NOW Configuration (Camera Communication)
// =============================================================================
#define ESPNOW_CHANNEL      1
#define ESPNOW_MAX_PACKET   244     // Max ESP-NOW payload
#define ESPNOW_TIMEOUT_MS   5000    // Camera response timeout

// Image transfer settings
#define IMAGE_WIDTH         320
#define IMAGE_HEIGHT        240
#define IMAGE_MAX_SIZE      32768   // Max JPEG size in bytes

// =============================================================================
// State Machine Timing
// =============================================================================
#define IDLE_PULSE_MS       2000    // Eye pulse cycle time
#define IDLE_TIMEOUT_MS     30000   // Return to idle after inactivity
#define LISTENING_TIMEOUT   10000   // Max listening time
#define PROCESSING_TIMEOUT  30000   // Max API response time
#define SPEAKING_MIN_MS     500     // Minimum speaking time

// =============================================================================
// Cloud API Settings
// =============================================================================
#define API_TIMEOUT_MS      30000   // HTTP request timeout
#define MAX_RESPONSE_SIZE   16384   // Max API response buffer
#define MAX_CONVERSATION    10      // Max conversation history entries
#define MAX_PROMPT_LENGTH   4096    // Max prompt to Claude

// OpenAI Whisper
#define WHISPER_MODEL       "whisper-1"
#define WHISPER_LANGUAGE    "en"

// Claude
#define CLAUDE_MODEL        "claude-sonnet-4-20250514"
#define CLAUDE_MAX_TOKENS   256

// ElevenLabs
#define ELEVENLABS_STABILITY        0.75f
#define ELEVENLABS_SIMILARITY       0.85f
#define ELEVENLABS_STYLE            0.0f
#define ELEVENLABS_OUTPUT_FORMAT    "mp3_22050_32"  // MP3, 22kHz, 32kbps

// =============================================================================
// HAL Eye Visual Settings
// =============================================================================
// Colors (RGB565)
#define HAL_RED_BRIGHT      0xF800  // Bright red
#define HAL_RED_DIM         0x7800  // Dimmed red
#define HAL_ORANGE          0xFD20  // Orange glow
#define HAL_YELLOW          0xFFE0  // Yellow highlight
#define HAL_BLACK           0x0000  // Background

// Eye dimensions (relative to center)
#define HAL_EYE_OUTER_R     180     // Outer ring radius
#define HAL_EYE_MIDDLE_R    140     // Middle ring
#define HAL_EYE_INNER_R     100     // Inner ring
#define HAL_EYE_CORE_R      60      // Core/pupil

// Animation
#define HAL_ANIMATION_FPS   30
#define HAL_PULSE_MIN       0.7f    // Min brightness multiplier
#define HAL_PULSE_MAX       1.0f    // Max brightness multiplier

// =============================================================================
// Debug Settings
// =============================================================================
#define DEBUG_SERIAL        1       // Enable serial debug output
#define DEBUG_DISPLAY       0       // Show debug info on display
#define DEBUG_AUDIO_LEVEL   1       // Show audio levels
#define DEBUG_API_RESPONSE  0       // Print full API responses

// =============================================================================
// Feature Flags
// =============================================================================
#define ENABLE_TOUCH        1       // Touch-to-talk
#define ENABLE_WAKE_WORD    0       // Wake word detection (future)
#define ENABLE_CAMERA       1       // XIAO camera integration
#define ENABLE_OTA          0       // Over-the-air updates
#define ENABLE_WEB_CONFIG   0       // Web configuration portal

#endif // CONFIG_H
