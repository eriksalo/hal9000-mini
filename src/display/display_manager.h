// HAL 9000 Mini - Display Manager Header
// Handles LVGL initialization and display driver for CO5300 QSPI AMOLED

#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include <Arduino.h>
#include <lvgl.h>
#include "config.h"
#include "hal_states.h"

// Forward declaration
class HalEye;

class DisplayManager {
public:
    DisplayManager();
    ~DisplayManager();

    // Initialization
    bool begin();

    // LVGL task handler - call in loop
    void update();

    // Get LVGL display object
    lv_disp_t* getDisplay() { return _disp; }

    // Screen access
    lv_obj_t* getScreen() { return _screen; }

    // Brightness control (0-255)
    void setBrightness(uint8_t brightness);
    uint8_t getBrightness() { return _brightness; }

    // Display power
    void sleep();
    void wake();

    // Status
    bool isReady() { return _initialized; }
    uint32_t getFPS() { return _fps; }

private:
    // LVGL display driver callbacks
    static void flushCallback(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* color_p);
    static void touchReadCallback(lv_indev_drv_t* drv, lv_indev_data_t* data);

    // Internal methods
    bool initDisplay();
    bool initLVGL();
    bool initTouch();
    void calcFPS();

    // State
    bool _initialized;
    uint8_t _brightness;
    uint32_t _fps;
    uint32_t _frameCount;
    unsigned long _lastFPSTime;

    // LVGL objects
    lv_disp_t* _disp;
    lv_disp_drv_t _dispDrv;
    lv_disp_draw_buf_t _drawBuf;
    lv_indev_t* _touchIndev;
    lv_indev_drv_t _touchDrv;
    lv_obj_t* _screen;

    // Display buffer - allocated in PSRAM
    lv_color_t* _buf1;
    lv_color_t* _buf2;
};

// Global instance
extern DisplayManager displayManager;

#endif // DISPLAY_MANAGER_H
