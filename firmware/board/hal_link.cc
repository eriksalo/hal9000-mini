#include "hal_link.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "application.h"
#include "board.h"
#include "hal_eye.h"
#include "settings.h"
#include "system_info.h"

#define TAG "HalLink"

namespace {

constexpr char kConversationPath[] = "/xiaozhi/v1";
constexpr char kEyePath[] = "/hal/eye/v1/";
constexpr char kAssetsPath[] = "/firmware/hal-mini-assets.bin";
constexpr uint32_t kReportMs = 1000;
constexpr uint32_t kSilenceMs = 10000;  // HAL sends something at least every 2 s
constexpr uint32_t kRetryMinMs = 2000;
constexpr uint32_t kRetryMaxMs = 30000;
constexpr uint32_t kTaskStack = 4608;  // internal RAM: the task reads settings from flash

// Sound detection. A sound counts when it stands clear of the room's own noise,
// which is tracked continuously, for two blocks (200 ms) in a row.
constexpr int kBlockSamples = 1600;  // 100 ms at 16 kHz
constexpr float kMinRms = 120.0f;
constexpr float kOverFloor = 3.5f;   // about 11 dB

std::atomic<HalEye*> g_eye{nullptr};
std::atomic<int> g_floor{0};
std::atomic<int> g_peak{0};  // loudest block since the last report

// The wake word detector, since the last report: audio it got through.
std::atomic<uint32_t> g_wake_samples{0};
std::atomic<uint32_t> g_wakes{0};
std::atomic<int> g_wake_peak{0};     // loudest chunk it was given, after echo cancelling

// A test recording from HAL, mixed into the microphone (16 kHz mono).
constexpr size_t kTestSamples = 16000 * 6;
int16_t* g_test = nullptr;
size_t g_test_size = 0;                 // link task only while not playing
std::atomic<size_t> g_test_left{0};     // samples still to play; the audio task counts it down

uint32_t NowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

std::string EyeUrl(std::string url) {
    const auto at = url.find(kConversationPath);
    return at == std::string::npos ? std::string() : url.substr(0, at) + kEyePath;
}

// Binary messages add to the test recording; {"play_test":true} plays it once.
void HandleTestAudio(const char* data, size_t len) {
    if (g_test_left.load() != 0) {
        return;
    }
    if (g_test == nullptr) {
        g_test = static_cast<int16_t*>(heap_caps_malloc(kTestSamples * sizeof(int16_t), MALLOC_CAP_SPIRAM));
    }
    const size_t samples = std::min(len / sizeof(int16_t), kTestSamples - g_test_size);
    if (g_test != nullptr) {
        memcpy(g_test + g_test_size, data, samples * sizeof(int16_t));
        g_test_size += samples;
    }
}

// Fetch the assets (wake word model, fonts, sounds) from HAL again: the stock firmware
// downloads whatever URL it finds stored here when it next starts.
void UpdateAssets() {
    std::string url;
    {
        Settings settings("websocket", false);
        url = settings.GetString("url");
    }
    const auto path = url.find(kConversationPath);
    if (path == std::string::npos || url.rfind("ws", 0) != 0) {
        return;
    }
    url = "http" + url.substr(2, path - 2) + kAssetsPath;  // ws -> http, wss -> https
    ESP_LOGI(TAG, "HAL has new assets: %s", url.c_str());
    auto& app = Application::GetInstance();
    app.Schedule([&app, url]() {
        if (app.GetDeviceState() == kDeviceStateIdle) {
            {
                Settings settings("assets", true);
                settings.SetString("download_url", url);
            }
            app.Reboot();
        }
    });
}

void HandleData(const char* data, size_t len) {
    const std::string text(data, len);
    if (text.find("\"restart\"") != std::string::npos) {
        ESP_LOGI(TAG, "HAL asked for a restart");
        auto& app = Application::GetInstance();
        app.Schedule([&app]() {
            if (app.GetDeviceState() == kDeviceStateIdle) {
                app.Reboot();
            }
        });
        return;
    }
    if (text.find("\"update_assets\"") != std::string::npos) {
        UpdateAssets();
        return;
    }
    if (text.find("\"play_test\"") != std::string::npos) {
        if (g_test_left.load() == 0) {
            g_test_left = g_test_size;
        }
        return;
    }
    g_eye.load()->HandleMessage(text.c_str());
}

std::string Report(uint32_t elapsed_ms) {
    const HalEye::Stats stats = g_eye.load()->TakeStats();
    const uint32_t wake_samples = g_wake_samples.exchange(0);
    static char text[512];  // only the link task reports
    snprintf(text, sizeof(text),
             "{\"fps\":%.1f,\"blinks\":%u,\"flicks\":%u,\"asleep\":%s,\"heard_s\":%u,\"seen_s\":%u,"
             "\"direct\":%s,\"draw_ms\":%.1f,\"rms\":%d,\"floor\":%d,\"heap\":%u,\"heap_min\":%u,\"heap_block\":%u,"
             "\"wake_heard_pct\":%u,\"wakes\":%u,\"wake_rms\":%d}",
             stats.frames * 1000.0f / static_cast<float>(std::max<uint32_t>(elapsed_ms, 1)),
             static_cast<unsigned>(stats.blinks), static_cast<unsigned>(stats.flickers),
             stats.asleep ? "true" : "false", static_cast<unsigned>(stats.heard_ms_ago / 1000),
             static_cast<unsigned>(stats.seen_ms_ago / 1000),
             stats.direct ? "true" : "false", stats.draw_us / 1000.0f, g_peak.exchange(0), g_floor.load(),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(wake_samples / 16 * 100 / std::max<uint32_t>(elapsed_ms, 1)),
             static_cast<unsigned>(g_wakes.load()), g_wake_peak.exchange(0));
    return text;
}

// One connection, from open to loss. Returns whether it was ever up.
bool RunLink() {
    std::string url, token;
    {
        Settings settings("websocket", false);
        url = EyeUrl(settings.GetString("url"));
        token = settings.GetString("token");
    }
    if (url.empty()) {
        return false;
    }
    std::atomic<uint32_t> last_rx{NowMs()};  // outlives the socket, whose callback writes it
    auto socket = Board::GetInstance().GetNetwork()->CreateWebSocket(2);
    if (socket == nullptr) {
        return false;
    }
    if (!token.empty()) {
        if (token.find(' ') == std::string::npos) {
            token = "Bearer " + token;
        }
        socket->SetHeader("Authorization", token.c_str());
    }
    socket->SetHeader("Device-Id", SystemInfo::GetMacAddress().c_str());
    socket->OnData([&last_rx](const char* data, size_t len, bool binary) {
        last_rx = NowMs();
        if (binary) {
            HandleTestAudio(data, len);
        } else {
            HandleData(data, len);
        }
    });
    if (auto connected = socket->Connect(url.c_str()); !connected) {
        ESP_LOGW(TAG, "No eye link: %s", connected.error().ToString().c_str());
        return false;
    }
    ESP_LOGI(TAG, "Eye link up");
    uint32_t last_report = NowMs();
    while (socket->IsConnected() && NowMs() - last_rx.load() < kSilenceMs) {
        vTaskDelay(pdMS_TO_TICKS(kReportMs));
        const uint32_t now = NowMs();
        if (!socket->Send(Report(now - last_report))) {
            break;
        }
        last_report = now;
    }
    ESP_LOGW(TAG, "Eye link lost");
    return true;
}

void LinkTask(void*) {
    uint32_t retry = kRetryMinMs;
    while (true) {
        retry = RunLink() ? kRetryMinMs : std::min(retry * 2, kRetryMaxMs);
        vTaskDelay(pdMS_TO_TICKS(retry));
    }
}

}  // namespace

// Called by AudioService with every 10 ms of microphone input (interleaved
// channels, microphone first), on the audio input task.
void HalAudioTap(int16_t* data, size_t samples, int channels) {
    static int64_t sum = 0, squares = 0;
    static int count = 0, loud_blocks = 0;
    static float floor = 0.0f;
    HalEye* eye = g_eye.load();
    if (eye == nullptr || channels < 1) {
        return;
    }
    if (size_t left = g_test_left.load(); left != 0) {
        for (size_t i = 0; i < samples && left != 0; i += channels, left--) {
            data[i] = static_cast<int16_t>(std::clamp<int32_t>(data[i] + g_test[g_test_size - left], -32768, 32767));
        }
        if (left == 0) {
            g_test_size = 0;
        }
        g_test_left = left;
    }
    for (size_t i = 0; i < samples; i += channels) {
        const int32_t v = data[i];
        sum += v;
        squares += v * v;
        count++;
    }
    if (count < kBlockSamples) {
        return;
    }
    const float mean = static_cast<float>(sum) / count;
    const float rms = sqrtf(std::max(0.0f, static_cast<float>(squares) / count - mean * mean));
    sum = squares = 0;
    count = 0;
    if (floor <= 0.0f) {
        floor = std::max(rms, 1.0f);
    }
    const bool loud = rms > std::max(kMinRms, floor * kOverFloor);
    // Follow quiet quickly and loud slowly, so a fan becomes background but talk does not.
    floor = (rms < floor) ? floor + (rms - floor) * 0.2f : std::min(rms, floor * 1.01f);
    floor = std::max(floor, 1.0f);
    loud_blocks = loud ? loud_blocks + 1 : 0;
    if (loud_blocks >= 2) {
        eye->NoteHeard();
    }
    g_floor = static_cast<int>(floor);
    if (static_cast<int>(rms) > g_peak.load()) {
        g_peak = static_cast<int>(rms);
    }
}

// Called by AfeAudioEngine for every chunk the wake word detector has examined.
void HalWakeProbe(const int16_t* data, size_t samples, bool woke) {
    int64_t squares = 0;
    for (size_t i = 0; i < samples; i++) {
        squares += data[i] * data[i];
    }
    if (samples != 0) {
        const int rms = static_cast<int>(sqrtf(static_cast<float>(squares) / samples));
        g_wake_peak = std::max(g_wake_peak.load(), rms);
    }
    g_wake_samples += samples;
    if (!woke) {
        return;
    }
    g_wakes++;
    if (HalEye* eye = g_eye.load(); eye != nullptr) {
        eye->NoteWake();
    }
}

void StartHalLink(HalEye* eye) {
    if (eye == nullptr || g_eye.load() != nullptr) {
        return;
    }
    g_eye = eye;
    if (xTaskCreate(LinkTask, "hal_link", kTaskStack, nullptr, 2, nullptr) != pdPASS) {
        ESP_LOGE(TAG, "Not enough memory for the eye link; the eye runs without it");
    }
}
