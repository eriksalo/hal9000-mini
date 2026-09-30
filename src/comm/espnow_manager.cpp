// HAL 9000 Mini - ESP-NOW Manager Implementation
// Camera communication via ESP-NOW

#include "espnow_manager.h"
#include "secrets.h"
#include <WiFi.h>

// Global instance
ESPNowManager espnowManager;

// Static instance pointer for callbacks
static ESPNowManager* _instance = nullptr;

ESPNowManager::ESPNowManager() :
    _initialized(false),
    _cameraConnected(false),
    _imageReady(false),
    _receiving(false),
    _imageBuffer(nullptr),
    _imageBufferSize(IMAGE_MAX_SIZE),
    _imageLength(0),
    _expectedSize(0),
    _expectedChunks(0),
    _receivedChunks(0),
    _lastPingTime(0),
    _lastPongTime(0),
    _imageStartTime(0),
    _txSequence(0),
    _imageCallback(nullptr),
    _connectionCallback(nullptr)
{
    memset(_peerMac, 0, 6);
    memset(&_peerInfo, 0, sizeof(_peerInfo));
    _instance = this;
}

ESPNowManager::~ESPNowManager() {
    if (_imageBuffer) {
        heap_caps_free(_imageBuffer);
    }
    esp_now_deinit();
    _instance = nullptr;
}

bool ESPNowManager::begin() {
    Serial.println("[ESP-NOW] Initializing...");

    // Allocate image buffer in PSRAM
    _imageBuffer = (uint8_t*)heap_caps_malloc(_imageBufferSize, MALLOC_CAP_SPIRAM);
    if (!_imageBuffer) {
        Serial.println("[ESP-NOW] Failed to allocate image buffer!");
        return false;
    }

    // WiFi must be in station mode for ESP-NOW
    WiFi.mode(WIFI_STA);

    // Initialize ESP-NOW
    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESP-NOW] Init failed!");
        return false;
    }

    // Register callbacks
    esp_now_register_send_cb(onDataSent);
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
    esp_now_register_recv_cb(onDataRecv);
    #else
    esp_now_register_recv_cb((esp_now_recv_cb_t)onDataRecv);
    #endif

    // Set peer MAC from secrets
    uint8_t xiaoMac[] = XIAO_MAC_ADDRESS;
    setPeerAddress(xiaoMac);

    _initialized = true;
    Serial.println("[ESP-NOW] Initialized");

    // Print our MAC address for XIAO configuration
    uint8_t ourMac[6];
    getOurMacAddress(ourMac);
    Serial.printf("[ESP-NOW] Our MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  ourMac[0], ourMac[1], ourMac[2], ourMac[3], ourMac[4], ourMac[5]);

    return true;
}

void ESPNowManager::setPeerAddress(const uint8_t* macAddress) {
    memcpy(_peerMac, macAddress, 6);

    // Remove old peer if exists
    esp_now_del_peer(_peerMac);

    // Add peer
    memcpy(_peerInfo.peer_addr, _peerMac, 6);
    _peerInfo.channel = ESPNOW_CHANNEL;
    _peerInfo.encrypt = false;

    if (esp_now_add_peer(&_peerInfo) != ESP_OK) {
        Serial.println("[ESP-NOW] Failed to add peer");
    } else {
        Serial.printf("[ESP-NOW] Peer set: %02X:%02X:%02X:%02X:%02X:%02X\n",
                      _peerMac[0], _peerMac[1], _peerMac[2],
                      _peerMac[3], _peerMac[4], _peerMac[5]);
    }
}

void ESPNowManager::getOurMacAddress(uint8_t* macOut) {
    WiFi.macAddress(macOut);
}

bool ESPNowManager::ping() {
    if (!_initialized) return false;

    ESPNowHeader header;
    header.type = ESPNowMsgType::PING;
    header.sequence = ++_txSequence;
    header.totalChunks = 0;
    header.chunkIndex = 0;
    header.totalSize = 0;

    esp_err_t result = esp_now_send(_peerMac, (uint8_t*)&header, sizeof(header));
    _lastPingTime = millis();

    return result == ESP_OK;
}

bool ESPNowManager::requestCapture() {
    if (!_initialized) return false;

    // Clear previous image
    clearImage();

    ESPNowHeader header;
    header.type = ESPNowMsgType::CAPTURE_REQUEST;
    header.sequence = ++_txSequence;
    header.totalChunks = 0;
    header.chunkIndex = 0;
    header.totalSize = 0;

    esp_err_t result = esp_now_send(_peerMac, (uint8_t*)&header, sizeof(header));
    _imageStartTime = millis();
    _receiving = true;

    Serial.println("[ESP-NOW] Capture requested");
    return result == ESP_OK;
}

void ESPNowManager::clearImage() {
    _imageReady = false;
    _imageLength = 0;
    _expectedSize = 0;
    _expectedChunks = 0;
    _receivedChunks = 0;
    _receiving = false;
}

// Static callbacks
void ESPNowManager::onDataSent(const uint8_t* mac_addr, esp_now_send_status_t status) {
    if (_instance) {
        // Could track send status here
        if (status != ESP_NOW_SEND_SUCCESS) {
            Serial.println("[ESP-NOW] Send failed");
        }
    }
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void ESPNowManager::onDataRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    if (_instance) {
        _instance->handleReceivedData(info->src_addr, data, len);
    }
}
#else
void ESPNowManager::onDataRecv(const uint8_t* mac, const uint8_t* data, int len) {
    if (_instance) {
        _instance->handleReceivedData(mac, data, len);
    }
}
#endif

void ESPNowManager::handleReceivedData(const uint8_t* mac, const uint8_t* data, int len) {
    if (len < sizeof(ESPNowHeader)) {
        Serial.println("[ESP-NOW] Packet too short");
        return;
    }

    const ESPNowHeader* header = (const ESPNowHeader*)data;
    const uint8_t* payload = data + sizeof(ESPNowHeader);
    size_t payloadLen = len - sizeof(ESPNowHeader);

    switch (header->type) {
        case ESPNowMsgType::PONG:
            _lastPongTime = millis();
            _cameraConnected = true;
            if (_connectionCallback) {
                _connectionCallback(true);
            }
            Serial.println("[ESP-NOW] Pong received - camera connected");
            break;

        case ESPNowMsgType::IMAGE_START:
            handleImageStart(header);
            break;

        case ESPNowMsgType::IMAGE_DATA:
            handleImageData(header, payload, payloadLen);
            break;

        case ESPNowMsgType::IMAGE_END:
            handleImageEnd(header);
            break;

        case ESPNowMsgType::ERROR:
            Serial.println("[ESP-NOW] Error from camera");
            _receiving = false;
            break;

        default:
            Serial.printf("[ESP-NOW] Unknown message type: 0x%02X\n", (uint8_t)header->type);
            break;
    }
}

void ESPNowManager::handleImageStart(const ESPNowHeader* header) {
    _expectedSize = header->totalSize;
    _expectedChunks = header->totalChunks;
    _receivedChunks = 0;
    _imageLength = 0;
    _imageReady = false;
    _receiving = true;

    Serial.printf("[ESP-NOW] Image start: %d bytes, %d chunks\n", _expectedSize, _expectedChunks);
}

void ESPNowManager::handleImageData(const ESPNowHeader* header, const uint8_t* data, size_t len) {
    if (!_receiving) {
        Serial.println("[ESP-NOW] Unexpected image data");
        return;
    }

    // Check if we have room
    if (_imageLength + len > _imageBufferSize) {
        Serial.println("[ESP-NOW] Image buffer overflow!");
        _receiving = false;
        return;
    }

    // Copy data to buffer
    memcpy(_imageBuffer + _imageLength, data, len);
    _imageLength += len;
    _receivedChunks++;

    // Progress indicator
    if (_receivedChunks % 10 == 0) {
        Serial.printf("[ESP-NOW] Received chunk %d/%d\n", _receivedChunks, _expectedChunks);
    }
}

void ESPNowManager::handleImageEnd(const ESPNowHeader* header) {
    if (!_receiving) {
        return;
    }

    _receiving = false;
    _imageReady = true;

    unsigned long elapsed = millis() - _imageStartTime;
    Serial.printf("[ESP-NOW] Image complete: %d bytes in %d ms\n", _imageLength, elapsed);

    // Notify callback
    if (_imageCallback && _imageLength > 0) {
        _imageCallback(_imageBuffer, _imageLength);
    }
}

void ESPNowManager::update() {
    if (!_initialized) return;

    // Periodic ping to check connection
    if (millis() - _lastPingTime > 5000) {
        ping();
    }

    // Check for connection timeout
    if (_cameraConnected && millis() - _lastPongTime > 15000) {
        _cameraConnected = false;
        if (_connectionCallback) {
            _connectionCallback(false);
        }
        Serial.println("[ESP-NOW] Camera connection lost");
    }

    // Check for image transfer timeout
    if (_receiving && millis() - _imageStartTime > ESPNOW_TIMEOUT_MS) {
        Serial.println("[ESP-NOW] Image transfer timeout");
        _receiving = false;
    }
}
