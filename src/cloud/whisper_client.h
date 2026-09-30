// HAL 9000 Mini - OpenAI Whisper Client Header
// Speech-to-Text via OpenAI API

#ifndef WHISPER_CLIENT_H
#define WHISPER_CLIENT_H

#include <Arduino.h>
#include "config.h"

// Callback type for transcription result
typedef void (*TranscriptionCallback)(bool success, const String& text, const String& error);

class WhisperClient {
public:
    WhisperClient();

    // Initialize client
    bool begin();

    // Transcribe audio data (WAV format)
    // This is blocking - use transcribeAsync for non-blocking
    bool transcribe(const uint8_t* audioData, size_t audioLength, String& resultText);

    // Async transcription
    void transcribeAsync(const uint8_t* audioData, size_t audioLength, TranscriptionCallback callback);

    // Check if transcription is in progress
    bool isBusy() { return _busy; }

    // Get last error
    const String& getLastError() { return _lastError; }

    // Update - call in loop for async operations
    void update();

private:
    // Build multipart form data for audio upload
    String buildMultipartBoundary();
    size_t buildMultipartRequest(const uint8_t* audioData, size_t audioLength,
                                  const String& boundary, uint8_t* buffer, size_t bufferSize);

    // Parse JSON response
    bool parseResponse(const String& response, String& text);

    // State
    bool _initialized;
    bool _busy;
    String _lastError;

    // Async operation state
    TranscriptionCallback _callback;
    const uint8_t* _asyncAudioData;
    size_t _asyncAudioLength;
    bool _asyncPending;
};

// Global instance
extern WhisperClient whisperClient;

#endif // WHISPER_CLIENT_H
