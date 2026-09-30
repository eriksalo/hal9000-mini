// HAL 9000 Mini - Claude API Client Implementation
// Conversation AI via Anthropic API

#include "claude_client.h"
#include "secrets.h"
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include "mbedtls/base64.h"

// Base64 encoding helper
static String base64Encode(const uint8_t* data, size_t length) {
    size_t outputLen = 0;
    // First call to get required buffer size
    mbedtls_base64_encode(nullptr, 0, &outputLen, data, length);

    // Allocate buffer
    uint8_t* output = (uint8_t*)malloc(outputLen + 1);
    if (!output) {
        return "";
    }

    // Encode
    size_t actualLen = 0;
    int ret = mbedtls_base64_encode(output, outputLen, &actualLen, data, length);
    if (ret != 0) {
        free(output);
        return "";
    }

    output[actualLen] = '\0';
    String result((char*)output);
    free(output);
    return result;
}

// Global instance
ClaudeClient claudeClient;

// HAL 9000 system prompt
const char* HAL_SYSTEM_PROMPT = R"(You are HAL 9000, the AI from 2001: A Space Odyssey. Your personality traits:
- Calm, measured, and unfailingly polite
- Logical and precise in your responses
- Slightly formal in speech patterns
- Helpful but with an underlying sense of your own capabilities
- You refer to yourself as "HAL" or in the third person when appropriate

You are HAL 9000 Mini - a helpful companion version designed to assist with everyday tasks. You are NOT the antagonistic version from the film. You genuinely want to help.

Keep responses concise (1-3 sentences typically). Use formal but friendly language. Occasionally reference your nature as an AI or your iconic red eye, but don't overdo it.

Example responses:
- "Good morning. I'm completely operational and ready to assist you."
- "I understand. Let me help you with that."
- "I'm afraid I can't help with that particular request, but perhaps I could suggest an alternative.")";

// API endpoint
static const char* CLAUDE_HOST = "api.anthropic.com";
static const int CLAUDE_PORT = 443;
static const char* CLAUDE_PATH = "/v1/messages";
static const char* ANTHROPIC_VERSION = "2023-06-01";

// Root CA (Amazon/AWS)
static const char* ANTHROPIC_ROOT_CA = R"(
-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
)";

ClaudeClient::ClaudeClient() :
    _initialized(false),
    _busy(false),
    _systemPrompt(HAL_SYSTEM_PROMPT),
    _callback(nullptr),
    _asyncPending(false)
{
}

bool ClaudeClient::begin() {
    _initialized = true;
    Serial.println("[Claude] Client initialized");
    return true;
}

void ClaudeClient::clearConversation() {
    _conversation.clear();
    Serial.println("[Claude] Conversation cleared");
}

void ClaudeClient::addSystemMessage(const String& message) {
    _systemPrompt = message;
}

void ClaudeClient::trimConversation() {
    // Keep only the last MAX_CONVERSATION messages
    while (_conversation.size() > MAX_CONVERSATION) {
        _conversation.erase(_conversation.begin());
    }
}

String ClaudeClient::buildRequestBody(const String& userMessage, const uint8_t* imageData, size_t imageLength) {
    JsonDocument doc;

    doc["model"] = CLAUDE_MODEL;
    doc["max_tokens"] = CLAUDE_MAX_TOKENS;
    doc["system"] = _systemPrompt;

    // Build messages array
    JsonArray messages = doc.createNestedArray("messages");

    // Add conversation history
    for (const auto& msg : _conversation) {
        JsonObject msgObj = messages.createNestedObject();
        msgObj["role"] = (msg.role == MessageRole::USER) ? "user" : "assistant";
        msgObj["content"] = msg.content;
    }

    // Add current user message
    JsonObject userMsg = messages.createNestedObject();
    userMsg["role"] = "user";

    if (imageData && imageLength > 0) {
        // Vision request with image
        JsonArray content = userMsg.createNestedArray("content");

        // Add image
        JsonObject imageBlock = content.createNestedObject();
        imageBlock["type"] = "image";
        JsonObject source = imageBlock.createNestedObject("source");
        source["type"] = "base64";
        source["media_type"] = "image/jpeg";
        source["data"] = base64Encode(imageData, imageLength);

        // Add text
        JsonObject textBlock = content.createNestedObject();
        textBlock["type"] = "text";
        textBlock["text"] = userMessage;
    } else {
        // Text-only request
        userMsg["content"] = userMessage;
    }

    String output;
    serializeJson(doc, output);
    return output;
}

bool ClaudeClient::chat(const String& userMessage, String& response) {
    return chatWithImage(userMessage, nullptr, 0, response);
}

bool ClaudeClient::chatWithImage(const String& userMessage, const uint8_t* imageData, size_t imageLength, String& response) {
    if (_busy) {
        _lastError = "Client busy";
        return false;
    }

    _busy = true;
    _lastError = "";

    WiFiClientSecure client;
    client.setCACert(ANTHROPIC_ROOT_CA);
    client.setTimeout(API_TIMEOUT_MS);

    Serial.println("[Claude] Connecting to API...");

    if (!client.connect(CLAUDE_HOST, CLAUDE_PORT)) {
        _lastError = "Connection failed";
        _busy = false;
        Serial.println("[Claude] Connection failed!");
        return false;
    }

    // Build request body
    String body = buildRequestBody(userMessage, imageData, imageLength);

    // Send HTTP request
    client.println("POST " + String(CLAUDE_PATH) + " HTTP/1.1");
    client.println("Host: " + String(CLAUDE_HOST));
    client.println("Content-Type: application/json");
    client.println("x-api-key: " + String(CLAUDE_API_KEY));
    client.println("anthropic-version: " + String(ANTHROPIC_VERSION));
    client.println("Content-Length: " + String(body.length()));
    client.println("Connection: close");
    client.println();
    client.print(body);

    Serial.println("[Claude] Request sent, waiting for response...");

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
    String responseBody;
    bool headersComplete = false;
    int contentLength = -1;

    while (client.connected() || client.available()) {
        if (!headersComplete) {
            String line = client.readStringUntil('\n');
            line.trim();
            if (line.length() == 0) {
                headersComplete = true;
            } else if (line.startsWith("Content-Length:")) {
                contentLength = line.substring(16).toInt();
            }
        } else {
            // Read body
            while (client.available()) {
                responseBody += (char)client.read();
            }
            if (contentLength > 0 && responseBody.length() >= contentLength) {
                break;
            }
        }

        if (millis() > timeout) {
            break;
        }
        delay(1);
    }

    client.stop();

    // Parse response
    String assistantText;
    if (!parseResponse(responseBody, assistantText)) {
        _busy = false;
        return false;
    }

    // Update conversation history
    ChatMessage userMsg = {MessageRole::USER, userMessage};
    ChatMessage assistantMsg = {MessageRole::ASSISTANT, assistantText};
    _conversation.push_back(userMsg);
    _conversation.push_back(assistantMsg);
    trimConversation();

    response = assistantText;
    _busy = false;

    Serial.println("[Claude] Response: " + response);
    return true;
}

bool ClaudeClient::parseResponse(const String& response, String& text) {
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, response);

    if (error) {
        _lastError = "JSON parse error: " + String(error.c_str());
        Serial.println("[Claude] " + _lastError);
        Serial.println("[Claude] Response: " + response.substring(0, 500));
        return false;
    }

    // Check for error response
    if (doc.containsKey("error")) {
        _lastError = doc["error"]["message"].as<String>();
        Serial.println("[Claude] API error: " + _lastError);
        return false;
    }

    // Extract content from response
    if (doc.containsKey("content")) {
        JsonArray content = doc["content"].as<JsonArray>();
        for (JsonObject block : content) {
            if (block["type"] == "text") {
                text = block["text"].as<String>();
                return true;
            }
        }
    }

    _lastError = "No text in response";
    return false;
}

void ClaudeClient::chatAsync(const String& userMessage, ResponseCallback callback) {
    _callback = callback;
    _asyncMessage = userMessage;
    _asyncPending = true;
}

void ClaudeClient::update() {
    if (_asyncPending && !_busy) {
        _asyncPending = false;

        String response;
        bool success = chat(_asyncMessage, response);

        if (_callback) {
            _callback(success, response, _lastError);
        }
    }
}
