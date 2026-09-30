// HAL 9000 Mini - Audio Manager Header
// Coordinates ES7210 microphone and ES8311 speaker codec

#ifndef AUDIO_MANAGER_H
#define AUDIO_MANAGER_H

#include <Arduino.h>
#include "config.h"
#include "hal_states.h"

// Audio state
enum class AudioState {
    IDLE,
    RECORDING,
    PLAYING,
    STREAMING     // Playing streamed audio
};

// Callback types
typedef void (*RecordingCompleteCallback)(const uint8_t* data, size_t length);
typedef void (*PlaybackCompleteCallback)();
typedef void (*VADCallback)(bool speechDetected);

class AudioManager {
public:
    AudioManager();
    ~AudioManager();

    // Initialize audio hardware
    bool begin();

    // Recording
    bool startRecording();
    bool stopRecording();
    bool isRecording() { return _state == AudioState::RECORDING; }

    // Get recorded audio data (WAV format)
    const uint8_t* getRecordedData() { return _recordBuffer; }
    size_t getRecordedSize() { return _recordedBytes; }

    // Playback
    bool playAudio(const uint8_t* data, size_t length);
    bool playMP3(const uint8_t* data, size_t length);
    bool stopPlayback();
    bool isPlaying() { return _state == AudioState::PLAYING || _state == AudioState::STREAMING; }

    // Streaming playback (for TTS)
    bool startStreamPlayback();
    bool feedStreamData(const uint8_t* data, size_t length);
    bool finishStreamPlayback();

    // Volume control (0-100)
    void setVolume(uint8_t volume);
    uint8_t getVolume() { return _volume; }

    // Get current audio level (for visualization)
    float getAudioLevel() { return _audioLevel; }

    // Callbacks
    void setRecordingCallback(RecordingCompleteCallback cb) { _recordCallback = cb; }
    void setPlaybackCallback(PlaybackCompleteCallback cb) { _playCallback = cb; }
    void setVADCallback(VADCallback cb) { _vadCallback = cb; }

    // Update - call in loop
    void update();

    // Status
    AudioState getState() { return _state; }
    bool isReady() { return _initialized; }

private:
    // Hardware initialization
    bool initMicrophone();
    bool initSpeaker();
    bool initCodecs();

    // VAD processing
    void processVAD(const int16_t* samples, size_t count);

    // WAV header creation
    void createWavHeader(uint8_t* buffer, size_t dataSize);

    // State
    bool _initialized;
    AudioState _state;
    uint8_t _volume;
    float _audioLevel;

    // Recording buffer (in PSRAM)
    uint8_t* _recordBuffer;
    size_t _recordBufferSize;
    size_t _recordedBytes;
    unsigned long _recordStartTime;

    // VAD state
    bool _speechDetected;
    unsigned long _lastSpeechTime;
    unsigned long _silenceStartTime;
    uint32_t _vadThreshold;

    // Streaming buffer
    uint8_t* _streamBuffer;
    size_t _streamBufferSize;
    volatile size_t _streamWritePos;
    volatile size_t _streamReadPos;

    // Callbacks
    RecordingCompleteCallback _recordCallback;
    PlaybackCompleteCallback _playCallback;
    VADCallback _vadCallback;
};

// Global instance
extern AudioManager audioManager;

#endif // AUDIO_MANAGER_H
