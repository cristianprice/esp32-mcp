/**
 * @file board_api.h
 * @brief Board hardware abstraction layer (HAL) shared by every board port.
 *
 * The application and all feature components (UI, MCP tools, ...) talk to the
 * hardware only through this interface, never through a vendor BSP directly.
 * That keeps the firmware portable across boards, chips (ESP32-P4, ESP32-S3),
 * and display resolutions.
 *
 * Exactly one implementation is linked per build. It lives in
 * boards/<MCP_BOARD>/board/ and is selected by the PlatformIO environment
 * through -DMCP_BOARD=<board> (see platformio.ini and the top-level
 * CMakeLists.txt).
 *
 * Threading: LVGL is not thread-safe. The board port owns the LVGL task, and
 * any other task that touches LVGL objects must hold the display lock
 * (board_display_lock() / board_display_unlock()). The lock is recursive, so
 * code already running inside the LVGL task (e.g. event callbacks) may take it
 * again without deadlocking.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Static description of what the current board can do.
 *
 * Used to size the UI for the panel resolution and to hide features (e.g. MCP
 * camera tools) that the board does not provide.
 */
typedef struct {
    const char *name;    /**< Board identifier, matches MCP_BOARD (e.g. "waveshare_p4_lcd35"). */
    uint16_t width;      /**< Native panel width in pixels (before rotation). */
    uint16_t height;     /**< Native panel height in pixels (before rotation). */
    bool has_touch;      /**< A touch controller is registered as an LVGL input device. */
    bool has_camera;     /**< Camera capture is implemented by this port. */
    bool has_backlight;  /**< board_backlight_set() controls a real backlight. */
} board_caps_t;

/**
 * @brief Returns the capabilities of the linked board.
 *
 * Safe to call at any time, including before board_display_start().
 * The returned pointer refers to static storage and is never NULL.
 */
const board_caps_t *board_get_caps(void);

/**
 * @brief Brings up the display, touch input, and the LVGL handler task.
 *
 * On success LVGL is initialized and the default display is registered, so
 * callers may immediately create objects (while holding the display lock).
 * The backlight is left as the port configures it; call board_backlight_set()
 * once the first screen has been drawn to avoid showing garbage.
 *
 * @return ESP_OK on success, an error code otherwise.
 */
esp_err_t board_display_start(void);

/** Pass to board_display_lock() to wait for the lock without a timeout. */
#define BOARD_LOCK_FOREVER UINT32_MAX

/**
 * @brief Acquires the recursive LVGL lock.
 *
 * Every LVGL call made outside the LVGL task must be wrapped in
 * board_display_lock() / board_display_unlock().
 *
 * @param timeout_ms 0 tries once without waiting; BOARD_LOCK_FOREVER blocks
 *                   until the lock is available; any other value is a timeout
 *                   in milliseconds.
 * @return true if the lock was acquired (and must later be released).
 */
bool board_display_lock(uint32_t timeout_ms);

/** @brief Releases a lock acquired with board_display_lock(). */
void board_display_unlock(void);

/**
 * @brief Sets the backlight brightness.
 *
 * @param percent 0 (off) to 100 (full brightness).
 * @return ESP_OK, or an error if the board has no controllable backlight.
 */
esp_err_t board_backlight_set(int percent);

/** Current configured backlight percentage. */
int board_backlight_get(void);

/** Sets panel and LVGL rotation together (0/90/180/270). Display lock must be held. */
esp_err_t board_display_set_rotation(unsigned degrees);

/** Runs in a board task, after a debounced PWR press and release (not in an ISR). */
typedef void (*board_power_button_cb_t)(void *user_ctx);

/**
 * @brief Initializes power management and starts monitoring the PWR button.
 *
 * Call once after board_display_start(). A button held during startup is
 * ignored until released. Returns ESP_ERR_NOT_SUPPORTED on unsupported boards.
 */
esp_err_t board_power_start(board_power_button_cb_t cb, void *user_ctx);

/**
 * @brief Asks the PMIC to turn the board off; the PWR button boots it again.
 *
 * Does not return on success. On failure returns an error with the backlight
 * restored. Call from a task, without holding the display lock.
 * This is a cold power-off, not ESP deep sleep; RAM/UI state is lost.
 */
esp_err_t board_power_off(void);

/** One camera frame: RGB565 little-endian pixels, valid until board_camera_release(). */
typedef struct {
    const uint8_t *data;
    uint16_t width;
    uint16_t height;
    uint32_t stride; /**< Bytes per row. */
} board_camera_frame_t;

/** Camera state reported by board_camera_status(). */
typedef struct {
    bool ready;          /**< Sensor detected and the capture pipeline initialized. */
    bool streaming;      /**< Sensor currently streaming (stops after an idle timeout). */
    const char *sensor;  /**< Sensor name, e.g. "OV5647", or NULL. */
    const char *format;  /**< Frame format delivered to callers ("rgb565"). */
    uint16_t width;      /**< Native frame width. */
    uint16_t height;     /**< Native frame height. */
    const char *error;   /**< Last initialization error, or NULL. */
} board_camera_status_t;

/**
 * @brief Captures a fresh frame (initializing and starting the sensor on demand).
 *
 * The caller owns the frame until board_camera_release(); keep that short.
 * Returns ESP_ERR_INVALID_STATE if another capture is in progress and
 * ESP_ERR_NOT_SUPPORTED on boards without a camera. Do not hold the display lock.
 */
esp_err_t board_camera_capture(board_camera_frame_t *frame, uint32_t timeout_ms);

/** @brief Returns the frame obtained from board_camera_capture() to the driver. */
void board_camera_release(void);

/** @brief Fills @p status; initializes the camera if @p probe is true. */
esp_err_t board_camera_status(board_camera_status_t *status, bool probe);

#ifdef __cplusplus
}
#endif
