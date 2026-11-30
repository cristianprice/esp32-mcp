"""Host-side power driver checks: python -m unittest discover -s test."""

import pathlib
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / "boards/waveshare_p4_lcd35/board/board_power.c"

STUBS = r"""
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 1
#define ESP_ERR_INVALID_STATE 2
#define ESP_ERR_NOT_SUPPORTED 3
#define ESP_ERR_NO_MEM 4
#define ESP_ERR_TIMEOUT 5
#define BIT0 1
#define GPIO_NUM_49 49
#define GPIO_MODE_INPUT 1
#define GPIO_PULLUP_DISABLE 0
#define GPIO_PULLDOWN_DISABLE 0
#define GPIO_INTR_DISABLE 0
#define I2C_ADDR_BIT_LEN_7 7
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_RETURN_ON_FALSE(test, err, ...) do { if (!(test)) return err; } while (0)
#define ESP_RETURN_ON_ERROR(expr, ...) do { int e = (expr); if (e) return e; } while (0)
typedef int esp_err_t;
typedef void *i2c_master_dev_handle_t;
typedef void *TaskHandle_t;
typedef void (*board_power_button_cb_t)(void *);
typedef struct {
    int dev_addr_length, device_address, scl_speed_hz;
} i2c_device_config_t;
typedef struct {
    uint64_t pin_bit_mask;
    int mode, pull_up_en, pull_down_en, intr_type;
} gpio_config_t;
int bsp_i2c_init(void);
void *bsp_i2c_get_handle(void);
int i2c_master_bus_add_device(void *, const i2c_device_config_t *, void **);
int i2c_master_bus_rm_device(void *);
int i2c_master_transmit_receive(void *, const uint8_t *, size_t, uint8_t *, size_t, int);
int i2c_master_transmit(void *, const uint8_t *, size_t, int);
int gpio_config(const gpio_config_t *);
int gpio_get_level(int);
void vTaskDelay(int);
int xTaskCreate(void (*)(void *), const char *, int, void *, int, void **);
int board_backlight_set(int);
int board_backlight_get(void);
"""

HARNESS = r"""
#include "stubs.h"
#include <assert.h>
#include <setjmp.h>
#include <string.h>

static int level, callbacks;
static int read_error, write_error, removed, brightness = 100;
static uint8_t chip_id = 0x4a, pmic_config = 0xa4, written[2];
static const int *levels;
static size_t level_count, level_index;
static jmp_buf samples_end;

int bsp_i2c_init(void) { return ESP_OK; }
void *bsp_i2c_get_handle(void) { return (void *)1; }
int i2c_master_bus_add_device(void *bus, const i2c_device_config_t *cfg, void **dev)
{
    assert(cfg->device_address == 0x34);
    *dev = (void *)1;
    return ESP_OK;
}
int i2c_master_bus_rm_device(void *dev) { ++removed; return ESP_OK; }
int i2c_master_transmit_receive(void *dev, const uint8_t *reg, size_t n,
                               uint8_t *out, size_t m, int timeout)
{
    assert(n == 1 && m == 1);
    assert(*reg == 0x03 || *reg == 0x10);
    *out = *reg == 0x03 ? chip_id : pmic_config;
    return read_error;
}
int i2c_master_transmit(void *dev, const uint8_t *data, size_t n, int timeout)
{
    assert(n == 2);
    memcpy(written, data, n);
    return write_error;
}
int gpio_config(const gpio_config_t *cfg)
{
    assert(cfg->pin_bit_mask == (1ULL << 49));
    assert(cfg->mode == GPIO_MODE_INPUT);
    return ESP_OK;
}
int gpio_get_level(int pin) { assert(pin == 49); return level; }
void vTaskDelay(int ms)
{
    if (!levels) return;
    if (level_index == level_count) longjmp(samples_end, 1);
    level = levels[level_index++];
}
int xTaskCreate(void (*task)(void *), const char *name, int stack, void *arg,
                int priority, void **handle)
{
    *handle = (void *)1;
    return pdPASS;
}
int board_backlight_set(int value) { brightness = value; return ESP_OK; }
int board_backlight_get(void) { return brightness; }

#include "board_power.c"

static void on_press(void *ctx) { assert(ctx == &callbacks); ++callbacks; }

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (!strcmp(argv[1], "button")) {
        /* Boot held; bounce; two clean presses; callback only after release. */
        const int samples[] = {
            1,1,1,1, 0,0,0,0,
            1,0,1,0, 1,1,1,1, 0,1,0, 0,0,0,
            1,1,1,1, 0,0,0,0
        };
        level = 1;
        levels = samples;
        level_count = sizeof(samples) / sizeof(samples[0]);
        s_callback = on_press;
        s_user_ctx = &callbacks;
        if (!setjmp(samples_end)) power_button_task(NULL);
        assert(callbacks == 2);
    } else if (!strcmp(argv[1], "shutdown")) {
        assert(board_power_off() == ESP_ERR_INVALID_STATE);
        assert(board_power_start(on_press, &callbacks) == ESP_OK);
        assert(board_power_start(on_press, &callbacks) == ESP_ERR_INVALID_STATE);
        read_error = ESP_ERR_TIMEOUT;
        assert(board_power_off() == ESP_ERR_TIMEOUT);
        assert(brightness == 100 && written[0] == 0);
        read_error = 0;
        brightness = 37;
        write_error = ESP_ERR_TIMEOUT;
        assert(board_power_off() == ESP_ERR_TIMEOUT);
        assert(brightness == 37);
        write_error = 0;
        assert(board_power_off() == ESP_ERR_TIMEOUT); /* Simulated power stays on. */
        assert(written[0] == 0x10 && written[1] == 0xa5);
        assert(brightness == 37);
    } else if (!strcmp(argv[1], "init_failure")) {
        chip_id = 0;
        assert(board_power_start(on_press, &callbacks) == ESP_ERR_NOT_SUPPORTED);
        assert(removed == 1 && !s_pmic && !s_button_task);
        chip_id = 0x4a;
        assert(board_power_start(on_press, &callbacks) == ESP_OK);
    } else {
        assert(0);
    }
    return 0;
}
"""


class BoardPowerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        directory = pathlib.Path(cls.temp.name)
        (directory / "stubs.h").write_text(STUBS)
        for header in (
            "board_api.h", "bsp/esp-bsp.h", "driver/gpio.h",
            "driver/i2c_master.h", "esp_check.h", "esp_log.h",
            "freertos/FreeRTOS.h", "freertos/task.h",
        ):
            path = directory / header
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('#include "stubs.h"\n')
        (directory / "harness.c").write_text(HARNESS)
        cls.binary = directory / "power_test"
        subprocess.run(
            ["cc", "-std=c11", "-I", str(directory), "-I", str(SOURCE.parent),
             str(directory / "harness.c"), "-o", str(cls.binary)],
            check=True, capture_output=True, text=True,
        )

    def test_debounce_boot_hold_and_repeated_presses(self):
        subprocess.run([self.binary, "button"], check=True)

    def test_shutdown_preserves_config_and_recovers_on_failure(self):
        subprocess.run([self.binary, "shutdown"], check=True)

    def test_wrong_pmic_is_rejected_and_initialization_can_retry(self):
        subprocess.run([self.binary, "init_failure"], check=True)


if __name__ == "__main__":
    unittest.main()
