// HAL 9000 Mini - Claude API Client Header
// Conversation AI with HAL 9000 personality

#ifndef CLAUDE_CLIENT_H
#define CLAUDE_CLIENT_H

#include <Arduino.h>
#include <vector>
#include "config.h"
#include "hal_states.h"

// Message role
enum class MessageRole {
    USER,
    ASSISTANT
};

// Conversation message structure
struct ChatMessage {
    MessageRole role;
    String content;
};

// Callback type for response
typedef void (*ResponseCallback)(bool success, const String& response, const String& error);

class ClaudeClient {
public:
    ClaudeClient();

    // Initialize client
    bool begin();

    // Send message and get response (blocking)
    bool chat(const String& userMessage, String& response);

    // Send message with image (for vision)
    bool chatWithImage(const String& userMessage, const uint8_t* imageData, size_t imageLength, String& response);

    // Async chat
    void chatAsync(const String& userMessage, ResponseCallback callback);

    // Conversation management
    void clearConversation();
    void addSystemMessage(const String& message);
    size_t getConversationLength() { return _conversation.size(); }

    // Check if busy
    bool isBusy() { return _busy; }

    // Get last error
    const String& getLastError() { return _lastError; }

    // Update - call in loop for async operations
    void update();

    // Set custom system prompt
    void setSystemPrompt(const String& prompt) { _systemPrompt = prompt; }

private:
    // Build request JSON
    String buildRequestBody(const String& userMessage, const uint8_t* imageData = nullptr, size_t imageLength = 0);

    // Parse JSON response
    bool parseResponse(const String& response, String& text);

    // Trim conversation history if too long
    void trimConversation();

    // State
    bool _initialized;
    bool _busy;
    String _lastError;
    String _systemPrompt;

    // Conversation history
    std::vector<ChatMessage> _conversation;

    // Async state
    ResponseCallback _callback;
    String _asyncMessage;
    bool _asyncPending;
};

// Global instance
extern ClaudeClient claudeClient;

// HAL 9000 system prompt
extern const char* HAL_SYSTEM_PROMPT;

#endif // CLAUDE_CLIENT_H
