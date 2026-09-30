// HAL 9000 Mini - Touch Manager Implementation
// Touch-to-talk and gesture recognition

#include "touch_manager.h"
#include <lvgl.h>
#include <cmath>

// Global instance
TouchManager touchManager;

TouchManager::TouchManager() :
    _initialized(false),
    _touching(false),
    _wasTouching(false),
    _touchX(0),
    _touchY(0),
    _startX(0),
    _startY(0),
    _touchStartTime(0),
    _lastTapTime(0),
    _longPressMs(800),
    _doubleTapMs(300),
    _lastGesture(TouchGesture::NONE),
    _longPressTriggered(false),
    _callback(nullptr)
{
}

bool TouchManager::begin() {
    // Touch is initialized by DisplayManager/LVGL
    // This manager just handles gesture detection
    _initialized = true;
    Serial.println("[Touch] Manager initialized");
    return true;
}

void TouchManager::setCallback(TouchCallback callback) {
    _callback = callback;
}

void TouchManager::update() {
    if (!_initialized) return;

    // Get touch state from LVGL indev
    lv_indev_t* indev = lv_indev_get_next(nullptr);
    while (indev) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            lv_point_t point;
            lv_indev_get_point(indev, &point);

            _wasTouching = _touching;

            // Check if we have a valid touch point (non-zero indicates touch)
            // LVGL updates the point when touched
            bool hasTouch = (point.x != 0 || point.y != 0);

            // Check for touch based on point validity
            // In LVGL 8.4, we track touch ourselves via display callback
            // For now, simple approach - check if point is at valid touch position
            _touching = (point.x > 0 && point.y > 0 &&
                        point.x < DISPLAY_WIDTH && point.y < DISPLAY_HEIGHT);

            if (_touching) {
                _touchX = point.x;
                _touchY = point.y;
            }
            break;
        }
        indev = lv_indev_get_next(indev);
    }

    // Detect gestures
    detectGesture();
}

void TouchManager::detectGesture() {
    unsigned long now = millis();

    // Touch just started
    if (_touching && !_wasTouching) {
        _startX = _touchX;
        _startY = _touchY;
        _touchStartTime = now;
        _longPressTriggered = false;
        _lastGesture = TouchGesture::NONE;
    }

    // Currently touching - check for long press
    if (_touching && !_longPressTriggered) {
        if (now - _touchStartTime >= _longPressMs) {
            _lastGesture = TouchGesture::LONG_PRESS;
            _longPressTriggered = true;
            if (_callback) {
                _callback(_lastGesture, _touchX, _touchY);
            }
            Serial.println("[Touch] Long press detected");
        }
    }

    // Touch just ended
    if (!_touching && _wasTouching) {
        if (!_longPressTriggered) {
            // Check for swipe
            TouchGesture swipe = detectSwipe();
            if (swipe != TouchGesture::NONE) {
                _lastGesture = swipe;
                if (_callback) {
                    _callback(_lastGesture, _touchX, _touchY);
                }
                Serial.printf("[Touch] Swipe detected: %d\n", (int)swipe);
            } else {
                // It's a tap - check for double tap
                if (now - _lastTapTime < _doubleTapMs) {
                    _lastGesture = TouchGesture::DOUBLE_TAP;
                    _lastTapTime = 0;  // Reset to prevent triple-tap
                    if (_callback) {
                        _callback(_lastGesture, _touchX, _touchY);
                    }
                    Serial.println("[Touch] Double tap detected");
                } else {
                    _lastGesture = TouchGesture::TAP;
                    _lastTapTime = now;
                    if (_callback) {
                        _callback(_lastGesture, _touchX, _touchY);
                    }
                    Serial.println("[Touch] Tap detected");
                }
            }
        }
        resetGestureState();
    }
}

TouchGesture TouchManager::detectSwipe() {
    int16_t dx = _touchX - _startX;
    int16_t dy = _touchY - _startY;

    // Check if movement exceeds threshold
    if (abs(dx) < SWIPE_THRESHOLD && abs(dy) < SWIPE_THRESHOLD) {
        return TouchGesture::NONE;
    }

    // Determine swipe direction (dominant axis)
    if (abs(dx) > abs(dy)) {
        // Horizontal swipe
        return (dx > 0) ? TouchGesture::SWIPE_RIGHT : TouchGesture::SWIPE_LEFT;
    } else {
        // Vertical swipe
        return (dy > 0) ? TouchGesture::SWIPE_DOWN : TouchGesture::SWIPE_UP;
    }
}

bool TouchManager::isTouchOnEye() {
    // Calculate distance from center
    int16_t centerX = DISPLAY_WIDTH / 2;
    int16_t centerY = DISPLAY_HEIGHT / 2;

    float dx = _touchX - centerX;
    float dy = _touchY - centerY;
    float distance = sqrt(dx * dx + dy * dy);

    return distance <= EYE_TOUCH_RADIUS;
}

void TouchManager::resetGestureState() {
    _longPressTriggered = false;
}
