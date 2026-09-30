// HAL 9000 Mini - Audio Manager Implementation
// ES7210 dual microphone + ES8311 speaker codec

#include "audio_manager.h"
#include <driver/i2s.h>
#include <Wire.h>

// Global instance
AudioManager audioManager;

// I2S configuration
#define I2S_NUM_MIC     I2S_NUM_0   // I2S port for microphone
#define I2S_NUM_SPK     I2S_NUM_1   // I2S port for speaker

// Buffer sizes
#define RECORD_BUFFER_SIZE  (AUDIO_SAMPLE_RATE * 2 * AUDIO_RECORD_MS / 1000 + 44)  // +44 for WAV header
#define STREAM_BUFFER_SIZE  (32 * 1024)  // 32KB streaming buffer
#define I2S_BUFFER_SIZE     1024
#define I2S_BUFFER_COUNT    4

// WAV header size
#define WAV_HEADER_SIZE     44

AudioManager::AudioManager() :
    _initialized(false),
    _state(AudioState::IDLE),
    _volume(80),
    _audioLevel(0.0f),
    _recordBuffer(nullptr),
    _recordBufferSize(RECORD_BUFFER_SIZE),
    _recordedBytes(0),
    _recordStartTime(0),
    _speechDetected(false),
    _lastSpeechTime(0),
    _silenceStartTime(0),
    _vadThreshold(VAD_THRESHOLD),
    _streamBuffer(nullptr),
    _streamBufferSize(STREAM_BUFFER_SIZE),
    _streamWritePos(0),
    _streamReadPos(0),
    _recordCallback(nullptr),
    _playCallback(nullptr),
    _vadCallback(nullptr)
{
}

AudioManager::~AudioManager() {
    if (_recordBuffer) heap_caps_free(_recordBuffer);
    if (_streamBuffer) heap_caps_free(_streamBuffer);
    i2s_driver_uninstall(I2S_NUM_MIC);
    i2s_driver_uninstall(I2S_NUM_SPK);
}

bool AudioManager::begin() {
    Serial.println("[Audio] Initializing...");

    // Allocate buffers in PSRAM
    _recordBuffer = (uint8_t*)heap_caps_malloc(_recordBufferSize, MALLOC_CAP_SPIRAM);
    _streamBuffer = (uint8_t*)heap_caps_malloc(_streamBufferSize, MALLOC_CAP_SPIRAM);

    if (!_recordBuffer || !_streamBuffer) {
        Serial.println("[Audio] Failed to allocate buffers!");
        return false;
    }

    if (!initCodecs()) {
        Serial.println("[Audio] Failed to init codecs!");
        return false;
    }

    if (!initMicrophone()) {
        Serial.println("[Audio] Failed to init microphone!");
        return false;
    }

    if (!initSpeaker()) {
        Serial.println("[Audio] Failed to init speaker!");
        return false;
    }

    _initialized = true;
    Serial.println("[Audio] Initialized successfully");
    return true;
}

bool AudioManager::initCodecs() {
    // Initialize I2C for codec configuration (shared with touch)
    // Wire should already be initialized by display manager

    // ES7210 microphone codec configuration
    // Address: 0x40
    Wire.beginTransmission(ES7210_I2C_ADDR);
    Wire.write(0x00); // Reset register
    Wire.write(0xFF); // Software reset
    if (Wire.endTransmission() != 0) {
        Serial.println("[Audio] ES7210 not found, continuing anyway...");
    }
    delay(10);

    // Configure ES7210 (simplified - actual config depends on datasheet)
    // These are typical settings for 16kHz, 16-bit mono
    uint8_t es7210_config[][2] = {
        {0x00, 0x41}, // Clock control
        {0x01, 0x1F}, // ADC control
        {0x02, 0x00}, // Format control - I2S
        {0x06, 0x18}, // Sample rate divider for 16kHz
        {0x07, 0x20}, // MCLK divider
        {0x08, 0x00}, // Channel select
    };

    for (auto& reg : es7210_config) {
        Wire.beginTransmission(ES7210_I2C_ADDR);
        Wire.write(reg[0]);
        Wire.write(reg[1]);
        Wire.endTransmission();
    }

    // ES8311 speaker codec configuration
    // Address: 0x18
    Wire.beginTransmission(ES8311_I2C_ADDR);
    Wire.write(0x00); // Reset register
    Wire.write(0x80); // Software reset
    if (Wire.endTransmission() != 0) {
        Serial.println("[Audio] ES8311 not found, continuing anyway...");
    }
    delay(10);

    // Configure ES8311 (simplified)
    uint8_t es8311_config[][2] = {
        {0x00, 0x00}, // Reset off
        {0x01, 0x3F}, // Clock control
        {0x02, 0x00}, // Sample rate - 16kHz
        {0x03, 0x10}, // System control
        {0x04, 0x00}, // Format - I2S
        {0x05, 0x00}, // ADC control (not used)
        {0x06, 0x03}, // DAC control
        {0x07, 0x00}, // DAC volume low
        {0x08, 0x00}, // DAC volume high
        {0x32, 0xC0}, // Output control - headphone/speaker out
    };

    for (auto& reg : es8311_config) {
        Wire.beginTransmission(ES8311_I2C_ADDR);
        Wire.write(reg[0]);
        Wire.write(reg[1]);
        Wire.endTransmission();
    }

    Serial.println("[Audio] Codecs configured");
    return true;
}

bool AudioManager::initMicrophone() {
    // I2S configuration for microphone input
    i2s_config_t i2s_config_mic = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = AUDIO_SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,  // Mono
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = I2S_BUFFER_COUNT,
        .dma_buf_len = I2S_BUFFER_SIZE,
        .use_apll = true,
        .tx_desc_auto_clear = false,
        .fixed_mclk = 0
    };

    i2s_pin_config_t pin_config_mic = {
        .mck_io_num = AUDIO_I2S_MCLK,
        .bck_io_num = AUDIO_I2S_BCLK,
        .ws_io_num = AUDIO_I2S_LRCLK,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = AUDIO_I2S_DIN
    };

    esp_err_t err = i2s_driver_install(I2S_NUM_MIC, &i2s_config_mic, 0, NULL);
    if (err != ESP_OK) {
        Serial.printf("[Audio] Mic I2S install failed: %d\n", err);
        return false;
    }

    err = i2s_set_pin(I2S_NUM_MIC, &pin_config_mic);
    if (err != ESP_OK) {
        Serial.printf("[Audio] Mic I2S pin config failed: %d\n", err);
        return false;
    }

    Serial.println("[Audio] Microphone initialized");
    return true;
}

bool AudioManager::initSpeaker() {
    // I2S configuration for speaker output
    i2s_config_t i2s_config_spk = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = 22050,  // Match ElevenLabs output
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,  // Mono
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = I2S_BUFFER_COUNT,
        .dma_buf_len = I2S_BUFFER_SIZE,
        .use_apll = true,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };

    i2s_pin_config_t pin_config_spk = {
        .mck_io_num = AUDIO_I2S_MCLK,
        .bck_io_num = AUDIO_I2S_BCLK,
        .ws_io_num = AUDIO_I2S_LRCLK,
        .data_out_num = AUDIO_I2S_DOUT,
        .data_in_num = I2S_PIN_NO_CHANGE
    };

    esp_err_t err = i2s_driver_install(I2S_NUM_SPK, &i2s_config_spk, 0, NULL);
    if (err != ESP_OK) {
        Serial.printf("[Audio] Speaker I2S install failed: %d\n", err);
        return false;
    }

    err = i2s_set_pin(I2S_NUM_SPK, &pin_config_spk);
    if (err != ESP_OK) {
        Serial.printf("[Audio] Speaker I2S pin config failed: %d\n", err);
        return false;
    }

    Serial.println("[Audio] Speaker initialized");
    return true;
}

bool AudioManager::startRecording() {
    if (_state != AudioState::IDLE) {
        Serial.println("[Audio] Cannot start recording - not idle");
        return false;
    }

    _recordedBytes = WAV_HEADER_SIZE;  // Reserve space for header
    _recordStartTime = millis();
    _speechDetected = false;
    _silenceStartTime = 0;
    _state = AudioState::RECORDING;

    // Clear any buffered data
    i2s_zero_dma_buffer(I2S_NUM_MIC);

    Serial.println("[Audio] Recording started");
    return true;
}

bool AudioManager::stopRecording() {
    if (_state != AudioState::RECORDING) {
        return false;
    }

    // Create WAV header
    createWavHeader(_recordBuffer, _recordedBytes - WAV_HEADER_SIZE);

    _state = AudioState::IDLE;
    Serial.printf("[Audio] Recording stopped, %d bytes\n", _recordedBytes);

    // Notify callback
    if (_recordCallback) {
        _recordCallback(_recordBuffer, _recordedBytes);
    }

    return true;
}

void AudioManager::createWavHeader(uint8_t* buffer, size_t dataSize) {
    // RIFF header
    buffer[0] = 'R'; buffer[1] = 'I'; buffer[2] = 'F'; buffer[3] = 'F';
    uint32_t fileSize = dataSize + 36;
    buffer[4] = fileSize & 0xFF;
    buffer[5] = (fileSize >> 8) & 0xFF;
    buffer[6] = (fileSize >> 16) & 0xFF;
    buffer[7] = (fileSize >> 24) & 0xFF;
    buffer[8] = 'W'; buffer[9] = 'A'; buffer[10] = 'V'; buffer[11] = 'E';

    // fmt chunk
    buffer[12] = 'f'; buffer[13] = 'm'; buffer[14] = 't'; buffer[15] = ' ';
    buffer[16] = 16; buffer[17] = 0; buffer[18] = 0; buffer[19] = 0;  // Chunk size
    buffer[20] = 1; buffer[21] = 0;  // PCM format
    buffer[22] = 1; buffer[23] = 0;  // Mono
    uint32_t sampleRate = AUDIO_SAMPLE_RATE;
    buffer[24] = sampleRate & 0xFF;
    buffer[25] = (sampleRate >> 8) & 0xFF;
    buffer[26] = (sampleRate >> 16) & 0xFF;
    buffer[27] = (sampleRate >> 24) & 0xFF;
    uint32_t byteRate = AUDIO_SAMPLE_RATE * 2;  // 16-bit mono
    buffer[28] = byteRate & 0xFF;
    buffer[29] = (byteRate >> 8) & 0xFF;
    buffer[30] = (byteRate >> 16) & 0xFF;
    buffer[31] = (byteRate >> 24) & 0xFF;
    buffer[32] = 2; buffer[33] = 0;  // Block align
    buffer[34] = 16; buffer[35] = 0; // Bits per sample

    // data chunk
    buffer[36] = 'd'; buffer[37] = 'a'; buffer[38] = 't'; buffer[39] = 'a';
    buffer[40] = dataSize & 0xFF;
    buffer[41] = (dataSize >> 8) & 0xFF;
    buffer[42] = (dataSize >> 16) & 0xFF;
    buffer[43] = (dataSize >> 24) & 0xFF;
}

bool AudioManager::playAudio(const uint8_t* data, size_t length) {
    if (_state != AudioState::IDLE) {
        Serial.println("[Audio] Cannot play - not idle");
        return false;
    }

    _state = AudioState::PLAYING;

    // Write audio data to I2S
    size_t bytesWritten = 0;
    i2s_write(I2S_NUM_SPK, data, length, &bytesWritten, portMAX_DELAY);

    _state = AudioState::IDLE;

    if (_playCallback) {
        _playCallback();
    }

    return true;
}

bool AudioManager::playMP3(const uint8_t* data, size_t length) {
    // MP3 decoding would require additional library
    // For now, this is a placeholder
    Serial.println("[Audio] MP3 playback not yet implemented");
    return false;
}

bool AudioManager::stopPlayback() {
    if (_state != AudioState::PLAYING && _state != AudioState::STREAMING) {
        return false;
    }

    i2s_zero_dma_buffer(I2S_NUM_SPK);
    _state = AudioState::IDLE;
    return true;
}

bool AudioManager::startStreamPlayback() {
    if (_state != AudioState::IDLE) {
        return false;
    }

    _streamWritePos = 0;
    _streamReadPos = 0;
    _state = AudioState::STREAMING;
    return true;
}

bool AudioManager::feedStreamData(const uint8_t* data, size_t length) {
    if (_state != AudioState::STREAMING) {
        return false;
    }

    // Copy to stream buffer (circular)
    for (size_t i = 0; i < length; i++) {
        _streamBuffer[_streamWritePos] = data[i];
        _streamWritePos = (_streamWritePos + 1) % _streamBufferSize;
    }

    return true;
}

bool AudioManager::finishStreamPlayback() {
    if (_state != AudioState::STREAMING) {
        return false;
    }

    // Wait for buffer to drain
    // In a real implementation, this would be non-blocking

    _state = AudioState::IDLE;

    if (_playCallback) {
        _playCallback();
    }

    return true;
}

void AudioManager::setVolume(uint8_t volume) {
    _volume = constrain(volume, 0, 100);

    // Set ES8311 volume (register 0x32 or similar)
    uint8_t volReg = map(_volume, 0, 100, 0, 255);
    Wire.beginTransmission(ES8311_I2C_ADDR);
    Wire.write(0x32);  // Volume register (check datasheet)
    Wire.write(volReg);
    Wire.endTransmission();

    Serial.printf("[Audio] Volume set to %d\n", _volume);
}

void AudioManager::update() {
    if (!_initialized) return;

    // Recording update
    if (_state == AudioState::RECORDING) {
        // Check if we've exceeded max recording time
        if (millis() - _recordStartTime >= AUDIO_RECORD_MS) {
            stopRecording();
            return;
        }

        // Read audio data from microphone
        int16_t samples[256];
        size_t bytesRead = 0;

        esp_err_t err = i2s_read(I2S_NUM_MIC, samples, sizeof(samples), &bytesRead, 0);
        if (err == ESP_OK && bytesRead > 0) {
            // Copy to record buffer
            size_t available = _recordBufferSize - _recordedBytes;
            size_t toCopy = min(bytesRead, available);

            if (toCopy > 0) {
                memcpy(_recordBuffer + _recordedBytes, samples, toCopy);
                _recordedBytes += toCopy;
            }

            // Process VAD
            processVAD(samples, bytesRead / 2);
        }
    }

    // Streaming playback update
    if (_state == AudioState::STREAMING) {
        // Feed data to I2S if available
        size_t available = (_streamWritePos - _streamReadPos + _streamBufferSize) % _streamBufferSize;
        if (available > 0) {
            size_t toWrite = min(available, (size_t)I2S_BUFFER_SIZE);
            size_t bytesWritten = 0;

            // Handle wrap-around
            if (_streamReadPos + toWrite > _streamBufferSize) {
                size_t firstPart = _streamBufferSize - _streamReadPos;
                i2s_write(I2S_NUM_SPK, _streamBuffer + _streamReadPos, firstPart, &bytesWritten, 0);
                _streamReadPos = 0;
                toWrite -= firstPart;
            }

            i2s_write(I2S_NUM_SPK, _streamBuffer + _streamReadPos, toWrite, &bytesWritten, 0);
            _streamReadPos = (_streamReadPos + bytesWritten) % _streamBufferSize;
        }
    }
}

void AudioManager::processVAD(const int16_t* samples, size_t count) {
    // Calculate RMS amplitude
    int64_t sum = 0;
    for (size_t i = 0; i < count; i++) {
        sum += (int64_t)samples[i] * samples[i];
    }
    float rms = sqrt((float)sum / count);

    // Update audio level for visualization (normalized 0-1)
    _audioLevel = constrain(rms / 10000.0f, 0.0f, 1.0f);

    // VAD logic
    bool wasSpeaking = _speechDetected;

    if (rms > _vadThreshold) {
        _speechDetected = true;
        _lastSpeechTime = millis();
        _silenceStartTime = 0;
    } else {
        if (_speechDetected && _silenceStartTime == 0) {
            _silenceStartTime = millis();
        }

        // Check for silence timeout
        if (_silenceStartTime > 0 && millis() - _silenceStartTime >= VAD_SILENCE_MS) {
            // Check minimum speech duration
            if (millis() - _recordStartTime >= VAD_MIN_SPEECH_MS) {
                // End of speech detected - stop recording
                stopRecording();
            }
        }
    }

    // Notify VAD callback on state change
    if (_speechDetected != wasSpeaking && _vadCallback) {
        _vadCallback(_speechDetected);
    }
}
