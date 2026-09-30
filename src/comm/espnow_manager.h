// HAL 9000 Mini - ESP-NOW Manager Header
// Communication with XIAO ESP32-S3 Sense camera

#ifndef ESPNOW_MANAGER_H
#define ESPNOW_MANAGER_H

#include <Arduino.h>
#include <esp_now.h>
#include "config.h"

// Message types
enum class ESPNowMsgType : uint8_t {
    PING = 0x01,            // Connectivity check
    PONG = 0x02,            // Response to ping
    CAPTURE_REQUEST = 0x10,  // Request image capture
    IMAGE_START = 0x20,      // Image transfer start (contains total size)
    IMAGE_DATA = 0x21,       // Image data chunk
    IMAGE_END = 0x22,        // Image transfer complete
    ERROR = 0xFF            // Error message
};

// Message header structure
struct ESPNowHeader {
    ESPNowMsgType type;
    uint16_t sequence;
    uint16_t totalChunks;    // For IMAGE_START: total number of chunks
    uint16_t chunkIndex;     // For IMAGE_DATA: current chunk index
    uint32_t totalSize;      // For IMAGE_START: total image size
} __attribute__((packed));

// Max payload per packet
#define ESPNOW_MAX_PAYLOAD  (250 - sizeof(ESPNowHeader))

// Callbacks
typedef void (*ImageReceivedCallback)(const uint8_t* imageData, size_t imageLength);
typedef void (*ConnectionCallback)(bool connected);

class ESPNowManager {
public:
    ESPNowManager();
    ~ESPNowManager();

    // Initialize ESP-NOW
    bool begin();

    // Set peer (XIAO camera) MAC address
    void setPeerAddress(const uint8_t* macAddress);

    // Request image capture from XIAO
    bool requestCapture();

    // Check camera connection
    bool ping();
    bool isCameraConnected() { return _cameraConnected; }

    // Get received image
    const uint8_t* getImageData() { return _imageBuffer; }
    size_t getImageLength() { return _imageLength; }
    bool isImageReady() { return _imageReady; }
    void clearImage();

    // Callbacks
    void setImageCallback(ImageReceivedCallback callback) { _imageCallback = callback; }
    void setConnectionCallback(ConnectionCallback callback) { _connectionCallback = callback; }

    // Update - call in loop
    void update();

    // Get our MAC address (for XIAO configuration)
    void getOurMacAddress(uint8_t* macOut);

private:
    // ESP-NOW callbacks (static for C callback compatibility)
    static void onDataSent(const uint8_t* mac_addr, esp_now_send_status_t status);
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
    static void onDataRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len);
    #else
    static void onDataRecv(const uint8_t* mac, const uint8_t* data, int len);
    #endif

    // Internal handlers
    void handleReceivedData(const uint8_t* mac, const uint8_t* data, int len);
    void handleImageStart(const ESPNowHeader* header);
    void handleImageData(const ESPNowHeader* header, const uint8_t* data, size_t len);
    void handleImageEnd(const ESPNowHeader* header);

    // State
    bool _initialized;
    bool _cameraConnected;
    bool _imageReady;
    bool _receiving;

    // Peer info
    uint8_t _peerMac[6];
    esp_now_peer_info_t _peerInfo;

    // Image buffer (in PSRAM)
    uint8_t* _imageBuffer;
    size_t _imageBufferSize;
    size_t _imageLength;
    size_t _expectedSize;
    uint16_t _expectedChunks;
    uint16_t _receivedChunks;

    // Timing
    unsigned long _lastPingTime;
    unsigned long _lastPongTime;
    unsigned long _imageStartTime;

    // Sequence tracking
    uint16_t _txSequence;

    // Callbacks
    ImageReceivedCallback _imageCallback;
    ConnectionCallback _connectionCallback;
};

// Global instance
extern ESPNowManager espnowManager;

#endif // ESPNOW_MANAGER_H
