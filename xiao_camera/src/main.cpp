// HAL 9000 Mini - XIAO Camera Module
// XIAO ESP32-S3 Sense with OV2640 camera
// Communicates with main Waveshare unit via ESP-NOW

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_camera.h>

// =============================================================================
// Configuration
// =============================================================================

// MAC address of the Waveshare ESP32-S3 (UPDATE THIS!)
// Get this from the Waveshare's serial output
uint8_t waveshareMac[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// ESP-NOW channel (must match Waveshare)
#define ESPNOW_CHANNEL 1

// =============================================================================
// Camera Pin Configuration (XIAO ESP32-S3 Sense)
// =============================================================================
#define PWDN_GPIO_NUM     -1
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM     10
#define SIOD_GPIO_NUM     40
#define SIOC_GPIO_NUM     39

#define Y9_GPIO_NUM       48
#define Y8_GPIO_NUM       11
#define Y7_GPIO_NUM       12
#define Y6_GPIO_NUM       14
#define Y5_GPIO_NUM       16
#define Y4_GPIO_NUM       18
#define Y3_GPIO_NUM       17
#define Y2_GPIO_NUM       15
#define VSYNC_GPIO_NUM    38
#define HREF_GPIO_NUM     47
#define PCLK_GPIO_NUM     13

// LED indicator
#define LED_PIN           21

// =============================================================================
// ESP-NOW Message Types (must match Waveshare)
// =============================================================================
enum class ESPNowMsgType : uint8_t {
    PING = 0x01,
    PONG = 0x02,
    CAPTURE_REQUEST = 0x10,
    IMAGE_START = 0x20,
    IMAGE_DATA = 0x21,
    IMAGE_END = 0x22,
    ERROR = 0xFF
};

struct ESPNowHeader {
    ESPNowMsgType type;
    uint16_t sequence;
    uint16_t totalChunks;
    uint16_t chunkIndex;
    uint32_t totalSize;
} __attribute__((packed));

#define ESPNOW_MAX_PAYLOAD (250 - sizeof(ESPNowHeader))

// =============================================================================
// Global State
// =============================================================================
esp_now_peer_info_t peerInfo;
bool peerRegistered = false;
uint16_t txSequence = 0;
volatile bool captureRequested = false;
unsigned long lastActivity = 0;

// =============================================================================
// Function Prototypes
// =============================================================================
bool initCamera();
bool initESPNow();
void sendPong();
void captureAndSend();
void sendError(const char* message);

// ESP-NOW callbacks
void onDataSent(const uint8_t* mac_addr, esp_now_send_status_t status);
void onDataRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len);

// =============================================================================
// Setup
// =============================================================================
void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n================================");
    Serial.println("  HAL 9000 Mini - Camera Unit");
    Serial.println("================================\n");

    // Initialize LED
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);

    // Initialize camera
    if (!initCamera()) {
        Serial.println("[Camera] Init failed!");
        while (1) {
            digitalWrite(LED_PIN, !digitalRead(LED_PIN));
            delay(200);
        }
    }

    // Initialize ESP-NOW
    if (!initESPNow()) {
        Serial.println("[ESP-NOW] Init failed!");
        while (1) {
            digitalWrite(LED_PIN, !digitalRead(LED_PIN));
            delay(500);
        }
    }

    // Print our MAC address
    uint8_t mac[6];
    WiFi.macAddress(mac);
    Serial.printf("[Camera] Our MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    Serial.println("[Camera] Add this MAC to secrets.h on the Waveshare!");

    Serial.println("\n[Camera] Ready and waiting for commands...\n");

    // Indicate ready
    for (int i = 0; i < 3; i++) {
        digitalWrite(LED_PIN, HIGH);
        delay(100);
        digitalWrite(LED_PIN, LOW);
        delay(100);
    }
}

// =============================================================================
// Main Loop
// =============================================================================
void loop() {
    // Handle capture requests
    if (captureRequested) {
        captureRequested = false;
        digitalWrite(LED_PIN, HIGH);
        captureAndSend();
        digitalWrite(LED_PIN, LOW);
    }

    // Heartbeat LED
    if (millis() - lastActivity > 5000) {
        digitalWrite(LED_PIN, HIGH);
        delay(50);
        digitalWrite(LED_PIN, LOW);
        lastActivity = millis();
    }

    delay(10);
}

// =============================================================================
// Camera Initialization
// =============================================================================
bool initCamera() {
    Serial.println("[Camera] Initializing OV2640...");

    camera_config_t config;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;
    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sccb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size = FRAMESIZE_QVGA;  // 320x240
    config.jpeg_quality = 12;            // 0-63, lower = better quality
    config.fb_count = 1;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;

    // Camera init
    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        Serial.printf("[Camera] Init failed: 0x%x\n", err);
        return false;
    }

    // Get sensor and adjust settings
    sensor_t* s = esp_camera_sensor_get();
    if (s) {
        s->set_brightness(s, 0);     // -2 to 2
        s->set_contrast(s, 0);       // -2 to 2
        s->set_saturation(s, 0);     // -2 to 2
        s->set_special_effect(s, 0); // 0 = No Effect
        s->set_whitebal(s, 1);       // 0 = disable, 1 = enable
        s->set_awb_gain(s, 1);       // 0 = disable, 1 = enable
        s->set_wb_mode(s, 0);        // 0 to 4 - if awb_gain enabled
        s->set_exposure_ctrl(s, 1);  // 0 = disable, 1 = enable
        s->set_aec2(s, 0);           // 0 = disable, 1 = enable
        s->set_gain_ctrl(s, 1);      // 0 = disable, 1 = enable
        s->set_agc_gain(s, 0);       // 0 to 30
        s->set_gainceiling(s, (gainceiling_t)0);  // 0 to 6
        s->set_bpc(s, 0);            // 0 = disable, 1 = enable
        s->set_wpc(s, 1);            // 0 = disable, 1 = enable
        s->set_raw_gma(s, 1);        // 0 = disable, 1 = enable
        s->set_lenc(s, 1);           // 0 = disable, 1 = enable
        s->set_hmirror(s, 0);        // 0 = disable, 1 = enable
        s->set_vflip(s, 0);          // 0 = disable, 1 = enable
        s->set_dcw(s, 1);            // 0 = disable, 1 = enable
    }

    Serial.println("[Camera] Initialized successfully");
    return true;
}

// =============================================================================
// ESP-NOW Initialization
// =============================================================================
bool initESPNow() {
    Serial.println("[ESP-NOW] Initializing...");

    // Set WiFi mode
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();

    // Initialize ESP-NOW
    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESP-NOW] Init failed!");
        return false;
    }

    // Register callbacks
    esp_now_register_send_cb(onDataSent);
    esp_now_register_recv_cb(onDataRecv);

    // Register peer (Waveshare)
    memcpy(peerInfo.peer_addr, waveshareMac, 6);
    peerInfo.channel = ESPNOW_CHANNEL;
    peerInfo.encrypt = false;

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("[ESP-NOW] Failed to add peer");
        // Continue anyway - will be added when we receive from Waveshare
    } else {
        peerRegistered = true;
        Serial.printf("[ESP-NOW] Peer: %02X:%02X:%02X:%02X:%02X:%02X\n",
                      waveshareMac[0], waveshareMac[1], waveshareMac[2],
                      waveshareMac[3], waveshareMac[4], waveshareMac[5]);
    }

    Serial.println("[ESP-NOW] Initialized");
    return true;
}

// =============================================================================
// ESP-NOW Callbacks
// =============================================================================
void onDataSent(const uint8_t* mac_addr, esp_now_send_status_t status) {
    if (status != ESP_NOW_SEND_SUCCESS) {
        Serial.println("[ESP-NOW] Send failed");
    }
}

void onDataRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    lastActivity = millis();

    if (len < sizeof(ESPNowHeader)) {
        return;
    }

    const ESPNowHeader* header = (const ESPNowHeader*)data;

    // Auto-register peer if needed
    if (!peerRegistered) {
        memcpy(waveshareMac, info->src_addr, 6);
        memcpy(peerInfo.peer_addr, waveshareMac, 6);
        if (esp_now_add_peer(&peerInfo) == ESP_OK) {
            peerRegistered = true;
            Serial.printf("[ESP-NOW] Auto-registered peer: %02X:%02X:%02X:%02X:%02X:%02X\n",
                          waveshareMac[0], waveshareMac[1], waveshareMac[2],
                          waveshareMac[3], waveshareMac[4], waveshareMac[5]);
        }
    }

    switch (header->type) {
        case ESPNowMsgType::PING:
            Serial.println("[ESP-NOW] Ping received");
            sendPong();
            break;

        case ESPNowMsgType::CAPTURE_REQUEST:
            Serial.println("[ESP-NOW] Capture requested");
            captureRequested = true;
            break;

        default:
            Serial.printf("[ESP-NOW] Unknown message: 0x%02X\n", (uint8_t)header->type);
            break;
    }
}

// =============================================================================
// Response Functions
// =============================================================================
void sendPong() {
    ESPNowHeader header;
    header.type = ESPNowMsgType::PONG;
    header.sequence = ++txSequence;
    header.totalChunks = 0;
    header.chunkIndex = 0;
    header.totalSize = 0;

    esp_now_send(waveshareMac, (uint8_t*)&header, sizeof(header));
}

void sendError(const char* message) {
    uint8_t buffer[250];
    ESPNowHeader* header = (ESPNowHeader*)buffer;
    header->type = ESPNowMsgType::ERROR;
    header->sequence = ++txSequence;
    header->totalChunks = 0;
    header->chunkIndex = 0;
    header->totalSize = 0;

    // Copy error message
    size_t msgLen = min(strlen(message), ESPNOW_MAX_PAYLOAD - 1);
    memcpy(buffer + sizeof(ESPNowHeader), message, msgLen);
    buffer[sizeof(ESPNowHeader) + msgLen] = 0;

    esp_now_send(waveshareMac, buffer, sizeof(ESPNowHeader) + msgLen + 1);
}

// =============================================================================
// Capture and Send Image
// =============================================================================
void captureAndSend() {
    Serial.println("[Camera] Capturing image...");

    // Capture frame
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
        Serial.println("[Camera] Capture failed!");
        sendError("Capture failed");
        return;
    }

    Serial.printf("[Camera] Captured %d bytes (%dx%d)\n", fb->len, fb->width, fb->height);

    // Calculate chunks needed
    uint16_t totalChunks = (fb->len + ESPNOW_MAX_PAYLOAD - 1) / ESPNOW_MAX_PAYLOAD;

    // Send IMAGE_START
    {
        ESPNowHeader header;
        header.type = ESPNowMsgType::IMAGE_START;
        header.sequence = ++txSequence;
        header.totalChunks = totalChunks;
        header.chunkIndex = 0;
        header.totalSize = fb->len;

        esp_err_t result = esp_now_send(waveshareMac, (uint8_t*)&header, sizeof(header));
        if (result != ESP_OK) {
            Serial.println("[ESP-NOW] Failed to send IMAGE_START");
            esp_camera_fb_return(fb);
            return;
        }
        delay(5);  // Small delay between packets
    }

    // Send IMAGE_DATA chunks
    uint8_t buffer[250];
    ESPNowHeader* header = (ESPNowHeader*)buffer;
    header->type = ESPNowMsgType::IMAGE_DATA;
    header->totalChunks = totalChunks;
    header->totalSize = fb->len;

    size_t offset = 0;
    uint16_t chunkIndex = 0;

    while (offset < fb->len) {
        size_t chunkSize = min((size_t)ESPNOW_MAX_PAYLOAD, fb->len - offset);

        header->sequence = ++txSequence;
        header->chunkIndex = chunkIndex;

        memcpy(buffer + sizeof(ESPNowHeader), fb->buf + offset, chunkSize);

        esp_err_t result = esp_now_send(waveshareMac, buffer, sizeof(ESPNowHeader) + chunkSize);
        if (result != ESP_OK) {
            Serial.printf("[ESP-NOW] Failed to send chunk %d\n", chunkIndex);
        }

        offset += chunkSize;
        chunkIndex++;

        // Progress
        if (chunkIndex % 20 == 0) {
            Serial.printf("[Camera] Sent %d/%d chunks\n", chunkIndex, totalChunks);
        }

        delay(2);  // Small delay to prevent overwhelming receiver
        yield();
    }

    // Send IMAGE_END
    {
        ESPNowHeader endHeader;
        endHeader.type = ESPNowMsgType::IMAGE_END;
        endHeader.sequence = ++txSequence;
        endHeader.totalChunks = totalChunks;
        endHeader.chunkIndex = chunkIndex;
        endHeader.totalSize = fb->len;

        esp_now_send(waveshareMac, (uint8_t*)&endHeader, sizeof(endHeader));
    }

    Serial.printf("[Camera] Sent %d chunks (%d bytes)\n", chunkIndex, fb->len);

    // Return frame buffer
    esp_camera_fb_return(fb);
}
