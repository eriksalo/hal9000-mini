// HAL 9000 Mini - Touch Manager Header
// Handles touch input for touch-to-talk and gestures

#ifndef TOUCH_MANAGER_H
#define TOUCH_MANAGER_H

#include <Arduino.h>
#include "config.h"
#include "hal_states.h"

// Touch gesture types
enum class TouchGesture {
    NONE,
    TAP,            // Quick tap (touch-to-talk)
    LONG_PRESS,     // Hold for 1+ second
    DOUBLE_TAP,     // Two quick taps
    SWIPE_UP,       // Volume up / next
    SWIPE_DOWN,     // Volume down / prev
    SWIPE_LEFT,     // Cancel
    SWIPE_RIGHT     // Settings (future)
};

// Touch event callback type
typedef void (*TouchCallback)(TouchGesture gesture, int16_t x, int16_t y);

class TouchManager {
public:
    TouchManager();

    // Initialize touch handling
    bool begin();

    // Update - call in loop
    void update();

    // Register callback for touch events
    void setCallback(TouchCallback callback);

    // Get current touch state
    bool isTouching() { return _touching; }
    int16_t getX() { return _touchX; }
    int16_t getY() { return _touchY; }

    // Check if touch is on the eye (center of screen)
    bool isTouchOnEye();

    // Get last detected gesture
    TouchGesture getLastGesture() { return _lastGesture; }

    // Timing settings
    void setLongPressMs(uint32_t ms) { _longPressMs = ms; }
    void setDoubleTapMs(uint32_t ms) { _doubleTapMs = ms; }

private:
    // Gesture detection
    void detectGesture();
    TouchGesture detectSwipe();
    void resetGestureState();

    // State
    bool _initialized;
    bool _touching;
    bool _wasTouching;
    int16_t _touchX;
    int16_t _touchY;
    int16_t _startX;
    int16_t _startY;

    // Timing
    unsigned long _touchStartTime;
    unsigned long _lastTapTime;
    uint32_t _longPressMs;
    uint32_t _doubleTapMs;

    // Gesture state
    TouchGesture _lastGesture;
    bool _longPressTriggered;

    // Callback
    TouchCallback _callback;

    // Constants
    static const int SWIPE_THRESHOLD = 50;  // Min pixels for swipe
    static const int EYE_TOUCH_RADIUS = HAL_EYE_OUTER_R + 20;  // Touch area for eye
};

// Global instance
extern TouchManager touchManager;

#endif // TOUCH_MANAGER_H
