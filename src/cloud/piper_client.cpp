// HAL 9000 Mini - Piper TTS Client Implementation

#include "piper_client.h"
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "config.h"

PiperClient::PiperClient() :
    _serverPort(5000),
    _timeout(30000)  // 30 second default timeout
{
}

void PiperClient::begin(const char* serverUrl) {
    _serverUrl = serverUrl;
    parseUrl(serverUrl);
    Serial.printf("[Piper] Client initialized: %s:%d\n", _serverHost.c_str(), _serverPort);
}

bool PiperClient::parseUrl(const char* url) {
    String urlStr = url;

    // Remove protocol prefix
    if (urlStr.startsWith("http://")) {
        urlStr = urlStr.substring(7);
    } else if (urlStr.startsWith("https://")) {
        urlStr = urlStr.substring(8);
    }

    // Find port
    int colonPos = urlStr.indexOf(':');
    int slashPos = urlStr.indexOf('/');

    if (colonPos > 0) {
        _serverHost = urlStr.substring(0, colonPos);
        if (slashPos > colonPos) {
            _serverPort = urlStr.substring(colonPos + 1, slashPos).toInt();
        } else {
            _serverPort = urlStr.substring(colonPos + 1).toInt();
        }
    } else {
        if (slashPos > 0) {
            _serverHost = urlStr.substring(0, slashPos);
        } else {
            _serverHost = urlStr;
        }
        _serverPort = 5000;  // Default Piper port
    }

    return true;
}

bool PiperClient::checkHealth() {
    HTTPClient http;
    String url = "http://" + _serverHost + ":" + String(_serverPort) + "/health";

    http.begin(url);
    http.setTimeout(_timeout);

    int httpCode = http.GET();

    if (httpCode == HTTP_CODE_OK) {
        String response = http.getString();
        http.end();

        JsonDocument doc;
        if (deserializeJson(doc, response) == DeserializationError::Ok) {
            if (doc["status"] == "ok") {
                Serial.println("[Piper] Server health check OK");
                return true;
            }
        }
    }

    _lastError = "Health check failed: " + String(httpCode);
    Serial.printf("[Piper] %s\n", _lastError.c_str());
    http.end();
    return false;
}

uint8_t* PiperClient::synthesize(const String& text, size_t* audioLength) {
    *audioLength = 0;

    Serial.printf("[Piper] Synthesizing: \"%s\"\n", text.substring(0, 50).c_str());

    // Build JSON request
    JsonDocument doc;
    doc["text"] = text;
    String jsonBody;
    serializeJson(doc, jsonBody);

    return httpPost("/synthesize", jsonBody, audioLength, "audio/wav");
}

uint8_t* PiperClient::synthesizeRaw(const String& text, size_t* audioLength,
                                    uint32_t* sampleRate, uint8_t* channels, uint8_t* bitsPerSample) {
    *audioLength = 0;
    *sampleRate = 22050;  // Piper default
    *channels = 1;
    *bitsPerSample = 16;

    Serial.printf("[Piper] Synthesizing raw: \"%s\"\n", text.substring(0, 50).c_str());

    // Build JSON request
    JsonDocument doc;
    doc["text"] = text;
    String jsonBody;
    serializeJson(doc, jsonBody);

    HTTPClient http;
    String url = "http://" + _serverHost + ":" + String(_serverPort) + "/synthesize_raw";

    http.begin(url);
    http.setTimeout(_timeout);
    http.addHeader("Content-Type", "application/json");

    int httpCode = http.POST(jsonBody);

    if (httpCode == HTTP_CODE_OK) {
        // Get sample rate from headers
        if (http.hasHeader("X-Sample-Rate")) {
            *sampleRate = http.header("X-Sample-Rate").toInt();
        }
        if (http.hasHeader("X-Channels")) {
            *channels = http.header("X-Channels").toInt();
        }
        if (http.hasHeader("X-Bits")) {
            *bitsPerSample = http.header("X-Bits").toInt();
        }

        size_t len = http.getSize();
        if (len > 0 && len < 1024 * 1024) {  // Max 1MB
            uint8_t* buffer = (uint8_t*)malloc(len);
            if (buffer) {
                WiFiClient* stream = http.getStreamPtr();
                size_t bytesRead = 0;
                while (bytesRead < len && http.connected()) {
                    size_t available = stream->available();
                    if (available) {
                        size_t toRead = min(available, len - bytesRead);
                        stream->readBytes(buffer + bytesRead, toRead);
                        bytesRead += toRead;
                    }
                    delay(1);
                }

                *audioLength = bytesRead;
                Serial.printf("[Piper] Received %d bytes raw PCM (%d Hz)\n", bytesRead, *sampleRate);
                http.end();
                return buffer;
            }
        }
        _lastError = "Failed to allocate buffer";
    } else {
        _lastError = "HTTP error: " + String(httpCode);
    }

    Serial.printf("[Piper] Error: %s\n", _lastError.c_str());
    http.end();
    return nullptr;
}

uint8_t* PiperClient::httpPost(const String& endpoint, const String& jsonBody,
                               size_t* responseLength, const char* expectedContentType) {
    HTTPClient http;
    String url = "http://" + _serverHost + ":" + String(_serverPort) + endpoint;

    http.begin(url);
    http.setTimeout(_timeout);
    http.addHeader("Content-Type", "application/json");

    unsigned long startTime = millis();
    int httpCode = http.POST(jsonBody);
    unsigned long elapsed = millis() - startTime;

    Serial.printf("[Piper] Request took %lu ms, code: %d\n", elapsed, httpCode);

    if (httpCode == HTTP_CODE_OK) {
        // Check content type
        String contentType = http.header("Content-Type");
        if (!contentType.startsWith(expectedContentType)) {
            Serial.printf("[Piper] Warning: unexpected content type: %s\n", contentType.c_str());
        }

        size_t len = http.getSize();
        Serial.printf("[Piper] Response size: %d bytes\n", len);

        if (len > 0 && len < 1024 * 1024) {  // Max 1MB audio
            uint8_t* buffer = (uint8_t*)malloc(len);
            if (buffer) {
                WiFiClient* stream = http.getStreamPtr();
                size_t bytesRead = 0;

                while (bytesRead < len && http.connected()) {
                    size_t available = stream->available();
                    if (available) {
                        size_t toRead = min(available, len - bytesRead);
                        stream->readBytes(buffer + bytesRead, toRead);
                        bytesRead += toRead;
                    }
                    delay(1);
                }

                *responseLength = bytesRead;
                Serial.printf("[Piper] Received %d bytes audio\n", bytesRead);
                http.end();
                return buffer;
            } else {
                _lastError = "Failed to allocate " + String(len) + " bytes";
            }
        } else if (len == 0) {
            _lastError = "Empty response";
        } else {
            _lastError = "Response too large: " + String(len);
        }
    } else if (httpCode > 0) {
        // HTTP error with response
        String errorBody = http.getString();
        JsonDocument errorDoc;
        if (deserializeJson(errorDoc, errorBody) == DeserializationError::Ok) {
            _lastError = errorDoc["error"].as<String>();
        } else {
            _lastError = "HTTP " + String(httpCode);
        }
    } else {
        // Connection error
        _lastError = "Connection failed: " + String(httpCode);
    }

    Serial.printf("[Piper] Error: %s\n", _lastError.c_str());
    http.end();
    return nullptr;
}
