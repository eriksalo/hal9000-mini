// HAL 9000's eye for the mini: a procedural lens drawn into a full-screen image.
//
// Port of hal9000/esp32_display/src/main.cpp (LVGL 8, 480 px) to LVGL 9 on the
// 466 px round AMOLED. The look, the per-state and per-emotion parameters and the
// message shapes are the same; the big HAL's debug patterns are left out.
//
// The eye is driven by "hal_eye" messages from headless HAL (see
// hal9000/backend_pipecat/hal/display_stream.py):
//   {"mode","state","person","emotion"}   what HAL is doing and how it feels
//   {"v": 0.4, "m": 0.0}                  loudness of HAL's voice and of the mic
//   {"g": [x, y]} / {"g": []}             where to look, or nobody in view
//   {"act": "blink" | "focus" | "accent"} one-shots
// With no message for a few seconds the eye falls back to its idle look.
#pragma once

#include <atomic>
#include <cstdint>

#include <lvgl.h>

class HalEye {
public:
    // Create the eye as a child of `parent`, `size` pixels square. LVGL lock held.
    bool Create(lv_obj_t* parent, int size);
    lv_obj_t* object() const { return image_; }

    // Apply one message payload (JSON text). Safe from any task.
    void HandleMessage(const char* json);

private:
    enum State { kIdle, kListening, kThinking, kSpeaking };
    enum Emotion { kNone, kSnarky, kAmused, kOminous, kPleased, kConfused, kAlert };
    struct Params {
        float hot_r, hot_g;
        float core_r;
        float breathe_speed, breathe_amp;
        float wave_amp, wave_freq, wave_speed, wave_dir;
        float glow_level, jitter, glint_speed;
    };

    static void TimerCallback(lv_timer_t* timer);
    void Update();
    void UpdateExpression(uint32_t now, State state, Emotion emotion);
    void BuildProfile(uint32_t now, float dt, State state, Emotion emotion);
    void Paint();
    static Params Target(State state, Emotion emotion);
    uint8_t DistanceAt(int dx, int dy) const;

    // Geometry, scaled from the 480 px original.
    int size_ = 0;
    int center_ = 0;
    float r_halo_ = 0, r_lens_ = 0, r_glow_ = 0;
    int profile_max_ = 0;

    lv_obj_t* image_ = nullptr;
    lv_image_dsc_t image_dsc_ = {};
    uint16_t* frame_ = nullptr;   // size_ * size_, RGB565
    uint8_t* distance_ = nullptr; // quadrant LUT, kQuadrant^2

    static constexpr int kQuadrant = 256;
    static constexpr int kInner = 48;
    static constexpr uint8_t kOutside = 255;

    uint8_t prof_r_[256] = {}, prof_g_[256] = {}, prof_b_[256] = {};
    uint8_t in_r_[kInner] = {}, in_g_[kInner] = {}, in_b_[kInner] = {}, in_a_[kInner] = {};
    int ox_out_ = 0, oy_out_ = 0, ox_in_ = 0, oy_in_ = 0;
    int glint_x_ = 0, glint_y_ = 0;

    // Written by HandleMessage (network task), read by the LVGL task.
    std::atomic<int> state_{kIdle};
    std::atomic<int> emotion_{kNone};
    std::atomic<bool> person_{false};
    std::atomic<float> voice_target_{0.0f};
    std::atomic<float> mic_target_{0.0f};
    std::atomic<float> gaze_x_{0.0f};
    std::atomic<float> gaze_y_{0.0f};
    std::atomic<bool> gaze_live_{false};
    std::atomic<bool> act_blink_{false};
    std::atomic<bool> act_focus_{false};
    std::atomic<bool> act_accent_{false};
    std::atomic<bool> focus_pending_{false};
    std::atomic<uint32_t> last_message_ms_{0};

    // Animation state (LVGL task only).
    Params cur_ = {230.f, 18.f, 13.f, 0.0012f, 0.14f, 0.06f, 1.3f, 0.0016f, 1.f, 0.92f, 0.f, 0.0006f};
    uint32_t anim_ms_ = 1;
    uint32_t last_frame_ms_ = 0;
    uint32_t accent_t0_ = 0;
    int last_state_ = kIdle;
    int last_emotion_ = kNone;
    float gaze_cur_x_ = 0, gaze_cur_y_ = 0, gaze_tgt_x_ = 0, gaze_tgt_y_ = 0;
    uint32_t gaze_next_move_ = 0;
    uint32_t snark_roll_t0_ = 0;
    uint32_t blink_t0_ = 0, blink_next_ = 0;
    int blink_queue_ = 0;
    uint32_t focus_t0_ = 0;
    float blink_mul_ = 1.0f, focus_flare_ = 0.0f, focus_constrict_ = 1.0f;
    float level_voice_ = 0, level_mic_ = 0, speak_weight_ = 0;
    float phase_breathe_ = 0, phase_wave_ = 0, phase_glint_ = 0;
};
