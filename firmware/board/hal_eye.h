// HAL 9000's eye for the mini: a procedural lens drawn into a full-screen image.
//
// Port of hal9000/esp32_display/src/main.cpp (LVGL 8, 480 px) to LVGL 9 on the
// 466 px round AMOLED. The look, the per-state and per-emotion parameters and the
// message shapes are the same.
//
// The eye is driven by "hal_eye" messages from headless HAL (see
// hal9000/backend_pipecat/hal/display_stream.py):
//   {"mode","state","person","emotion"}   what HAL is doing and how it feels
//   {"v": 0.4, "m": 0.0}                  loudness of HAL's voice and of the mic
//   {"g": [x, y]} / {"g": []}             where to look, or nobody in view
//   {"act": "blink" | "focus" | "accent"} one-shots
//   {"dbg": {...}}                       dashboard overrides (hal/eye_debug.py); {} clears
//   {"seen": true}                        somebody is in view
//   {"blank_after": 300}                  seconds with no wake word and nobody in view before the
//                                         screen turns off; 0 = never
// With no message for a few seconds the eye falls back to its idle look.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include <cJSON.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <lvgl.h>

class HalEye {
public:
    // Create the eye as a child of `parent`, `size` pixels square. LVGL lock held.
    bool Create(lv_obj_t* parent, int size);
    lv_obj_t* object() const { return image_; }

    // Let the eye draw straight to the panel whenever nothing is on top of it, already
    // turned a quarter counter-clockwise like the display (LV_DISPLAY_ROTATION_90).
    // Several times faster than going through LVGL. `nop_command` is a command that
    // does nothing: sending it waits for the pixels before it. LVGL lock held.
    void EnableDirect(esp_lcd_panel_io_handle_t io, esp_lcd_panel_handle_t panel, int nop_command);

    // Apply one message payload (JSON text). Safe from any task.
    void HandleMessage(const char* json);

    // The wake word was heard. The screen comes on and the eye turns to listening at once,
    // without waiting for HAL to answer. Safe from any task.
    void NoteWake() { wake_ms_ = Clock() | 1u; act_focus_ = true; heard_ms_ = Clock(); }

    struct Stats {
        uint32_t frames;  // since the last call
        uint32_t blinks, flickers;
        uint32_t heard_ms_ago, seen_ms_ago;
        bool asleep;
        bool direct;
        uint32_t draw_us;  // drawing one frame, average
    };
    Stats TakeStats();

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
    // Where the moving parts are, in the coordinates of whatever is being drawn into.
    struct Layout {
        int outer_x, outer_y, inner_x, inner_y, glint_x, glint_y;
    };
    static constexpr int kStripRows = 10;  // even: the panel only takes even rows

    Layout LayoutFor(bool turned) const;
    void BuildColors(bool swapped);
    void PaintRow(int y, uint16_t* row, const Layout& at, bool swapped) const;
    void PaintName(int y, uint16_t* row, bool turned) const;
    void UpdateName();
    uint16_t PatternPixel(int pattern, int x, int y) const;
    void Present(int pattern);
    void PresentDark();
    void PowerPanel(bool on);
    void SendStrips(int pattern, bool dark);
    bool CoveredByText() const;
    void ApplyDebug(const cJSON* debug);
    bool UpdateSleep(uint32_t real_now, uint32_t step, bool busy);
    static uint32_t Clock();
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

    // Direct drawing: two strips, one being drawn while the other is sent.
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    int nop_command_ = 0;
    uint16_t* strips_[2] = {};
    std::atomic<bool> direct_{false};
    std::atomic<uint32_t> draw_us_{0};
    // This frame's colors by dither level and distance, so a pixel is one lookup.
    uint16_t colors_[16][256] = {};

    // The name of whoever is in view, as opacity, one byte per pixel.
    std::mutex name_mutex_;
    std::string name_;                      // guarded by name_mutex_
    std::atomic<bool> name_changed_{false};
    uint8_t* name_mask_ = nullptr;          // LVGL task only, like the rest
    int name_x_ = 0, name_y_ = 0, name_w_ = 0, name_h_ = 0;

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
    std::atomic<uint32_t> wake_ms_{0};

    // Dashboard overrides; -1 or neutral values mean "follow HAL".
    std::atomic<int> dbg_pattern_{0};
    std::atomic<int> dbg_state_{-1};
    std::atomic<int> dbg_emotion_{-1};
    std::atomic<bool> dbg_gaze_{false};
    std::atomic<float> dbg_gaze_x_{0.0f}, dbg_gaze_y_{0.0f};
    std::atomic<float> dbg_speed_{1.0f};
    std::atomic<float> dbg_bright_{1.0f};
    std::atomic<uint32_t> dbg_off_{0};
    std::atomic<bool> dbg_levels_{false};
    std::atomic<float> dbg_voice_{0.0f}, dbg_mic_{0.0f};
    std::atomic<uint32_t> dbg_hash_{0};

    // Going dark when nobody is about. Times are Clock() milliseconds.
    std::atomic<uint32_t> blank_after_ms_{300000};
    // heard_ms_ is the last wake word; other sounds do not count.
    std::atomic<uint32_t> heard_ms_{0}, seen_ms_{0}, active_ms_{0};
    std::atomic<bool> asleep_{false};
    float wake_level_ = 1.0f;  // 0 dark .. 1 fully awake (LVGL task only)
    bool dark_painted_ = false;
    bool panel_on_ = true;

    std::atomic<uint32_t> frames_{0}, blinks_{0}, flickers_{0};

    // Animation state (LVGL task only).
    Params cur_ = {230.f, 18.f, 13.f, 0.0012f, 0.14f, 0.06f, 1.3f, 0.0016f, 1.f, 0.92f, 0.f, 0.0006f};
    uint32_t anim_ms_ = 1;
    float anim_frac_ = 0.0f;
    bool flicker_on_ = false;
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
