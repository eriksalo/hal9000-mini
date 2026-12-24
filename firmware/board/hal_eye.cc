// The firmware is built for size; this file is worth the extra speed.
#pragma GCC optimize("O3")

#include "hal_eye.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>

#include "backlight.h"
#include "board.h"

#define TAG "HalEye"

namespace {

constexpr float kTau = 6.2831853f;
constexpr uint32_t kFramePeriodMs = 40;
constexpr uint32_t kStreamTimeoutMs = 3000;  // the server sends a keepalive every 2 s
constexpr uint32_t kWakeHoldMs = 6000;  // how long a wake word shows without HAL

constexpr float kFadeOutMs = 2500.0f;
constexpr float kFadeInMs = 400.0f;

// Effects the dashboard can switch off, in the order of hal/eye_debug.py EFFECTS.
enum Effect : uint32_t {
    kFxBlink = 1u << 0, kFxFlicker = 1u << 1, kFxBreathe = 1u << 2, kFxRipple = 1u << 3,
    kFxGlint = 1u << 4, kFxAccent = 1u << 5, kFxWander = 1u << 6, kFxAudio = 1u << 7,
    kFxJitter = 1u << 8, kFxCore = 1u << 9, kFxFocus = 1u << 10, kFxGaze = 1u << 11,
};
const char* const kEffectNames[] = {"blink", "flicker", "breathe", "ripple", "glint", "accent",
                                    "wander", "audio", "jitter", "core", "focus", "gaze"};
enum Pattern { kPatEye, kPatBlack, kPatWhite, kPatRed, kPatGreen, kPatBlue, kPatBars, kPatRamp, kPatGrid, kPatScroll };
const char* const kPatternNames[] = {"eye", "black", "white", "red", "green", "blue", "bars", "ramp", "grid", "scroll"};

constexpr float kGazeTrackPx = 18.0f;  // gaze units (px) at the edge of the camera's view
constexpr float kGazeInnerGain = 1.6f; // core + halo travel per gaze unit
constexpr float kGazeOuterGain = 0.5f; // lens body travel per gaze unit
constexpr float kInnerFeather = 12.0f; // px over which the inner layer fades into the lens

// Ordered dithering, 0..15. Sixteen levels cover the 8 steps lost going to RGB565.
const uint8_t kBayer4[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

inline uint32_t NowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// Uniform integer in [low, high).
inline int RandomRange(int low, int high) {
    return low + static_cast<int>(esp_random() % static_cast<uint32_t>(high - low));
}

inline float WrapPhase(float phase) {
    phase = fmodf(phase, kTau);
    return (phase < 0.f) ? phase + kTau : phase;
}

// sin(t * rate + offset) for a millisecond timestamp, reduced in double first so
// it stays smooth at any uptime.
inline float Osc(uint32_t t, float rate, float offset = 0.0f) {
    return sinf(static_cast<float>(fmod(static_cast<double>(t) * static_cast<double>(rate),
                                        6.283185307179586)) + offset);
}

inline uint8_t Clamp8(float value) {
    if (value <= 0.f) return 0;
    if (value >= 255.f) return 255;
    return static_cast<uint8_t>(value);
}

// 8-bit color to RGB565 with ordered dithering, so the smooth gradient does not
// band on the panel. `bias` is the Bayer threshold, -32..31.
inline uint16_t Dither565(int r, int g, int b, int bias) {
    r += (bias * 10) >> 6;
    g += (bias * 6) >> 6;
    b += (bias * 10) >> 6;
    if (r > 255) r = 255; else if (r < 0) r = 0;
    if (g > 255) g = 255; else if (g < 0) g = 0;
    if (b > 255) b = 255; else if (b < 0) b = 0;
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

int StateFromString(const char* text) {
    if (strcmp(text, "speaking") == 0) return 3;
    if (strcmp(text, "thinking") == 0) return 2;
    if (strcmp(text, "listening") == 0) return 1;
    return 0;
}

int EmotionFromString(const char* text) {
    static const char* const names[] = {"", "snarky", "amused", "ominous", "pleased", "confused", "alert"};
    for (int i = 1; i < 7; i++) {
        if (strcmp(text, names[i]) == 0) return i;
    }
    return 0;
}

int PatternFromString(const char* text) {
    for (int i = 0; i < static_cast<int>(sizeof(kPatternNames) / sizeof(kPatternNames[0])); i++) {
        if (strcmp(text, kPatternNames[i]) == 0) return i;
    }
    return kPatEye;
}

inline uint16_t Rgb565(int r, int g, int b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

float NumberOr(const cJSON* object, const char* key, float fallback, float low, float high) {
    const cJSON* item = cJSON_GetObjectItem(object, key);
    const float value = cJSON_IsNumber(item) ? static_cast<float>(item->valuedouble) : fallback;
    return fminf(high, fmaxf(low, value));
}

}  // namespace

uint32_t HalEye::Clock() { return NowMs(); }

bool HalEye::Create(lv_obj_t* parent, int size) {
    size_ = size;
    center_ = size / 2;
    const float scale = static_cast<float>(size) / 480.0f;
    r_halo_ = 46.0f * scale;
    r_lens_ = 196.0f * scale;
    r_glow_ = 236.0f * scale;
    profile_max_ = static_cast<int>(245.0f * scale);
    if (profile_max_ > 254) profile_max_ = 254;

    frame_ = static_cast<uint16_t*>(heap_caps_calloc(static_cast<size_t>(size) * size, sizeof(uint16_t), MALLOC_CAP_SPIRAM));
    distance_ = static_cast<uint8_t*>(heap_caps_malloc(kQuadrant * kQuadrant, MALLOC_CAP_SPIRAM));
    if (frame_ == nullptr || distance_ == nullptr) {
        ESP_LOGE(TAG, "Not enough PSRAM for the eye");
        return false;
    }
    // Rounded distance from the center; beyond the glow it is tagged as outside.
    for (int dy = 0; dy < kQuadrant; dy++) {
        uint8_t* row = distance_ + static_cast<size_t>(dy) * kQuadrant;
        for (int dx = 0; dx < kQuadrant; dx++) {
            int d = static_cast<int>(sqrtf(static_cast<float>(dx * dx + dy * dy)) + 0.5f);
            row[dx] = (d < profile_max_) ? static_cast<uint8_t>(d) : kOutside;
        }
    }

    image_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    image_dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
    image_dsc_.header.w = size;
    image_dsc_.header.h = size;
    image_dsc_.header.stride = size * 2;
    image_dsc_.data_size = static_cast<uint32_t>(size) * size * 2;
    image_dsc_.data = reinterpret_cast<const uint8_t*>(frame_);

    image_ = lv_image_create(parent);
    lv_image_set_src(image_, &image_dsc_);
    lv_obj_center(image_);
    lv_obj_remove_flag(image_, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));

    heard_ms_ = seen_ms_ = active_ms_ = NowMs();
    lv_timer_create(TimerCallback, kFramePeriodMs, this);
    ESP_LOGI(TAG, "Eye created, %d px", size);
    return true;
}

void HalEye::HandleMessage(const char* json) {
    cJSON* root = cJSON_Parse(json);
    if (root == nullptr) {
        return;
    }
    last_message_ms_ = NowMs() | 1u;

    const cJSON* state = cJSON_GetObjectItem(root, "state");
    if (cJSON_IsString(state)) {
        state_ = StateFromString(state->valuestring);
        // The display payload always carries emotion and person; null means none.
        const cJSON* emotion = cJSON_GetObjectItem(root, "emotion");
        emotion_ = cJSON_IsString(emotion) ? EmotionFromString(emotion->valuestring) : 0;
        const cJSON* person = cJSON_GetObjectItem(root, "person");
        const bool has_person = cJSON_IsString(person) && person->valuestring[0] != '\0';
        if (has_person && !person_) {
            focus_pending_ = true;  // a fresh recognition flares the eye
        }
        person_ = has_person;
        const std::string name = has_person ? person->valuestring : "";
        std::lock_guard<std::mutex> lock(name_mutex_);
        if (name != name_) {
            name_ = name;
            name_changed_ = true;
        }
    }

    const cJSON* voice = cJSON_GetObjectItem(root, "v");
    if (cJSON_IsNumber(voice)) voice_target_ = static_cast<float>(voice->valuedouble);
    const cJSON* mic = cJSON_GetObjectItem(root, "m");
    if (cJSON_IsNumber(mic)) mic_target_ = static_cast<float>(mic->valuedouble);

    const cJSON* gaze = cJSON_GetObjectItem(root, "g");
    if (cJSON_IsArray(gaze)) {
        const cJSON* x = cJSON_GetArrayItem(gaze, 0);
        const cJSON* y = cJSON_GetArrayItem(gaze, 1);
        if (cJSON_IsNumber(x) && cJSON_IsNumber(y)) {
            gaze_x_ = fminf(1.f, fmaxf(-1.f, static_cast<float>(x->valuedouble)));
            gaze_y_ = fminf(1.f, fmaxf(-1.f, static_cast<float>(y->valuedouble)));
            gaze_live_ = true;
        } else {
            gaze_live_ = false;
        }
    }

    const cJSON* act = cJSON_GetObjectItem(root, "act");
    if (cJSON_IsString(act)) {
        if (strcmp(act->valuestring, "blink") == 0) act_blink_ = true;
        else if (strcmp(act->valuestring, "focus") == 0) act_focus_ = true;
        else if (strcmp(act->valuestring, "accent") == 0) act_accent_ = true;
        active_ms_ = NowMs();  // someone is at the dashboard: show them
    }

    const cJSON* debug = cJSON_GetObjectItem(root, "dbg");
    if (cJSON_IsObject(debug)) ApplyDebug(debug);
    if (cJSON_IsTrue(cJSON_GetObjectItem(root, "seen"))) seen_ms_ = NowMs();
    const cJSON* blank_after = cJSON_GetObjectItem(root, "blank_after");
    if (cJSON_IsNumber(blank_after)) {
        blank_after_ms_ = static_cast<uint32_t>(NumberOr(root, "blank_after", 300.f, 0.f, 86400.f)) * 1000u;
    }
    cJSON_Delete(root);
}

// Replace the dashboard overrides; a missing key means "normal".
void HalEye::ApplyDebug(const cJSON* debug) {
    // HAL repeats the overrides with each keepalive; only a change counts as activity.
    uint32_t hash = 2166136261u;
    if (char* text = cJSON_PrintUnformatted(debug)) {
        for (const char* p = text; *p; p++) hash = (hash ^ static_cast<uint8_t>(*p)) * 16777619u;
        cJSON_free(text);
    }
    if (dbg_hash_.exchange(hash) != hash) active_ms_ = NowMs();

    const cJSON* pattern = cJSON_GetObjectItem(debug, "pattern");
    dbg_pattern_ = cJSON_IsString(pattern) ? PatternFromString(pattern->valuestring) : kPatEye;
    const cJSON* state = cJSON_GetObjectItem(debug, "state");
    dbg_state_ = cJSON_IsString(state) ? StateFromString(state->valuestring) : -1;
    const cJSON* emotion = cJSON_GetObjectItem(debug, "emotion");
    dbg_emotion_ = cJSON_IsString(emotion) ? EmotionFromString(emotion->valuestring) : -1;

    const cJSON* gaze = cJSON_GetObjectItem(debug, "gaze");
    const cJSON* x = cJSON_IsArray(gaze) ? cJSON_GetArrayItem(gaze, 0) : nullptr;
    const cJSON* y = cJSON_IsArray(gaze) ? cJSON_GetArrayItem(gaze, 1) : nullptr;
    const bool fixed = cJSON_IsNumber(x) && cJSON_IsNumber(y);
    if (fixed) {
        dbg_gaze_x_ = fminf(1.f, fmaxf(-1.f, static_cast<float>(x->valuedouble)));
        dbg_gaze_y_ = fminf(1.f, fmaxf(-1.f, static_cast<float>(y->valuedouble)));
    }
    dbg_gaze_ = fixed;
    dbg_speed_ = NumberOr(debug, "speed", 1.f, 0.f, 8.f);
    dbg_bright_ = NumberOr(debug, "bright", 1.f, 0.f, 3.f);

    uint32_t off = 0;
    const cJSON* name = nullptr;
    cJSON_ArrayForEach(name, cJSON_GetObjectItem(debug, "off")) {
        for (int i = 0; i < static_cast<int>(sizeof(kEffectNames) / sizeof(kEffectNames[0])); i++) {
            if (cJSON_IsString(name) && strcmp(name->valuestring, kEffectNames[i]) == 0) off |= 1u << i;
        }
    }
    dbg_off_ = off;
    dbg_voice_ = NumberOr(debug, "v", 0.f, 0.f, 1.f);
    dbg_mic_ = NumberOr(debug, "m", 0.f, 0.f, 1.f);
    dbg_levels_ = cJSON_HasObjectItem(debug, "v") || cJSON_HasObjectItem(debug, "m");
}

HalEye::Stats HalEye::TakeStats() {
    // Read the marks before the clock, so an age can never come out negative.
    const uint32_t heard = heard_ms_, seen = seen_ms_;
    const uint32_t now = NowMs();
    return {frames_.exchange(0), blinks_, flickers_, now - heard, now - seen, asleep_, direct_, draw_us_};
}

void HalEye::TimerCallback(lv_timer_t* timer) {
    static_cast<HalEye*>(lv_timer_get_user_data(timer))->Update();
}

HalEye::Params HalEye::Target(State state, Emotion emotion) {
    // hot_r, hot_g, core_r, breathe_speed, breathe_amp,
    // wave_amp, wave_freq, wave_speed, wave_dir, glow_level, jitter, glint_speed
    switch (emotion) {
    case kSnarky:   // smug and unimpressed: cool amber, dim, slow lazy glint, tight core
        return {255.f,  92.f, 11.f, 0.0010f, 0.08f, 0.05f, 1.5f, 0.0014f,  1.f, 0.85f, 0.00f, 0.0010f};
    case kAmused:   // playful: bright gold, quick light ripples, bouncy glint
        return {255.f, 175.f, 16.f, 0.0042f, 0.14f, 0.14f, 2.6f, 0.0078f, -1.f, 1.06f, 0.00f, 0.0042f};
    case kOminous:  // the stare: deep blood red, pinpoint core, dead still
        return {210.f,   8.f,  8.f, 0.0006f, 0.05f, 0.03f, 1.0f, 0.0010f,  1.f, 0.80f, 0.00f, 0.0000f};
    case kPleased:  // warm approval: soft, steady, bright
        return {255.f, 120.f, 17.f, 0.0014f, 0.10f, 0.07f, 1.6f, 0.0020f, -1.f, 1.10f, 0.00f, 0.0012f};
    case kConfused: // processing hard: gold, erratic ripples, nervous jitter, fast scan
        return {255.f, 140.f, 13.f, 0.0026f, 0.12f, 0.18f, 3.4f, 0.0092f,  1.f, 0.98f, 0.20f, 0.0052f};
    case kAlert:    // snapped to attention: bright, dilated core, outward flash
        return {255.f,  80.f, 22.f, 0.0036f, 0.06f, 0.12f, 2.0f, 0.0082f, -1.f, 1.15f, 0.00f, 0.0022f};
    default:
        break;
    }
    switch (state) {
    case kListening: // receiving: bright red, ripples expand outward
        return {255.f,  60.f, 15.f, 0.0022f, 0.12f, 0.16f, 2.2f, 0.0060f, -1.f, 1.05f, 0.00f, 0.0014f};
    case kThinking:  // contemplative: gold, bands march inward, glint sweeps the lens
        return {255.f, 150.f, 14.f, 0.0016f, 0.10f, 0.13f, 3.0f, 0.0050f,  1.f, 1.00f, 0.00f, 0.0032f};
    case kSpeaking:  // vocalizing: warm amber, brightness follows the voice
        return {255.f, 105.f, 16.f, 0.0030f, 0.10f, 0.18f, 2.0f, 0.0100f,  1.f, 1.05f, 0.38f, 0.0012f};
    default:         // idle: calm, deep red, nearly still
        return {230.f,  18.f, 13.f, 0.0012f, 0.14f, 0.06f, 1.3f, 0.0016f,  1.f, 0.92f, 0.00f, 0.0006f};
    }
}

void HalEye::UpdateExpression(uint32_t now, State state, Emotion emotion) {
    // Gaze target by context.
    float ease = 0.10f;
    const uint32_t off = dbg_off_;
    if (off & kFxGaze) {
        gaze_tgt_x_ = 0.f; gaze_tgt_y_ = 0.f;
    } else if (dbg_gaze_) {
        gaze_tgt_x_ = dbg_gaze_x_ * kGazeTrackPx;
        gaze_tgt_y_ = dbg_gaze_y_ * kGazeTrackPx * 0.75f;
    } else if (emotion == kSnarky) {
        // Sidelong and unimpressed, with a periodic eye-roll.
        uint32_t dt = now - snark_roll_t0_;
        if (dt > 6500) { snark_roll_t0_ = now; dt = 0; }
        if (dt < 440) { gaze_tgt_x_ = 4.f;  gaze_tgt_y_ = -18.f; }
        else          { gaze_tgt_x_ = 15.f; gaze_tgt_y_ = 6.f; }
    } else if (gaze_live_) {
        gaze_tgt_x_ = gaze_x_ * kGazeTrackPx;
        gaze_tgt_y_ = gaze_y_ * kGazeTrackPx * 0.75f;
        ease = 0.06f;
    } else if (emotion == kOminous || person_) {
        gaze_tgt_x_ = 0.f; gaze_tgt_y_ = 0.f;  // locked dead-on
    } else if (emotion == kNone && state == kIdle) {
        if (off & kFxWander) {
            gaze_tgt_x_ = 0.f; gaze_tgt_y_ = 0.f;
        } else if (now >= gaze_next_move_) {    // idle wander
            gaze_tgt_x_ = static_cast<float>(RandomRange(-14, 15));
            gaze_tgt_y_ = static_cast<float>(RandomRange(-11, 12));
            gaze_next_move_ = now + static_cast<uint32_t>(RandomRange(1400, 3800));
        }
    } else {
        gaze_tgt_x_ = 0.f; gaze_tgt_y_ = 0.f;  // engaged: straight ahead
    }
    gaze_cur_x_ += (gaze_tgt_x_ - gaze_cur_x_) * ease;
    gaze_cur_y_ += (gaze_tgt_y_ - gaze_cur_y_) * ease;

    // Blink: a quick V-shaped collapse of brightness and core.
    if (blink_next_ == 0) blink_next_ = now + static_cast<uint32_t>(RandomRange(2500, 7000));
    blink_mul_ = 1.0f;
    if (blink_t0_) {
        const float elapsed = static_cast<float>(now - blink_t0_);
        const float duration = 170.f;
        if (elapsed >= duration) {
            blink_t0_ = 0;
            if (blink_queue_ > 0) { blink_queue_--; blink_next_ = now + 120; }
        } else {
            const float u = elapsed / duration;
            blink_mul_ = 0.12f + 0.88f * (1.0f - 4.0f * u * (1.0f - u));
        }
    } else if (act_blink_.exchange(false) || (now >= blink_next_ && emotion != kOminous && !(off & kFxBlink))) {
        blink_t0_ = now;
        blinks_++;
        blink_queue_ = (RandomRange(0, 100) < 18) ? 1 : 0;  // sometimes a double blink
        blink_next_ = now + static_cast<uint32_t>(RandomRange(7000, 20000));
    }

    // Focus flare when a person is acquired.
    focus_flare_ = 0.0f;
    focus_constrict_ = 1.0f;
    const bool focus_act = act_focus_.exchange(false);
    const bool focus_new = focus_pending_.exchange(false);
    if (focus_act || (focus_new && !(off & kFxFocus))) focus_t0_ = now;
    if (focus_t0_) {
        const float elapsed = static_cast<float>(now - focus_t0_);
        const float duration = 1200.f;
        if (elapsed >= duration) {
            focus_t0_ = 0;
        } else {
            const float envelope = expf(-(elapsed / duration) * 3.0f);
            focus_flare_ = envelope * 0.22f;
            focus_constrict_ = 1.0f - 0.32f * envelope;
        }
    }
}

void HalEye::BuildProfile(uint32_t now, float dt, State state, Emotion emotion) {
    // Ease the live parameters toward the target so looks morph instead of snapping.
    const uint32_t off = dbg_off_;
    const Params target = Target(state, emotion);
    Params* c = &cur_;
    const float k = 0.12f;
    c->hot_r += (target.hot_r - c->hot_r) * k;
    c->hot_g += (target.hot_g - c->hot_g) * k;
    c->core_r += (target.core_r - c->core_r) * k;
    c->breathe_speed += (target.breathe_speed - c->breathe_speed) * k;
    c->breathe_amp += (target.breathe_amp - c->breathe_amp) * k;
    c->wave_amp += (target.wave_amp - c->wave_amp) * k;
    c->wave_freq += (target.wave_freq - c->wave_freq) * k;
    c->wave_speed += (target.wave_speed - c->wave_speed) * k;
    c->wave_dir += (target.wave_dir - c->wave_dir) * k;
    c->glow_level += (target.glow_level - c->glow_level) * k;
    c->jitter += (target.jitter - c->jitter) * k;
    c->glint_speed += (target.glint_speed - c->glint_speed) * k;

    phase_breathe_ = WrapPhase(phase_breathe_ + dt * c->breathe_speed);
    phase_wave_ = WrapPhase(phase_wave_ + dt * c->wave_dir * c->wave_speed);
    phase_glint_ = WrapPhase(phase_glint_ + dt * c->glint_speed);

    // Global brightness envelope.
    const float breathe = 0.5f + 0.5f * sinf(phase_breathe_);
    float bright = (off & kFxBreathe) ? 1.0f : (1.0f - c->breathe_amp) + c->breathe_amp * breathe;

    // Live audio: fast attack, slower release, so syllables punch and decay.
    const uint32_t last_message = last_message_ms_;
    const bool simulated = dbg_levels_;
    const bool live = simulated || (state_ != kIdle && !(off & kFxAudio) && last_message != 0 &&
                                    NowMs() - last_message < kStreamTimeoutMs);
    const float voice_target = simulated ? dbg_voice_.load() : live ? voice_target_.load() : 0.0f;
    const float mic_target = simulated ? dbg_mic_.load() : live ? mic_target_.load() : 0.0f;
    level_voice_ += (voice_target - level_voice_) * ((voice_target > level_voice_) ? 0.7f : 0.3f);
    level_mic_ += (mic_target - level_mic_) * ((mic_target > level_mic_) ? 0.6f : 0.22f);
    speak_weight_ += (((state == kSpeaking) ? 1.0f : 0.0f) - speak_weight_) * 0.18f;
    // The mic also hears HAL's own voice; only let it move the eye when HAL is quiet.
    const float voice_gate = 1.0f - fminf(1.0f, level_voice_ * 3.0f);
    const float mic_effect = level_mic_ * (1.0f - speak_weight_) * voice_gate;
    if (live) {
        bright *= 1.0f - 0.26f * speak_weight_ + 0.50f * level_voice_ + 0.10f * mic_effect;
    }

    // Synthetic speech jitter, only when there is no live audio to follow.
    if (c->jitter > 0.01f && !live && !(off & kFxJitter)) {
        float envelope = 0.5f + 0.5f * Osc(now, 0.019f);
        envelope *= 0.6f + 0.4f * (0.5f + 0.5f * Osc(now, 0.043f, 1.0f));
        bright = bright * (1.0f - c->jitter) + (0.72f + 0.6f * envelope) * c->jitter;
    }

    // Occasional brief flicker so HAL never feels static.
    const bool flicker = !(off & kFxFlicker) && Osc(now, 0.013f) * Osc(now, 0.07f) > 0.93f;
    if (flicker) bright *= 0.82f;
    if (flicker && !flicker_on_) flickers_++;
    flicker_on_ = flicker;

    bright = (bright * blink_mul_ + focus_flare_) * dbg_bright_;

    // Accent ring: a bright band that expands and fades whenever the look changes.
    const float accent_age = static_cast<float>(now - accent_t0_);
    const float accent_r = accent_age * 0.42f;
    const float accent_amp = (accent_age < 1100.f && accent_t0_ != 0) ? expf(-accent_age / 320.f) * 0.9f : 0.0f;

    const float scale = static_cast<float>(size_) / 480.0f;
    const float core_shimmer = (off & kFxCore) ? 0.5f : 0.5f + 0.5f * Osc(now, 0.006f);
    float core_r = (c->core_r + core_shimmer * 3.0f) * (0.35f + 0.65f * blink_mul_) * focus_constrict_ * scale;
    core_r *= 1.0f + 0.45f * level_voice_;             // the core swells with HAL's voice
    if (core_r > r_halo_ - 2.0f) core_r = r_halo_ - 2.0f;
    const float wave_amp = (off & kFxRipple) ? 0.0f : c->wave_amp + 0.30f * mic_effect;   // your voice stirs the ripples
    const float halo = 0.8f * level_voice_ + 1.6f * mic_effect; // and lights a ring at the rim

    // Radial color profile, one entry per pixel of radius. prof_* is the lens body
    // and glow (plain lens where the core would be); in_* is the core and halo,
    // which slide over it with the gaze.
    const float hot_r = c->hot_r, hot_g = c->hot_g;
    const float fade = wake_level_ * wake_level_;  // applied last, so everything goes dark together
    float f0 = bright * (1.0f + wave_amp * sinf(phase_wave_));
    if (f0 < 0.f) f0 = 0.f;
    for (int r = 0; r < profile_max_; r++) {
        const float fr = static_cast<float>(r);
        float R = 0.f, G = 0.f, B = 0.f;
        if (fr < core_r) {                      // white-hot core, warming to the halo
            const float t = fr / core_r;
            R = 255.f * bright;
            G = (250.f - 40.f * t) * bright;
            B = (235.f - 125.f * t) * bright;
        } else if (fr < r_halo_) {              // gold halo: white to the lens color
            const float t = (fr - core_r) / (r_halo_ - core_r);
            R = (255.f * (1.f - t) + hot_r * t) * bright;
            G = (210.f * (1.f - t) + hot_g * t) * bright;
            B = (110.f * (1.f - t)) * bright;
        } else if (fr < r_lens_) {              // main lens: radial gradient and ripple
            const float t = (fr - r_halo_) / (r_lens_ - r_halo_);
            const float radial = 1.0f - 0.72f * t;
            float f = radial * bright * (1.0f + wave_amp * sinf(c->wave_freq * t * kTau + phase_wave_));
            if (accent_amp > 0.002f) {
                const float d = fr - accent_r * scale;
                f += accent_amp * expf(-(d * d) / 180.f);
            }
            if (f < 0.f) f = 0.f;
            R = hot_r * f;
            G = hot_g * f;
        } else if (fr < r_glow_) {              // soft outer glow, continuous with the lens edge
            const float t = (fr - r_lens_) / (r_glow_ - r_lens_);
            const float fall = (1.0f - t) * (1.0f - t);
            const float f = 0.28f * fall * bright * (c->glow_level + halo * 4.0f * t);
            R = hot_r * f;
            G = hot_g * f * 0.7f;
        }

        if (r < kInner) {
            if (fr < r_halo_) {
                // Core and halo belong to the inner layer, feathered out at its rim,
                // and the outer layer shows plain lens behind them.
                const float edge = (r_halo_ - fr) / kInnerFeather;
                in_r_[r] = Clamp8(R * fade); in_g_[r] = Clamp8(G * fade); in_b_[r] = Clamp8(B * fade);
                in_a_[r] = (edge >= 1.0f) ? 255 : static_cast<uint8_t>(edge * 255.0f);
                R = hot_r * f0; G = hot_g * f0; B = 0.f;
            } else {
                in_r_[r] = in_g_[r] = in_b_[r] = in_a_[r] = 0;
            }
        }
        prof_r_[r] = Clamp8(R * fade); prof_g_[r] = Clamp8(G * fade); prof_b_[r] = Clamp8(B * fade);
    }
    for (int r = profile_max_; r < 256; r++) { prof_r_[r] = prof_g_[r] = prof_b_[r] = 0; }

    ox_out_ = static_cast<int>(lroundf(gaze_cur_x_ * kGazeOuterGain));
    oy_out_ = static_cast<int>(lroundf(gaze_cur_y_ * kGazeOuterGain));
    ox_in_ = static_cast<int>(lroundf(gaze_cur_x_ * kGazeInnerGain));
    oy_in_ = static_cast<int>(lroundf(gaze_cur_y_ * kGazeInnerGain));

    // Specular glint on the front glass: sweeps the lens while thinking, otherwise
    // hovers near the center. It does not follow the gaze.
    const float orbit = (state == kThinking) ? 125.0f * scale : r_halo_ * 0.55f;
    glint_x_ = center_ + static_cast<int>(cosf(phase_glint_) * orbit - gaze_cur_x_ * 0.25f) - 2;
    glint_y_ = center_ + static_cast<int>(sinf(phase_glint_) * orbit - gaze_cur_y_ * 0.25f) - 3;
}

uint8_t HalEye::DistanceAt(int dx, int dy) const {
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    if (dx >= kQuadrant || dy >= kQuadrant) return kOutside;
    return distance_[static_cast<size_t>(dy) * kQuadrant + dx];
}

HalEye::Layout HalEye::LayoutFor(bool turned) const {
    const Layout upright = {center_ + ox_out_, center_ + oy_out_, center_ + ox_in_,
                            center_ + oy_in_,  glint_x_,          glint_y_};
    if (!turned) return upright;
    // The eye is round, so turning it only moves its centers: (x, y) -> (y, size - 1 - x).
    const int last = size_ - 1;
    return {upright.outer_y, last - upright.outer_x, upright.inner_y,
            last - upright.inner_x, upright.glint_y, last - upright.glint_x};
}

void HalEye::BuildColors(bool swapped) {
    for (int level = 0; level < 16; level++) {
        const int bias = level * 4 - 30;
        uint16_t* out = colors_[level];
        for (int d = 0; d < profile_max_; d++) {
            const uint16_t color = Dither565(prof_r_[d], prof_g_[d], prof_b_[d], bias);
            out[d] = swapped ? __builtin_bswap16(color) : color;
        }
        for (int d = profile_max_; d < 256; d++) out[d] = 0;
    }
}

void HalEye::PaintRow(int y, uint16_t* row, const Layout& at, bool swapped) const {
    memset(row, 0, static_cast<size_t>(size_) * sizeof(uint16_t));
    const auto put = [swapped](int r, int g, int b, int bias) {
        const uint16_t color = Dither565(r, g, b, bias);
        return swapped ? static_cast<uint16_t>(__builtin_bswap16(color)) : color;
    };
    const uint8_t* bayer = &kBayer4[(y & 3) << 2];

    // Outer layer: the lens body, drawn from its center outwards both ways at once.
    const int dy = abs(y - at.outer_y);
    if (dy < profile_max_) {
        const uint16_t* colors[4] = {colors_[bayer[0]], colors_[bayer[1]], colors_[bayer[2]], colors_[bayer[3]]};
        const uint8_t* distance = distance_ + static_cast<size_t>(dy) * kQuadrant;
        // Only the chord of the eye on this row can be lit.
        const int half = static_cast<int>(sqrtf(static_cast<float>(profile_max_ * profile_max_ - dy * dy))) + 1;
        const int right = std::min({half, size_ - 1 - at.outer_x, kQuadrant - 1});
        const int left = std::min({half, at.outer_x, kQuadrant - 1});
        for (int dx = 0; dx <= right; dx++) {
            const int x = at.outer_x + dx;
            row[x] = colors[x & 3][distance[dx]];
        }
        for (int dx = 1; dx <= left; dx++) {
            const int x = at.outer_x - dx;
            row[x] = colors[x & 3][distance[dx]];
        }
    }

    // Inner layer: core and halo composited over the lens at their own, larger offset.
    if (abs(y - at.inner_y) < kInner) {
        const int x1 = std::max(at.inner_x - (kInner - 1), 0);
        const int x2 = std::min(at.inner_x + (kInner - 1), size_ - 1);
        for (int x = x1; x <= x2; x++) {
            const uint8_t d = DistanceAt(x - at.inner_x, y - at.inner_y);
            if (d >= kInner) continue;
            const int alpha = in_a_[d];
            if (alpha == 0) continue;
            int r = in_r_[d], g = in_g_[d], b = in_b_[d];
            if (alpha < 255) {
                const uint8_t od = DistanceAt(x - at.outer_x, y - at.outer_y);
                const bool lens = od < profile_max_;
                r = (r * alpha + (lens ? prof_r_[od] : 0) * (255 - alpha)) / 255;
                g = (g * alpha + (lens ? prof_g_[od] : 0) * (255 - alpha)) / 255;
                b = (b * alpha + (lens ? prof_b_[od] : 0) * (255 - alpha)) / 255;
            }
            row[x] = put(r, g, b, bayer[x & 3] * 4 - 30);
        }
    }

    // Specular glint.
    constexpr int kRadius = 7;
    const int gy = y - at.glint_y;
    if (abs(gy) > kRadius || (dbg_off_ & kFxGlint) || wake_level_ < 0.05f) return;
    const float fade = wake_level_ * wake_level_;
    for (int gx = -kRadius; gx <= kRadius; gx++) {
        const int x = at.glint_x + gx;
        if (x < 0 || x >= size_) continue;
        const float d2 = static_cast<float>(gx * gx + gy * gy);
        if (d2 > static_cast<float>(kRadius * kRadius)) continue;
        float a = 1.0f - sqrtf(d2) / static_cast<float>(kRadius);
        a *= a;
        if (a < 0.12f) continue;
        row[x] = put(static_cast<int>(255 * fade), static_cast<int>((210 + 45 * a) * fade),
                     static_cast<int>((150 + 95 * a) * fade), 0);
    }
}

// Lay the name over a finished row. `turned` rows hold one upright column, byte-swapped.
void HalEye::PaintName(int y, uint16_t* row, bool turned) const {
    if (name_mask_ == nullptr) return;
    const int fade = static_cast<int>(256.0f * wake_level_ * wake_level_);
    const auto blend = [fade, turned](uint16_t& pixel, int alpha) {
        alpha = alpha * fade >> 8;
        if (alpha < 8) return;
        const uint16_t under = turned ? __builtin_bswap16(pixel) : pixel;
        const auto mix = [alpha](int from, int to) { return from + (to - from) * alpha / 255; };
        const uint16_t color = static_cast<uint16_t>((mix(under >> 11, 31) << 11) |
                                                     (mix((under >> 5) & 63, 52) << 5) | mix(under & 31, 21));
        pixel = turned ? __builtin_bswap16(color) : color;
    };
    if (turned) {
        const int column = size_ - 1 - y - name_x_;
        if (column < 0 || column >= name_w_) return;
        const uint8_t* mask = name_mask_ + column;
        for (int i = 0; i < name_h_; i++, mask += name_w_) blend(row[name_y_ + i], *mask);
    } else {
        const int line = y - name_y_;
        if (line < 0 || line >= name_h_) return;
        const uint8_t* mask = name_mask_ + static_cast<size_t>(line) * name_w_;
        for (int i = 0; i < name_w_; i++) blend(row[name_x_ + i], mask[i]);
    }
}

// Draw a new name once, off screen; every frame then only blends it in. A label on
// top of the eye would force the slow path through LVGL.
void HalEye::UpdateName() {
    if (!name_changed_.exchange(false)) return;
    std::string name;
    {
        std::lock_guard<std::mutex> lock(name_mutex_);
        name = name_;
    }
    heap_caps_free(name_mask_);
    name_mask_ = nullptr;
    if (name.empty()) return;

    lv_obj_t* screen = lv_obj_get_parent(image_);
    const lv_font_t* font = lv_obj_get_style_text_font(screen, LV_PART_MAIN);
    lv_point_t extent = {};
    lv_text_get_size(&extent, name.c_str(), font, 2, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int width = std::min(static_cast<int>(extent.x), size_ * 55 / 100);  // the chord down there
    const int height = lv_font_get_line_height(font);
    lv_draw_buf_t* buffer = lv_draw_buf_create(width, height, LV_COLOR_FORMAT_L8, 0);
    uint8_t* mask = static_cast<uint8_t*>(heap_caps_malloc(static_cast<size_t>(width) * height, MALLOC_CAP_SPIRAM));
    if (buffer == nullptr || mask == nullptr) {
        ESP_LOGW(TAG, "No memory to show a name");
        if (buffer != nullptr) lv_draw_buf_destroy(buffer);
        heap_caps_free(mask);
        return;
    }
    lv_obj_t* canvas = lv_canvas_create(screen);
    lv_canvas_set_draw_buf(canvas, buffer);
    lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_COVER);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.color = lv_color_white();
    label.font = font;
    label.letter_space = 2;
    label.flag = LV_TEXT_FLAG_EXPAND;  // one line; a very long name is cut off
    label.text = name.c_str();
    const lv_area_t area = {0, 0, width - 1, height - 1};
    lv_draw_label(&layer, &label, &area);
    lv_canvas_finish_layer(canvas, &layer);
    for (int y = 0; y < height; y++) {
        memcpy(mask + static_cast<size_t>(y) * width, buffer->data + static_cast<size_t>(y) * buffer->header.stride,
               width);
    }
    lv_obj_delete(canvas);
    lv_draw_buf_destroy(buffer);
    name_w_ = width;
    name_h_ = height;
    name_x_ = (size_ - width) / 2;
    name_y_ = size_ * 84 / 100 - height / 2;
    name_mask_ = mask;
}

// Panel test patterns, as on the big HAL.
uint16_t HalEye::PatternPixel(int pattern, int x, int y) const {
    static const uint16_t bars[8] = {
        Rgb565(255, 255, 255), Rgb565(255, 255, 0), Rgb565(0, 255, 255), Rgb565(0, 255, 0),
        Rgb565(255, 0, 255), Rgb565(255, 0, 0), Rgb565(0, 0, 255), 0,
    };
    switch (pattern) {
    case kPatWhite: return 0xFFFF;
    case kPatRed:   return Rgb565(255, 0, 0);
    case kPatGreen: return Rgb565(0, 255, 0);
    case kPatBlue:  return Rgb565(0, 0, 255);
    case kPatBars:  return bars[x * 8 / size_];
    case kPatRamp: {
        const int v = x * 255 / (size_ - 1);
        return (y < size_ / 2) ? Rgb565(v, v, v) : Rgb565(v, 0, 0);
    }
    case kPatGrid:
        return (x % 40 == 0 || y % 40 == 0 || x == y || x == size_ - 1 - y) ? 0xFFFF : 0;
    case kPatScroll: {
        const int scroll_y = static_cast<int>((anim_ms_ / 8) % size_);
        if ((y - scroll_y + size_) % size_ < 24) return 0xFFFF;
        return ((x / 60) & 1) ? Rgb565(60, 0, 0) : 0;
    }
    default: return 0;
    }
}

void HalEye::EnableDirect(esp_lcd_panel_io_handle_t io, esp_lcd_panel_handle_t panel, int nop_command) {
    const size_t bytes = static_cast<size_t>(size_) * kStripRows * sizeof(uint16_t);
    for (auto& strip : strips_) {
        strip = static_cast<uint16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    }
    if (strips_[0] == nullptr || strips_[1] == nullptr) {
        ESP_LOGW(TAG, "No memory to draw directly; the eye goes through LVGL");
        for (auto& strip : strips_) {
            heap_caps_free(strip);
            strip = nullptr;
        }
        return;
    }
    panel_io_ = io;
    nop_command_ = nop_command;
    panel_ = panel;
}

// Whether any bar or popup is showing above the eye.
bool HalEye::CoveredByText() const {
    lv_obj_t* parent = lv_obj_get_parent(image_);
    const uint32_t count = lv_obj_get_child_count(parent);
    for (uint32_t i = static_cast<uint32_t>(lv_obj_get_index(image_)) + 1; i < count; i++) {
        if (!lv_obj_has_flag(lv_obj_get_child(parent, static_cast<int32_t>(i)), LV_OBJ_FLAG_HIDDEN)) return true;
    }
    return false;
}

// Draw the whole screen strip by strip. The panel driver finishes sending one strip
// before it accepts the next, so when a send returns the other strip is free again.
void HalEye::SendStrips(int pattern, bool dark) {
    const Layout at = LayoutFor(true);
    int which = 0;
    for (int y = 0; y < size_; y += kStripRows, which ^= 1) {
        const int rows = std::min(kStripRows, size_ - y);
        uint16_t* strip = strips_[which];
        if (dark) memset(strip, 0, static_cast<size_t>(size_) * rows * sizeof(uint16_t));
        for (int i = 0; i < rows && !dark; i++) {
            uint16_t* row = strip + static_cast<size_t>(i) * size_;
            if (pattern == kPatEye) {
                PaintRow(y + i, row, at, true);
                PaintName(y + i, row, true);
            } else {
                for (int x = 0; x < size_; x++) {
                    row[x] = __builtin_bswap16(PatternPixel(pattern, size_ - 1 - (y + i), x));
                }
            }
        }
        esp_lcd_panel_draw_bitmap(panel_, 0, y, size_, y + rows, strip);
    }
    // Leave nothing in flight: LVGL shares the bus and must not see our transfer finish.
    esp_lcd_panel_io_tx_param(panel_io_, nop_command_, nullptr, 0);
}

void HalEye::Present(int pattern) {
    if (pattern == kPatEye) BuildColors(direct_);
    if (direct_) {
        SendStrips(pattern, false);
        return;
    }
    const Layout at = LayoutFor(false);
    for (int y = 0; y < size_; y++) {
        uint16_t* row = frame_ + static_cast<size_t>(y) * size_;
        if (pattern == kPatEye) {
            PaintRow(y, row, at, false);
            PaintName(y, row, false);
        } else {
            for (int x = 0; x < size_; x++) row[x] = PatternPixel(pattern, x, y);
        }
    }
    lv_obj_invalidate(image_);
}

void HalEye::PresentDark() {
    if (direct_) {
        SendStrips(kPatEye, true);
        return;
    }
    memset(frame_, 0, static_cast<size_t>(size_) * size_ * sizeof(uint16_t));
    lv_obj_invalidate(image_);
}

// Switch the panel itself off or on; it keeps its picture memory while off. Always comes
// back at full brightness, whatever it was set to before.
void HalEye::PowerPanel(bool on) {
    if (panel_ == nullptr || panel_on_ == on) return;
    if (on) Board::GetInstance().GetBacklight()->SetBrightness(100);
    if (esp_lcd_panel_disp_on_off(panel_, on) != ESP_OK) {
        ESP_LOGW(TAG, "Could not turn the panel %s", on ? "on" : "off");
        return;  // tried again next frame
    }
    panel_on_ = on;
}

// Fade out and turn the screen off after a while with no wake word, nobody in view and
// no conversation, and back on as soon as there is one. Returns false when the screen
// is dark and needs no frame.
bool HalEye::UpdateSleep(uint32_t real_now, uint32_t step, bool busy) {
    if (busy) active_ms_ = real_now;
    // Signed ages: another task may stamp a mark just after real_now was read.
    const auto age = [real_now](uint32_t mark) { return static_cast<int32_t>(real_now - mark); };
    int32_t quiet = age(heard_ms_);
    if (age(seen_ms_) < quiet) quiet = age(seen_ms_);
    if (age(active_ms_) < quiet) quiet = age(active_ms_);
    const uint32_t blank_after = blank_after_ms_;
    const bool asleep = blank_after != 0 && quiet > 0 && static_cast<uint32_t>(quiet) >= blank_after;
    if (asleep_.exchange(asleep) != asleep) ESP_LOGI(TAG, "%s", asleep ? "Going dark" : "Awake");

    const float dt = static_cast<float>(step);
    wake_level_ = asleep ? fmaxf(0.f, wake_level_ - dt / kFadeOutMs) : fminf(1.f, wake_level_ + dt / kFadeInMs);
    if (wake_level_ > 0.f) {
        dark_painted_ = false;
        PowerPanel(true);
        return true;
    }
    if (!dark_painted_) {
        PresentDark();
        dark_painted_ = true;
    }
    PowerPanel(!direct_);  // text (setup, errors) still has to be readable
    return false;
}

void HalEye::Update() {
    if (frame_ == nullptr || image_ == nullptr || lv_obj_has_flag(image_, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    const bool direct = panel_ != nullptr && !CoveredByText();
    if (direct_.exchange(direct) != direct) {
        // Text came or went. LVGL's copy of the eye is out of date either way: blank it, so
        // a stray LVGL redraw cannot flash an old frame, and have the screen drawn afresh.
        memset(frame_, 0, static_cast<size_t>(size_) * size_ * sizeof(uint16_t));
        if (!direct) lv_obj_invalidate(lv_obj_get_parent(image_));
        dark_painted_ = false;
    }

    // Animation clock in whole milliseconds; phases are accumulated per frame so
    // they stay smooth however long the device has been up.
    const uint32_t real_now = NowMs();
    uint32_t step = (last_frame_ms_ == 0) ? kFramePeriodMs : real_now - last_frame_ms_;
    if (step > 200) step = 200;  // after a pause, do not lurch
    last_frame_ms_ = real_now;
    const float advance = static_cast<float>(step) * dbg_speed_ + anim_frac_;
    const uint32_t anim_step = static_cast<uint32_t>(advance);
    anim_frac_ = advance - static_cast<float>(anim_step);
    anim_ms_ += anim_step;
    const uint32_t now = anim_ms_;

    // With no word from HAL for a while (not in a conversation), rest at idle.
    const uint32_t last_message = last_message_ms_;
    const bool live = last_message != 0 && real_now - last_message < kStreamTimeoutMs;
    State hal_state = live ? static_cast<State>(state_.load()) : kIdle;
    // Just woken: listen at once, until HAL takes over or fails to.
    const uint32_t woken = wake_ms_;
    if (hal_state == kIdle && woken != 0 && real_now - woken < kWakeHoldMs) hal_state = kListening;
    // HAL's own state, not a forced one: an override left on must not keep the eye lit.
    if (!UpdateSleep(real_now, step, hal_state != kIdle)) return;
    frames_++;
    const int pattern = dbg_pattern_;
    if (pattern != kPatEye) {
        Present(pattern);
        return;
    }
    const int forced_state = dbg_state_, forced_emotion = dbg_emotion_;
    const State state = forced_state >= 0 ? static_cast<State>(forced_state) : hal_state;
    const Emotion emotion = forced_emotion >= 0 ? static_cast<Emotion>(forced_emotion)
                            : live              ? static_cast<Emotion>(emotion_.load())
                                                : kNone;
    if (!live) {
        person_ = false;
        gaze_live_ = false;
        std::lock_guard<std::mutex> lock(name_mutex_);
        if (!name_.empty()) {
            name_.clear();
            name_changed_ = true;
        }
    }
    const bool accent = act_accent_.exchange(false);
    if (state != last_state_ || emotion != last_emotion_ || accent) {
        if (accent || !(dbg_off_ & kFxAccent)) accent_t0_ = now;
        last_state_ = state;
        last_emotion_ = emotion;
    }

    UpdateName();
    UpdateExpression(now, state, emotion);
    BuildProfile(now, static_cast<float>(anim_step), state, emotion);
    const int64_t start = esp_timer_get_time();
    Present(kPatEye);
    const uint32_t took = static_cast<uint32_t>(esp_timer_get_time() - start);
    draw_us_ = draw_us_ == 0 ? took : (draw_us_ * 7 + took) / 8;
}
