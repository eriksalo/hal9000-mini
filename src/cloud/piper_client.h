// HAL 9000 Mini - Piper TTS Client
// Connects to self-hosted Piper server with HAL 9000 voice

#ifndef PIPER_CLIENT_H
#define PIPER_CLIENT_H

#include <Arduino.h>
#include <WiFiClient.h>

class PiperClient {
public:
    PiperClient();

    // Initialize with server URL (e.g., "http://your-ec2-ip:5000")
    void begin(const char* serverUrl);

    // Synthesize text to speech
    // Returns audio data (WAV format) or empty on error
    // Caller must free the returned buffer with free()
    uint8_t* synthesize(const String& text, size_t* audioLength);

    // Synthesize and get raw PCM (no WAV header)
    uint8_t* synthesizeRaw(const String& text, size_t* audioLength,
                          uint32_t* sampleRate, uint8_t* channels, uint8_t* bitsPerSample);

    // Check if server is available
    bool checkHealth();

    // Get last error message
    String getLastError() const { return _lastError; }

    // Configuration
    void setTimeout(uint32_t timeoutMs) { _timeout = timeoutMs; }

private:
    String _serverUrl;
    String _serverHost;
    uint16_t _serverPort;
    String _lastError;
    uint32_t _timeout;

    bool parseUrl(const char* url);
    uint8_t* httpPost(const String& endpoint, const String& jsonBody,
                      size_t* responseLength, const char* expectedContentType);
};

#endif // PIPER_CLIENT_H
