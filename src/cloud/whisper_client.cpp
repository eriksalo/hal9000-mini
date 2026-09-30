// HAL 9000 Mini - OpenAI Whisper Client Implementation
// Speech-to-Text via HTTPS POST

#include "whisper_client.h"
#include "secrets.h"
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

// Global instance
WhisperClient whisperClient;

// API endpoints
static const char* WHISPER_HOST = "api.openai.com";
static const int WHISPER_PORT = 443;
static const char* WHISPER_PATH = "/v1/audio/transcriptions";

// Root CA for api.openai.com (Let's Encrypt)
static const char* OPENAI_ROOT_CA = R"(
-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
)";

WhisperClient::WhisperClient() :
    _initialized(false),
    _busy(false),
    _callback(nullptr),
    _asyncAudioData(nullptr),
    _asyncAudioLength(0),
    _asyncPending(false)
{
}

bool WhisperClient::begin() {
    _initialized = true;
    Serial.println("[Whisper] Client initialized");
    return true;
}

String WhisperClient::buildMultipartBoundary() {
    String boundary = "----ESP32Boundary";
    boundary += String(random(100000, 999999));
    return boundary;
}

bool WhisperClient::transcribe(const uint8_t* audioData, size_t audioLength, String& resultText) {
    if (_busy) {
        _lastError = "Client busy";
        return false;
    }

    _busy = true;
    _lastError = "";

    WiFiClientSecure client;
    client.setCACert(OPENAI_ROOT_CA);
    client.setTimeout(API_TIMEOUT_MS);

    Serial.println("[Whisper] Connecting to API...");

    if (!client.connect(WHISPER_HOST, WHISPER_PORT)) {
        _lastError = "Connection failed";
        _busy = false;
        Serial.println("[Whisper] Connection failed!");
        return false;
    }

    // Build multipart form data
    String boundary = buildMultipartBoundary();

    // Form parts
    String formStart = "--" + boundary + "\r\n";
    formStart += "Content-Disposition: form-data; name=\"file\"; filename=\"audio.wav\"\r\n";
    formStart += "Content-Type: audio/wav\r\n\r\n";

    String formModel = "\r\n--" + boundary + "\r\n";
    formModel += "Content-Disposition: form-data; name=\"model\"\r\n\r\n";
    formModel += WHISPER_MODEL;

    String formLang = "\r\n--" + boundary + "\r\n";
    formLang += "Content-Disposition: form-data; name=\"language\"\r\n\r\n";
    formLang += WHISPER_LANGUAGE;

    String formEnd = "\r\n--" + boundary + "--\r\n";

    size_t contentLength = formStart.length() + audioLength + formModel.length() + formLang.length() + formEnd.length();

    // Send HTTP request
    client.println("POST " + String(WHISPER_PATH) + " HTTP/1.1");
    client.println("Host: " + String(WHISPER_HOST));
    client.println("Authorization: Bearer " + String(OPENAI_API_KEY));
    client.println("Content-Type: multipart/form-data; boundary=" + boundary);
    client.println("Content-Length: " + String(contentLength));
    client.println("Connection: close");
    client.println();

    // Send form data
    client.print(formStart);

    // Send audio in chunks
    size_t sent = 0;
    const size_t chunkSize = 2048;
    while (sent < audioLength) {
        size_t toSend = min(chunkSize, audioLength - sent);
        client.write(audioData + sent, toSend);
        sent += toSend;
        yield();  // Allow WiFi to process
    }

    client.print(formModel);
    client.print(formLang);
    client.print(formEnd);

    Serial.printf("[Whisper] Sent %d bytes, waiting for response...\n", audioLength);

    // Wait for response
    unsigned long timeout = millis() + API_TIMEOUT_MS;
    while (client.connected() && !client.available()) {
        if (millis() > timeout) {
            _lastError = "Response timeout";
            _busy = false;
            client.stop();
            return false;
        }
        delay(10);
    }

    // Read response
    String response;
    bool headersComplete = false;

    while (client.available()) {
        String line = client.readStringUntil('\n');
        if (!headersComplete) {
            if (line == "\r" || line.length() == 0) {
                headersComplete = true;
            }
        } else {
            response += line;
        }
    }

    client.stop();
    _busy = false;

    // Parse JSON response
    if (!parseResponse(response, resultText)) {
        return false;
    }

    Serial.println("[Whisper] Transcription: " + resultText);
    return true;
}

bool WhisperClient::parseResponse(const String& response, String& text) {
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, response);

    if (error) {
        _lastError = "JSON parse error: " + String(error.c_str());
        Serial.println("[Whisper] " + _lastError);
        return false;
    }

    // Check for error response
    if (doc.containsKey("error")) {
        _lastError = doc["error"]["message"].as<String>();
        Serial.println("[Whisper] API error: " + _lastError);
        return false;
    }

    // Extract text
    if (doc.containsKey("text")) {
        text = doc["text"].as<String>();
        return true;
    }

    _lastError = "No text in response";
    return false;
}

void WhisperClient::transcribeAsync(const uint8_t* audioData, size_t audioLength, TranscriptionCallback callback) {
    _callback = callback;
    _asyncAudioData = audioData;
    _asyncAudioLength = audioLength;
    _asyncPending = true;
}

void WhisperClient::update() {
    if (_asyncPending && !_busy) {
        _asyncPending = false;

        String text;
        bool success = transcribe(_asyncAudioData, _asyncAudioLength, text);

        if (_callback) {
            _callback(success, text, _lastError);
        }
    }
}
