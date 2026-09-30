// HAL 9000 Mini - HAL Eye Animation Implementation
// The iconic red eye with concentric circles and state-based animations

#include "hal_eye.h"
#include <cmath>

// Global instance
HalEye halEye;

// Animation timing constants
#define ANIM_UPDATE_MS  33      // ~30 FPS
#define IDLE_CYCLE_MS   2000    // 2 second breathing cycle
#define LISTEN_CYCLE_MS 500     // Faster pulse when listening
#define THINK_CYCLE_MS  1500    // Rotation cycle
#define ERROR_FLASH_MS  200     // Error flash rate
#define STARTUP_MS      2000    // Startup animation duration

HalEye::HalEye() :
    _state(EyeAnimation::STARTUP),
    _audioLevel(0.0f),
    _stateStartTime(0),
    _lastUpdateTime(0),
    _animPhase(0.0f),
    _thinkingAngle(0.0f),
    _created(false),
    _canvas(nullptr),
    _statusLabel(nullptr),
    _canvasBuf(nullptr),
    _centerX(DISPLAY_WIDTH / 2),
    _centerY(DISPLAY_HEIGHT / 2)
{
    // Initialize colors
    _colorBright = lv_color_hex(0xFF0000);  // Bright red
    _colorDim = lv_color_hex(0x800000);     // Dim red
    _colorOrange = lv_color_hex(0xFF4400);  // Orange glow
    _colorYellow = lv_color_hex(0xFFAA00);  // Yellow highlight
    _colorBlack = lv_color_black();
}

HalEye::~HalEye() {
    if (_canvasBuf) {
        heap_caps_free(_canvasBuf);
    }
}

bool HalEye::create(lv_obj_t* parent) {
    if (_created) return true;

    // Allocate canvas buffer in PSRAM
    size_t bufSize = LV_CANVAS_BUF_SIZE_TRUE_COLOR(DISPLAY_WIDTH, DISPLAY_HEIGHT);
    _canvasBuf = (lv_color_t*)heap_caps_malloc(bufSize, MALLOC_CAP_SPIRAM);

    if (!_canvasBuf) {
        Serial.println("[HalEye] Failed to allocate canvas buffer!");
        return false;
    }

    // Create canvas
    _canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(_canvas, _canvasBuf, DISPLAY_WIDTH, DISPLAY_HEIGHT, LV_IMG_CF_TRUE_COLOR);
    lv_obj_center(_canvas);

    // Fill with black
    lv_canvas_fill_bg(_canvas, _colorBlack, LV_OPA_COVER);

    // Create status label below eye
    _statusLabel = lv_label_create(parent);
    lv_obj_set_style_text_color(_statusLabel, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(_statusLabel, &lv_font_montserrat_16, 0);
    lv_label_set_text(_statusLabel, "");
    lv_obj_align(_statusLabel, LV_ALIGN_BOTTOM_MID, 0, -30);

    _stateStartTime = millis();
    _lastUpdateTime = millis();
    _created = true;

    Serial.println("[HalEye] Created successfully");
    return true;
}

void HalEye::setState(EyeAnimation state) {
    if (_state != state) {
        _state = state;
        _stateStartTime = millis();
        _animPhase = 0.0f;
        Serial.printf("[HalEye] State changed to: %d\n", (int)state);
    }
}

void HalEye::setAudioLevel(float level) {
    _audioLevel = constrain(level, 0.0f, 1.0f);
}

void HalEye::setStatusText(const char* text) {
    if (_statusLabel) {
        lv_label_set_text(_statusLabel, text);
    }
}

void HalEye::update() {
    if (!_created) return;

    unsigned long now = millis();
    if (now - _lastUpdateTime < ANIM_UPDATE_MS) {
        return;  // Rate limit updates
    }
    _lastUpdateTime = now;

    // Clear canvas
    lv_canvas_fill_bg(_canvas, _colorBlack, LV_OPA_COVER);

    // Draw based on state
    draw();

    // Invalidate canvas to trigger redraw
    lv_obj_invalidate(_canvas);
}

void HalEye::draw() {
    float brightness = 1.0f;
    float coreScale = 1.0f;
    float glowIntensity = 0.3f;

    switch (_state) {
        case EyeAnimation::IDLE_PULSE:
            brightness = calcIdlePulse();
            glowIntensity = 0.2f + brightness * 0.2f;
            break;

        case EyeAnimation::LISTENING:
            brightness = calcListeningPulse();
            coreScale = 1.0f + 0.1f * brightness;
            glowIntensity = 0.4f + brightness * 0.3f;
            break;

        case EyeAnimation::THINKING:
            brightness = 0.8f + 0.2f * sin(_animPhase * 2 * PI);
            _thinkingAngle = calcThinkingRotation();
            glowIntensity = 0.5f;
            break;

        case EyeAnimation::SPEAKING:
            brightness = calcSpeakingPulse();
            coreScale = 1.0f + 0.15f * _audioLevel;
            glowIntensity = 0.3f + 0.4f * _audioLevel;
            break;

        case EyeAnimation::ERROR_FLASH:
            brightness = calcErrorFlash();
            glowIntensity = brightness * 0.5f;
            break;

        case EyeAnimation::STARTUP: {
            float progress = calcStartupProgress();
            if (progress >= 1.0f) {
                // Startup complete, switch to idle
                setState(EyeAnimation::IDLE_PULSE);
                brightness = 1.0f;
            } else {
                brightness = progress;
                coreScale = 0.5f + 0.5f * progress;
                glowIntensity = progress * 0.3f;
            }
            break;
        }

        case EyeAnimation::CAMERA_FLASH:
            // Quick bright flash then return to thinking
            brightness = 1.0f;
            coreScale = 1.2f;
            glowIntensity = 0.8f;
            break;
    }

    // Draw eye components
    drawGlow(glowIntensity);
    drawEyeRings(brightness);
    drawCore(brightness, coreScale);
}

void HalEye::drawGlow(float intensity) {
    // Draw outer glow (subtle radial gradient effect using circles)
    int glowRadius = HAL_EYE_OUTER_R + 30;
    int steps = 15;

    for (int i = steps; i > 0; i--) {
        float t = (float)i / steps;
        int r = HAL_EYE_OUTER_R + (int)(30 * t);
        uint8_t alpha = (uint8_t)(intensity * 40 * t);

        lv_color_t glowColor = lv_color_make(alpha, 0, 0);
        fillCircle(_centerX, _centerY, r, glowColor);
    }
}

void HalEye::drawEyeRings(float brightness) {
    // Outer ring
    lv_color_t outerColor = scaleColor(_colorDim, brightness * 0.6f);
    fillCircle(_centerX, _centerY, HAL_EYE_OUTER_R, outerColor);

    // Black gap
    fillCircle(_centerX, _centerY, HAL_EYE_OUTER_R - 8, _colorBlack);

    // Middle ring
    lv_color_t middleColor = scaleColor(_colorDim, brightness * 0.8f);
    fillCircle(_centerX, _centerY, HAL_EYE_MIDDLE_R, middleColor);

    // Black gap
    fillCircle(_centerX, _centerY, HAL_EYE_MIDDLE_R - 10, _colorBlack);

    // Inner ring (brighter)
    lv_color_t innerColor = scaleColor(_colorBright, brightness * 0.9f);
    fillCircle(_centerX, _centerY, HAL_EYE_INNER_R, innerColor);

    // Black center area
    fillCircle(_centerX, _centerY, HAL_EYE_INNER_R - 12, _colorBlack);
}

void HalEye::drawCore(float brightness, float scale) {
    int coreR = (int)(HAL_EYE_CORE_R * scale);

    // Core outer glow (orange/yellow)
    lv_color_t glowColor = scaleColor(_colorOrange, brightness * 0.7f);
    fillCircle(_centerX, _centerY, coreR + 10, glowColor);

    // Main core (bright red)
    lv_color_t coreColor = scaleColor(_colorBright, brightness);
    fillCircle(_centerX, _centerY, coreR, coreColor);

    // Core highlight (bright center)
    lv_color_t highlightColor = scaleColor(_colorYellow, brightness * 0.9f);
    fillCircle(_centerX, _centerY, coreR / 2, highlightColor);

    // Specular highlight (small bright spot)
    int specX = _centerX - coreR / 4;
    int specY = _centerY - coreR / 4;
    lv_color_t specColor = lv_color_white();
    fillCircle(specX, specY, 4, scaleColor(specColor, brightness * 0.5f));
}

// Animation calculation methods

float HalEye::calcIdlePulse() {
    unsigned long elapsed = millis() - _stateStartTime;
    _animPhase = (float)(elapsed % IDLE_CYCLE_MS) / IDLE_CYCLE_MS;

    // Sinusoidal breathing effect
    float pulse = 0.5f + 0.5f * sin(_animPhase * 2 * PI - PI / 2);
    return HAL_PULSE_MIN + (HAL_PULSE_MAX - HAL_PULSE_MIN) * pulse;
}

float HalEye::calcListeningPulse() {
    unsigned long elapsed = millis() - _stateStartTime;
    _animPhase = (float)(elapsed % LISTEN_CYCLE_MS) / LISTEN_CYCLE_MS;

    // Faster, more intense pulse
    float pulse = 0.5f + 0.5f * sin(_animPhase * 2 * PI);
    return 0.85f + 0.15f * pulse;
}

float HalEye::calcThinkingRotation() {
    unsigned long elapsed = millis() - _stateStartTime;
    _animPhase = (float)(elapsed % THINK_CYCLE_MS) / THINK_CYCLE_MS;

    // Smooth rotation
    return _animPhase * 360.0f;
}

float HalEye::calcSpeakingPulse() {
    // Combine base pulse with audio level
    unsigned long elapsed = millis() - _stateStartTime;
    _animPhase = (float)(elapsed % 200) / 200;  // Fast base pulse

    float basePulse = 0.5f + 0.5f * sin(_animPhase * 2 * PI);
    float audioInfluence = _audioLevel * 0.4f;

    return 0.7f + 0.15f * basePulse + audioInfluence;
}

float HalEye::calcErrorFlash() {
    unsigned long elapsed = millis() - _stateStartTime;
    _animPhase = (float)(elapsed % ERROR_FLASH_MS) / ERROR_FLASH_MS;

    // Sharp on/off flash
    return (_animPhase < 0.5f) ? 1.0f : 0.3f;
}

float HalEye::calcStartupProgress() {
    unsigned long elapsed = millis() - _stateStartTime;
    if (elapsed >= STARTUP_MS) {
        return 1.0f;
    }

    // Ease-out curve for smooth startup
    float t = (float)elapsed / STARTUP_MS;
    return 1.0f - (1.0f - t) * (1.0f - t);
}

// Helper methods

lv_color_t HalEye::scaleColor(lv_color_t color, float scale) {
    scale = constrain(scale, 0.0f, 1.0f);
    uint8_t r = (uint8_t)(lv_color_brightness(color) * scale);  // Simplified
    // Actually extract RGB and scale
    lv_color32_t c32;
    c32.full = lv_color_to32(color);
    c32.ch.red = (uint8_t)(c32.ch.red * scale);
    c32.ch.green = (uint8_t)(c32.ch.green * scale);
    c32.ch.blue = (uint8_t)(c32.ch.blue * scale);
    return lv_color_make(c32.ch.red, c32.ch.green, c32.ch.blue);
}

void HalEye::fillCircle(int16_t x, int16_t y, int16_t r, lv_color_t color) {
    if (!_canvas || r <= 0) return;

    lv_draw_rect_dsc_t rectDsc;
    lv_draw_rect_dsc_init(&rectDsc);
    rectDsc.bg_color = color;
    rectDsc.bg_opa = LV_OPA_COVER;
    rectDsc.radius = r;
    rectDsc.border_width = 0;

    lv_area_t area;
    area.x1 = x - r;
    area.y1 = y - r;
    area.x2 = x + r;
    area.y2 = y + r;

    lv_canvas_draw_rect(_canvas, area.x1, area.y1, r * 2, r * 2, &rectDsc);
}

void HalEye::drawRing(int16_t x, int16_t y, int16_t r_outer, int16_t r_inner, lv_color_t color) {
    // Draw outer circle then cut out inner
    fillCircle(x, y, r_outer, color);
    fillCircle(x, y, r_inner, _colorBlack);
}
