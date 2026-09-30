// HAL 9000 Mini - HAL Eye Animation Header
// Renders the iconic HAL 9000 red eye with state-based animations

#ifndef HAL_EYE_H
#define HAL_EYE_H

#include <Arduino.h>
#include <lvgl.h>
#include "config.h"
#include "hal_states.h"

class HalEye {
public:
    HalEye();
    ~HalEye();

    // Initialize on parent object
    bool create(lv_obj_t* parent);

    // Update animation (call every frame)
    void update();

    // Set animation state
    void setState(EyeAnimation state);
    EyeAnimation getState() { return _state; }

    // Set audio level for speaking animation (0.0 - 1.0)
    void setAudioLevel(float level);

    // Show status text below eye
    void setStatusText(const char* text);

    // Get LVGL canvas object
    lv_obj_t* getCanvas() { return _canvas; }

private:
    // Drawing methods
    void draw();
    void drawEyeRings(float brightness);
    void drawCore(float brightness, float scale);
    void drawGlow(float intensity);
    void drawStatusText();

    // Animation calculators
    float calcIdlePulse();
    float calcListeningPulse();
    float calcThinkingRotation();
    float calcSpeakingPulse();
    float calcErrorFlash();
    float calcStartupProgress();

    // Helper methods
    lv_color_t scaleColor(lv_color_t color, float scale);
    void fillCircle(int16_t x, int16_t y, int16_t r, lv_color_t color);
    void drawRing(int16_t x, int16_t y, int16_t r_outer, int16_t r_inner, lv_color_t color);

    // State
    EyeAnimation _state;
    float _audioLevel;
    unsigned long _stateStartTime;
    unsigned long _lastUpdateTime;
    float _animPhase;           // Animation phase (0-1 or accumulating)
    float _thinkingAngle;       // For rotating animation
    bool _created;

    // LVGL objects
    lv_obj_t* _canvas;
    lv_obj_t* _statusLabel;
    lv_color_t* _canvasBuf;

    // Center coordinates
    int16_t _centerX;
    int16_t _centerY;

    // Colors
    lv_color_t _colorBright;
    lv_color_t _colorDim;
    lv_color_t _colorOrange;
    lv_color_t _colorYellow;
    lv_color_t _colorBlack;
};

// Global instance
extern HalEye halEye;

#endif // HAL_EYE_H
