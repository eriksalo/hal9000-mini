// HAL 9000 Mini - Display Manager Implementation
// CO5300 QSPI AMOLED driver with LVGL integration

#include "display_manager.h"
#include <Arduino_GFX_Library.h>
#include <Wire.h>

// CO5300 display driver
#include <display/Arduino_CO5300.h>

// Touch driver - CST92xx series
#include <SensorLib.h>
#include "touch/TouchDrvCST92xx.h"

// Global instance
DisplayManager displayManager;

// Display driver (CO5300 via QSPI)
static Arduino_DataBus* bus = nullptr;
static Arduino_GFX* gfx = nullptr;

// Touch driver
static TouchDrvCST92xx* touch = nullptr;
static bool touchPressed = false;
static int16_t touchX = 0;
static int16_t touchY = 0;

// Buffer size - 1/10 of screen for double buffering
#define DISP_BUF_SIZE (DISPLAY_WIDTH * DISPLAY_HEIGHT / 10)

DisplayManager::DisplayManager() :
    _initialized(false),
    _brightness(200),
    _fps(0),
    _frameCount(0),
    _lastFPSTime(0),
    _disp(nullptr),
    _touchIndev(nullptr),
    _screen(nullptr),
    _buf1(nullptr),
    _buf2(nullptr)
{
}

DisplayManager::~DisplayManager() {
    if (_buf1) heap_caps_free(_buf1);
    if (_buf2) heap_caps_free(_buf2);
    if (gfx) delete gfx;
    if (bus) delete bus;
    if (touch) delete touch;
}

bool DisplayManager::begin() {
    Serial.println("[Display] Initializing...");

    if (!initDisplay()) {
        Serial.println("[Display] Failed to init display!");
        return false;
    }

    if (!initTouch()) {
        Serial.println("[Display] Warning: Touch init failed, continuing without touch");
    }

    if (!initLVGL()) {
        Serial.println("[Display] Failed to init LVGL!");
        return false;
    }

    _initialized = true;
    _lastFPSTime = millis();
    Serial.println("[Display] Initialized successfully");
    return true;
}

bool DisplayManager::initDisplay() {
    // Create QSPI bus for AMOLED
    // CO5300 uses QSPI interface
    bus = new Arduino_ESP32QSPI(
        DISPLAY_QSPI_CS,    // CS
        DISPLAY_QSPI_CLK,   // SCK
        DISPLAY_QSPI_D0,    // D0
        DISPLAY_QSPI_D1,    // D1
        DISPLAY_QSPI_D2,    // D2
        DISPLAY_QSPI_D3     // D3
    );

    // Create CO5300 AMOLED display driver
    // CO5300 supports up to 480x480, Waveshare display is 466x466
    // The display requires column/row offsets to center the 466x466 content in the 480x480 frame buffer
    // Offset calculation: (480 - 466) / 2 = 7 pixels offset on each side
    gfx = new Arduino_CO5300(
        bus,
        DISPLAY_RST,        // RST pin
        0,                  // Rotation (0, 1, 2, or 3)
        false,              // IPS mode (false for AMOLED)
        DISPLAY_WIDTH,      // Width: 466
        DISPLAY_HEIGHT,     // Height: 466
        7,                  // Column offset 1
        7,                  // Row offset 1
        7,                  // Column offset 2
        7                   // Row offset 2
    );

    if (!gfx->begin()) {
        Serial.println("[Display] GFX begin failed!");
        return false;
    }

    // Clear to black
    gfx->fillScreen(BLACK);

    // Set initial brightness
    setBrightness(_brightness);

    Serial.printf("[Display] Display initialized: %dx%d\n", DISPLAY_WIDTH, DISPLAY_HEIGHT);
    return true;
}

bool DisplayManager::initTouch() {
    // Initialize I2C for touch (shared with PMU)
    Wire.begin(TOUCH_I2C_SDA, TOUCH_I2C_SCL);
    Wire.setClock(400000);  // 400kHz I2C

    // Create touch driver
    touch = new TouchDrvCST92xx();

    // Configure touch
    touch->setPins(TOUCH_RST, TOUCH_INT);

    if (!touch->begin(Wire, TOUCH_I2C_ADDR, TOUCH_I2C_SDA, TOUCH_I2C_SCL)) {
        Serial.println("[Display] Touch sensor not found!");
        delete touch;
        touch = nullptr;
        return false;
    }

    Serial.printf("[Display] Touch initialized: CST92xx\n");
    return true;
}

bool DisplayManager::initLVGL() {
    // Initialize LVGL
    lv_init();

    // Allocate display buffers in PSRAM for better performance
    _buf1 = (lv_color_t*)heap_caps_malloc(DISP_BUF_SIZE * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
    _buf2 = (lv_color_t*)heap_caps_malloc(DISP_BUF_SIZE * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);

    if (!_buf1 || !_buf2) {
        Serial.println("[Display] Failed to allocate LVGL buffers in PSRAM!");
        // Try internal RAM
        if (_buf1) heap_caps_free(_buf1);
        if (_buf2) heap_caps_free(_buf2);
        _buf1 = (lv_color_t*)heap_caps_malloc(DISP_BUF_SIZE * sizeof(lv_color_t), MALLOC_CAP_INTERNAL);
        _buf2 = nullptr;  // Single buffer if limited memory
        if (!_buf1) {
            Serial.println("[Display] Failed to allocate LVGL buffer!");
            return false;
        }
        Serial.println("[Display] Using single buffer in internal RAM");
    }

    // Initialize draw buffer
    lv_disp_draw_buf_init(&_drawBuf, _buf1, _buf2, DISP_BUF_SIZE);

    // Initialize display driver
    lv_disp_drv_init(&_dispDrv);
    _dispDrv.hor_res = DISPLAY_WIDTH;
    _dispDrv.ver_res = DISPLAY_HEIGHT;
    _dispDrv.flush_cb = flushCallback;
    _dispDrv.draw_buf = &_drawBuf;
    _dispDrv.user_data = this;

    // Register display
    _disp = lv_disp_drv_register(&_dispDrv);
    if (!_disp) {
        Serial.println("[Display] Failed to register LVGL display!");
        return false;
    }

    // Initialize touch input device
    if (touch) {
        lv_indev_drv_init(&_touchDrv);
        _touchDrv.type = LV_INDEV_TYPE_POINTER;
        _touchDrv.read_cb = touchReadCallback;
        _touchDrv.user_data = this;
        _touchIndev = lv_indev_drv_register(&_touchDrv);
    }

    // Create main screen with black background
    _screen = lv_scr_act();
    lv_obj_set_style_bg_color(_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(_screen, LV_OPA_COVER, 0);

    Serial.println("[Display] LVGL initialized");
    return true;
}

void DisplayManager::flushCallback(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* color_p) {
    if (!gfx) {
        lv_disp_flush_ready(drv);
        return;
    }

    int32_t w = area->x2 - area->x1 + 1;
    int32_t h = area->y2 - area->y1 + 1;

    // Draw to display
    gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t*)color_p, w, h);

    // Tell LVGL flushing is done
    lv_disp_flush_ready(drv);
}

void DisplayManager::touchReadCallback(lv_indev_drv_t* drv, lv_indev_data_t* data) {
    if (!touch) {
        data->state = LV_INDEV_STATE_REL;
        return;
    }

    // Read touch data
    uint8_t touchCount = touch->getPoint(&touchX, &touchY, 1);

    if (touchCount > 0) {
        data->state = LV_INDEV_STATE_PR;
        data->point.x = touchX;
        data->point.y = touchY;
        touchPressed = true;
    } else {
        data->state = LV_INDEV_STATE_REL;
        touchPressed = false;
    }
}

void DisplayManager::update() {
    if (!_initialized) return;

    // Run LVGL task handler
    lv_timer_handler();

    // Calculate FPS
    _frameCount++;
    calcFPS();
}

void DisplayManager::calcFPS() {
    unsigned long now = millis();
    if (now - _lastFPSTime >= 1000) {
        _fps = _frameCount;
        _frameCount = 0;
        _lastFPSTime = now;
    }
}

void DisplayManager::setBrightness(uint8_t brightness) {
    _brightness = brightness;
    // CO5300 has built-in brightness control
    if (gfx) {
        // Cast to Arduino_CO5300 to access brightness method
        Arduino_CO5300* co5300 = static_cast<Arduino_CO5300*>(gfx);
        co5300->setBrightness(brightness);
        Serial.printf("[Display] Brightness set to %d\n", brightness);
    }
}

void DisplayManager::sleep() {
    if (gfx) {
        gfx->displayOff();
        Serial.println("[Display] Sleep");
    }
}

void DisplayManager::wake() {
    if (gfx) {
        gfx->displayOn();
        Serial.println("[Display] Wake");
    }
}
