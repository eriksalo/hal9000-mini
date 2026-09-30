// HAL 9000 Mini - State Machine Definitions

#ifndef HAL_STATES_H
#define HAL_STATES_H

// =============================================================================
// Main System States
// =============================================================================
enum class HalState {
    BOOT,           // System startup
    IDLE,           // Ready, showing pulsing eye
    LISTENING,      // Recording voice input
    PROCESSING,     // Waiting for cloud API response
    SPEAKING,       // Playing TTS audio
    CAMERA_CAPTURE, // Capturing image from XIAO
    ERROR,          // Error state (recoverable)
    FATAL           // Fatal error (needs reboot)
};

// =============================================================================
// Sub-states for detailed status
// =============================================================================
enum class ProcessingSubState {
    NONE,
    UPLOADING_AUDIO,    // Sending audio to Whisper
    TRANSCRIBING,       // Whisper processing
    THINKING,           // Claude generating response
    GENERATING_SPEECH,  // ElevenLabs synthesizing
    DOWNLOADING_AUDIO   // Receiving TTS audio
};

enum class ErrorType {
    NONE,
    WIFI_DISCONNECTED,
    WIFI_CONNECT_FAILED,
    API_TIMEOUT,
    API_AUTH_FAILED,
    API_RATE_LIMIT,
    API_ERROR,
    AUDIO_INIT_FAILED,
    DISPLAY_INIT_FAILED,
    TOUCH_INIT_FAILED,
    PMU_INIT_FAILED,
    ESPNOW_FAILED,
    CAMERA_TIMEOUT,
    OUT_OF_MEMORY
};

// =============================================================================
// Eye Animation States
// =============================================================================
enum class EyeAnimation {
    IDLE_PULSE,     // Gentle breathing effect
    LISTENING,      // Brighter, expanding rings
    THINKING,       // Rotating pattern
    SPEAKING,       // Pulsing with audio amplitude
    ERROR_FLASH,    // Red flash
    STARTUP,        // Boot animation
    CAMERA_FLASH    // Quick flash for capture
};

// =============================================================================
// Event Types (for state machine transitions)
// =============================================================================
enum class HalEvent {
    // Input events
    TOUCH_START,        // User touched screen
    TOUCH_END,          // User released touch
    VOICE_DETECTED,     // VAD detected speech
    SILENCE_DETECTED,   // VAD detected silence

    // Processing events
    TRANSCRIPTION_DONE, // Whisper finished
    RESPONSE_READY,     // Claude response received
    SPEECH_READY,       // TTS audio ready
    SPEECH_DONE,        // TTS playback finished

    // Camera events
    CAMERA_REQUEST,     // User asked "what do you see"
    IMAGE_RECEIVED,     // Image from XIAO received
    VISION_DONE,        // Claude vision response ready

    // Error events
    TIMEOUT,            // Operation timed out
    ERROR_OCCURRED,     // Generic error
    WIFI_LOST,          // WiFi disconnected
    WIFI_RESTORED,      // WiFi reconnected

    // System events
    BOOT_COMPLETE,      // Initialization done
    IDLE_TIMEOUT,       // No activity timeout
    USER_CANCEL         // User cancelled operation
};

// =============================================================================
// State Info Structure
// =============================================================================
struct HalStateInfo {
    HalState state;
    ProcessingSubState subState;
    ErrorType lastError;
    unsigned long stateStartTime;
    unsigned long lastActivityTime;
    float audioLevel;           // Current audio level (0-1)
    bool wifiConnected;
    bool cameraConnected;

    HalStateInfo() :
        state(HalState::BOOT),
        subState(ProcessingSubState::NONE),
        lastError(ErrorType::NONE),
        stateStartTime(0),
        lastActivityTime(0),
        audioLevel(0.0f),
        wifiConnected(false),
        cameraConnected(false) {}
};

// =============================================================================
// Conversation Message
// =============================================================================
struct ConversationMessage {
    bool isUser;            // true = user, false = HAL
    String text;
    unsigned long timestamp;
};

// =============================================================================
// Helper Functions
// =============================================================================
inline const char* stateToString(HalState state) {
    switch (state) {
        case HalState::BOOT:           return "BOOT";
        case HalState::IDLE:           return "IDLE";
        case HalState::LISTENING:      return "LISTENING";
        case HalState::PROCESSING:     return "PROCESSING";
        case HalState::SPEAKING:       return "SPEAKING";
        case HalState::CAMERA_CAPTURE: return "CAMERA_CAPTURE";
        case HalState::ERROR:          return "ERROR";
        case HalState::FATAL:          return "FATAL";
        default:                       return "UNKNOWN";
    }
}

inline const char* errorToString(ErrorType error) {
    switch (error) {
        case ErrorType::NONE:               return "NONE";
        case ErrorType::WIFI_DISCONNECTED:  return "WiFi Disconnected";
        case ErrorType::WIFI_CONNECT_FAILED: return "WiFi Connection Failed";
        case ErrorType::API_TIMEOUT:        return "API Timeout";
        case ErrorType::API_AUTH_FAILED:    return "API Auth Failed";
        case ErrorType::API_RATE_LIMIT:     return "API Rate Limited";
        case ErrorType::API_ERROR:          return "API Error";
        case ErrorType::AUDIO_INIT_FAILED:  return "Audio Init Failed";
        case ErrorType::DISPLAY_INIT_FAILED: return "Display Init Failed";
        case ErrorType::TOUCH_INIT_FAILED:  return "Touch Init Failed";
        case ErrorType::PMU_INIT_FAILED:    return "PMU Init Failed";
        case ErrorType::ESPNOW_FAILED:      return "ESP-NOW Failed";
        case ErrorType::CAMERA_TIMEOUT:     return "Camera Timeout";
        case ErrorType::OUT_OF_MEMORY:      return "Out of Memory";
        default:                            return "Unknown Error";
    }
}

#endif // HAL_STATES_H
