// HAL 9000 Mini - Main Entry Point
// State machine coordination for the HAL 9000 Mini companion

#include <Arduino.h>
#include <WiFi.h>
#include <XPowersLib.h>

#include "config.h"
#include "hal_states.h"
#include "secrets.h"

// Component includes
#include "display/display_manager.h"
#include "display/hal_eye.h"
#include "touch/touch_manager.h"
#include "audio/audio_manager.h"
#include "cloud/whisper_client.h"
#include "cloud/claude_client.h"
#include "cloud/piper_client.h"
#include "comm/espnow_manager.h"

// Piper TTS client (replaces ElevenLabs)
PiperClient piperClient;

// Power management
XPowersAXP2101 pmu;

// Global state
HalStateInfo halState;

// TTS audio buffer (in PSRAM)
uint8_t* ttsBuffer = nullptr;
const size_t TTS_BUFFER_SIZE = 128 * 1024;  // 128KB for TTS audio

// Forward declarations
void initHardware();
void initWiFi();
void initComponents();
void updateStateMachine();
void handleEvent(HalEvent event);
void transitionTo(HalState newState);

// Callbacks
void onTouchEvent(TouchGesture gesture, int16_t x, int16_t y);
void onRecordingComplete(const uint8_t* data, size_t length);
void onPlaybackComplete();
void onVADEvent(bool speechDetected);
void onImageReceived(const uint8_t* data, size_t length);
void onCameraConnection(bool connected);

// Processing state machine
void processRecordedAudio();
void speakResponse(const String& text);

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n\n=================================");
    Serial.println("   HAL 9000 Mini - Starting Up");
    Serial.println("=================================\n");

    // Allocate TTS buffer
    ttsBuffer = (uint8_t*)heap_caps_malloc(TTS_BUFFER_SIZE, MALLOC_CAP_SPIRAM);
    if (!ttsBuffer) {
        Serial.println("[Main] Failed to allocate TTS buffer!");
    }

    // Initialize hardware
    initHardware();

    // Connect to WiFi
    initWiFi();

    // Initialize all components
    initComponents();

    // Set initial state
    halState.state = HalState::BOOT;
    halState.stateStartTime = millis();

    Serial.println("\n[Main] HAL 9000 Mini ready!");
    Serial.println("Touch the eye to speak to HAL.\n");

    // Transition to IDLE after boot animation
    transitionTo(HalState::IDLE);
}

void loop() {
    // Update all components
    displayManager.update();
    halEye.update();
    touchManager.update();
    audioManager.update();
    whisperClient.update();
    claudeClient.update();
    // piperClient doesn't need update() - it's synchronous

    #if ENABLE_CAMERA
    espnowManager.update();
    #endif

    // Update state machine
    updateStateMachine();

    // Small yield for WiFi
    yield();
}

void initHardware() {
    Serial.println("[Main] Initializing hardware...");

    // Initialize I2C for PMU and touch
    Wire.begin(PMU_I2C_SDA, PMU_I2C_SCL);
    Wire.setClock(400000);

    // Initialize power management (AXP2101)
    if (pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, PMU_I2C_SDA, PMU_I2C_SCL)) {
        Serial.println("[Main] AXP2101 PMU found");

        // Configure power rails
        pmu.setDC1Voltage(3300);   // Main 3.3V
        pmu.enableDC1();

        // Enable display power
        pmu.setALDO1Voltage(3300);
        pmu.enableALDO1();

        // Enable audio codec power
        pmu.setALDO2Voltage(3300);
        pmu.enableALDO2();

        // Set charging parameters
        pmu.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_500MA);

        Serial.printf("[Main] Battery: %d%%, %s\n",
                      pmu.getBatteryPercent(),
                      pmu.isCharging() ? "charging" : "not charging");
    } else {
        Serial.println("[Main] AXP2101 PMU not found, continuing...");
    }

    // Initialize PSRAM
    if (psramFound()) {
        Serial.printf("[Main] PSRAM: %d bytes free\n", ESP.getFreePsram());
    } else {
        Serial.println("[Main] Warning: PSRAM not found!");
    }
}

void initWiFi() {
    Serial.println("[Main] Connecting to WiFi...");

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 30) {
        delay(500);
        Serial.print(".");
        attempts++;
    }

    if (WiFi.status() == WL_CONNECTED) {
        halState.wifiConnected = true;
        Serial.println();
        Serial.printf("[Main] WiFi connected: %s\n", WiFi.localIP().toString().c_str());
    } else {
        Serial.println();
        Serial.println("[Main] WiFi connection failed!");
        halState.lastError = ErrorType::WIFI_CONNECT_FAILED;
    }
}

void initComponents() {
    Serial.println("[Main] Initializing components...");

    // Display
    if (!displayManager.begin()) {
        Serial.println("[Main] Display init failed!");
        halState.lastError = ErrorType::DISPLAY_INIT_FAILED;
    }

    // HAL Eye
    if (!halEye.create(displayManager.getScreen())) {
        Serial.println("[Main] HAL Eye init failed!");
    }
    halEye.setState(EyeAnimation::STARTUP);

    // Touch
    if (!touchManager.begin()) {
        Serial.println("[Main] Touch init failed!");
        halState.lastError = ErrorType::TOUCH_INIT_FAILED;
    }
    touchManager.setCallback(onTouchEvent);

    // Audio
    if (!audioManager.begin()) {
        Serial.println("[Main] Audio init failed!");
        halState.lastError = ErrorType::AUDIO_INIT_FAILED;
    }
    audioManager.setRecordingCallback(onRecordingComplete);
    audioManager.setPlaybackCallback(onPlaybackComplete);
    audioManager.setVADCallback(onVADEvent);

    // Cloud clients
    whisperClient.begin();
    claudeClient.begin();
    piperClient.begin(PIPER_SERVER_URL);

    #if ENABLE_CAMERA
    // ESP-NOW for camera
    if (!espnowManager.begin()) {
        Serial.println("[Main] ESP-NOW init failed!");
        halState.lastError = ErrorType::ESPNOW_FAILED;
    }
    espnowManager.setImageCallback(onImageReceived);
    espnowManager.setConnectionCallback(onCameraConnection);
    #endif

    Serial.println("[Main] Components initialized");
}

void updateStateMachine() {
    unsigned long now = millis();
    unsigned long elapsed = now - halState.stateStartTime;

    // Update audio level for eye animation
    halEye.setAudioLevel(audioManager.getAudioLevel());

    switch (halState.state) {
        case HalState::BOOT:
            // Handled by initial transition
            break;

        case HalState::IDLE:
            // Check for idle timeout (dim display)
            if (elapsed > IDLE_TIMEOUT_MS) {
                // Could dim display here
            }
            break;

        case HalState::LISTENING:
            // Check for timeout
            if (elapsed > LISTENING_TIMEOUT) {
                Serial.println("[Main] Listening timeout");
                audioManager.stopRecording();
                transitionTo(HalState::IDLE);
            }
            break;

        case HalState::PROCESSING:
            halEye.setStatusText("Thinking...");
            // Check for timeout
            if (elapsed > PROCESSING_TIMEOUT) {
                Serial.println("[Main] Processing timeout");
                halState.lastError = ErrorType::API_TIMEOUT;
                transitionTo(HalState::ERROR);
            }
            break;

        case HalState::SPEAKING:
            // Playback completion handled by callback
            break;

        case HalState::CAMERA_CAPTURE:
            halEye.setStatusText("Looking...");
            if (elapsed > ESPNOW_TIMEOUT_MS) {
                Serial.println("[Main] Camera timeout");
                halState.lastError = ErrorType::CAMERA_TIMEOUT;
                transitionTo(HalState::ERROR);
            }
            break;

        case HalState::ERROR:
            // Show error briefly then return to idle
            if (elapsed > 3000) {
                transitionTo(HalState::IDLE);
            }
            break;

        case HalState::FATAL:
            // Stay in fatal state
            break;
    }

    // Check WiFi connection
    if (halState.wifiConnected && WiFi.status() != WL_CONNECTED) {
        halState.wifiConnected = false;
        handleEvent(HalEvent::WIFI_LOST);
    } else if (!halState.wifiConnected && WiFi.status() == WL_CONNECTED) {
        halState.wifiConnected = true;
        handleEvent(HalEvent::WIFI_RESTORED);
    }
}

void transitionTo(HalState newState) {
    Serial.printf("[Main] State: %s -> %s\n",
                  stateToString(halState.state),
                  stateToString(newState));

    halState.state = newState;
    halState.stateStartTime = millis();
    halState.lastActivityTime = millis();

    // Update eye animation based on state
    switch (newState) {
        case HalState::IDLE:
            halEye.setState(EyeAnimation::IDLE_PULSE);
            halEye.setStatusText("");
            break;

        case HalState::LISTENING:
            halEye.setState(EyeAnimation::LISTENING);
            halEye.setStatusText("Listening...");
            break;

        case HalState::PROCESSING:
            halEye.setState(EyeAnimation::THINKING);
            halEye.setStatusText("Processing...");
            break;

        case HalState::SPEAKING:
            halEye.setState(EyeAnimation::SPEAKING);
            halEye.setStatusText("");
            break;

        case HalState::CAMERA_CAPTURE:
            halEye.setState(EyeAnimation::CAMERA_FLASH);
            halEye.setStatusText("Capturing...");
            break;

        case HalState::ERROR:
            halEye.setState(EyeAnimation::ERROR_FLASH);
            halEye.setStatusText(errorToString(halState.lastError));
            break;

        default:
            break;
    }
}

void handleEvent(HalEvent event) {
    Serial.printf("[Main] Event: %d in state %s\n", (int)event, stateToString(halState.state));

    switch (halState.state) {
        case HalState::IDLE:
            if (event == HalEvent::TOUCH_START) {
                // Start recording
                if (audioManager.startRecording()) {
                    transitionTo(HalState::LISTENING);
                }
            } else if (event == HalEvent::CAMERA_REQUEST) {
                #if ENABLE_CAMERA
                if (espnowManager.requestCapture()) {
                    transitionTo(HalState::CAMERA_CAPTURE);
                }
                #endif
            }
            break;

        case HalState::LISTENING:
            if (event == HalEvent::TOUCH_END || event == HalEvent::SILENCE_DETECTED) {
                audioManager.stopRecording();
                // Recording complete callback will handle transition
            }
            break;

        case HalState::PROCESSING:
            if (event == HalEvent::RESPONSE_READY) {
                // Handled in processing functions
            } else if (event == HalEvent::TIMEOUT) {
                halState.lastError = ErrorType::API_TIMEOUT;
                transitionTo(HalState::ERROR);
            }
            break;

        case HalState::SPEAKING:
            if (event == HalEvent::SPEECH_DONE) {
                transitionTo(HalState::IDLE);
            }
            break;

        case HalState::CAMERA_CAPTURE:
            if (event == HalEvent::IMAGE_RECEIVED) {
                // Process image with Claude vision
                transitionTo(HalState::PROCESSING);
            }
            break;

        default:
            break;
    }

    // Global events
    if (event == HalEvent::WIFI_LOST) {
        Serial.println("[Main] WiFi lost!");
        // Could show warning
    } else if (event == HalEvent::WIFI_RESTORED) {
        Serial.println("[Main] WiFi restored");
    }
}

// Touch callback
void onTouchEvent(TouchGesture gesture, int16_t x, int16_t y) {
    Serial.printf("[Main] Touch: %d at (%d, %d)\n", (int)gesture, x, y);

    if (!touchManager.isTouchOnEye()) {
        return;  // Ignore touches outside the eye
    }

    switch (gesture) {
        case TouchGesture::TAP:
            if (halState.state == HalState::IDLE) {
                handleEvent(HalEvent::TOUCH_START);
            } else if (halState.state == HalState::LISTENING) {
                handleEvent(HalEvent::TOUCH_END);
            }
            break;

        case TouchGesture::LONG_PRESS:
            #if ENABLE_CAMERA
            // Long press for camera capture
            if (halState.state == HalState::IDLE) {
                handleEvent(HalEvent::CAMERA_REQUEST);
            }
            #endif
            break;

        case TouchGesture::DOUBLE_TAP:
            // Could be used for settings or cancel
            break;

        case TouchGesture::SWIPE_UP:
            // Volume up
            audioManager.setVolume(min(100, audioManager.getVolume() + 10));
            break;

        case TouchGesture::SWIPE_DOWN:
            // Volume down
            audioManager.setVolume(max(0, audioManager.getVolume() - 10));
            break;

        default:
            break;
    }
}

// Recording complete callback
void onRecordingComplete(const uint8_t* data, size_t length) {
    Serial.printf("[Main] Recording complete: %d bytes\n", length);

    if (length < 1000) {
        Serial.println("[Main] Recording too short, ignoring");
        transitionTo(HalState::IDLE);
        return;
    }

    transitionTo(HalState::PROCESSING);
    processRecordedAudio();
}

// Process recorded audio through cloud APIs
void processRecordedAudio() {
    halState.subState = ProcessingSubState::UPLOADING_AUDIO;
    halEye.setStatusText("Transcribing...");

    // Step 1: Transcribe audio with Whisper
    String transcription;
    bool success = whisperClient.transcribe(
        audioManager.getRecordedData(),
        audioManager.getRecordedSize(),
        transcription
    );

    if (!success) {
        Serial.println("[Main] Transcription failed: " + whisperClient.getLastError());
        halState.lastError = ErrorType::API_ERROR;
        transitionTo(HalState::ERROR);
        return;
    }

    Serial.println("[Main] User said: " + transcription);

    // Check for camera command
    String lowerText = transcription;
    lowerText.toLowerCase();
    if (lowerText.indexOf("what do you see") >= 0 ||
        lowerText.indexOf("look at") >= 0 ||
        lowerText.indexOf("show me") >= 0) {
        #if ENABLE_CAMERA
        if (espnowManager.isCameraConnected()) {
            espnowManager.requestCapture();
            transitionTo(HalState::CAMERA_CAPTURE);
            return;
        }
        #endif
    }

    // Step 2: Get response from Claude
    halState.subState = ProcessingSubState::THINKING;
    halEye.setStatusText("Thinking...");

    String response;
    success = claudeClient.chat(transcription, response);

    if (!success) {
        Serial.println("[Main] Claude failed: " + claudeClient.getLastError());
        halState.lastError = ErrorType::API_ERROR;
        transitionTo(HalState::ERROR);
        return;
    }

    Serial.println("[Main] HAL says: " + response);

    // Step 3: Speak the response
    speakResponse(response);
}

// Speak response using Piper TTS (HAL 9000 voice)
void speakResponse(const String& text) {
    halState.subState = ProcessingSubState::GENERATING_SPEECH;
    halEye.setStatusText("Speaking...");

    // Get raw PCM audio from Piper server
    size_t audioLength = 0;
    uint32_t sampleRate = 22050;
    uint8_t channels = 1;
    uint8_t bitsPerSample = 16;

    uint8_t* audioData = piperClient.synthesizeRaw(text, &audioLength,
                                                    &sampleRate, &channels, &bitsPerSample);

    if (!audioData || audioLength == 0) {
        Serial.println("[Main] TTS failed: " + piperClient.getLastError());
        transitionTo(HalState::IDLE);
        return;
    }

    transitionTo(HalState::SPEAKING);

    Serial.printf("[Main] Playing %d bytes PCM (%d Hz, %d-bit)\n",
                  audioLength, sampleRate, bitsPerSample);

    // Play the raw PCM audio
    bool playing = audioManager.playAudio(audioData, audioLength);

    if (!playing) {
        Serial.println("[Main] Failed to start playback");
        free(audioData);
        transitionTo(HalState::IDLE);
        return;
    }

    // Estimate duration: bytes / (sampleRate * channels * bytesPerSample)
    uint32_t bytesPerSec = sampleRate * channels * (bitsPerSample / 8);
    uint32_t durationMs = (audioLength * 1000) / bytesPerSec;
    Serial.printf("[Main] Estimated duration: %d ms\n", durationMs);

    // Note: audioManager should handle buffer management
    // The playback callback will trigger state transition
    free(audioData);
}

// Playback complete callback
void onPlaybackComplete() {
    Serial.println("[Main] Playback complete");
    handleEvent(HalEvent::SPEECH_DONE);
}

// VAD callback
void onVADEvent(bool speechDetected) {
    if (!speechDetected && halState.state == HalState::LISTENING) {
        // Silence detected - could auto-stop recording
        // handleEvent(HalEvent::SILENCE_DETECTED);
    }
}

// Image received from camera
void onImageReceived(const uint8_t* data, size_t length) {
    Serial.printf("[Main] Image received: %d bytes\n", length);

    if (halState.state != HalState::CAMERA_CAPTURE) {
        return;
    }

    transitionTo(HalState::PROCESSING);
    halState.subState = ProcessingSubState::THINKING;
    halEye.setStatusText("Analyzing...");

    // Send to Claude with vision
    String response;
    bool success = claudeClient.chatWithImage(
        "What do you see in this image? Describe it briefly.",
        data, length, response
    );

    if (!success) {
        Serial.println("[Main] Vision failed: " + claudeClient.getLastError());
        halState.lastError = ErrorType::API_ERROR;
        transitionTo(HalState::ERROR);
        return;
    }

    Serial.println("[Main] HAL sees: " + response);
    speakResponse(response);
}

// Camera connection callback
void onCameraConnection(bool connected) {
    halState.cameraConnected = connected;
    Serial.printf("[Main] Camera %s\n", connected ? "connected" : "disconnected");
}
