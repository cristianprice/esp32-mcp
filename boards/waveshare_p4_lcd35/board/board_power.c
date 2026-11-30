#include "board_api.h"
#include "bsp/esp-bsp.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POWER_BUTTON_GPIO GPIO_NUM_49
#define POWER_POLL_MS 20
#define POWER_DEBOUNCE_SAMPLES 3
#define PMIC_ADDRESS 0x34
#define PMIC_ID_REG 0x03
#define PMIC_ID 0x4a
#define PMIC_COMMON_CONFIG_REG 0x10
#define PMIC_SOFT_OFF BIT0
#define PMIC_TIMEOUT_MS 100

static const char *TAG = "board_power";
static i2c_master_dev_handle_t s_pmic;
static TaskHandle_t s_button_task;
static board_power_button_cb_t s_callback;
static void *s_user_ctx;

static esp_err_t pmic_read(uint8_t reg, uint8_t *value)
{
    return i2c_master_transmit_receive(s_pmic, &reg, 1, value, 1, PMIC_TIMEOUT_MS);
}

static void power_button_task(void *arg)
{
    bool armed = false;
    bool pressed = false;
    int last_level = gpio_get_level(POWER_BUTTON_GPIO);
    unsigned stable_samples = 0;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POWER_POLL_MS));
        int level = gpio_get_level(POWER_BUTTON_GPIO);
        if (level != last_level) {
            last_level = level;
            stable_samples = 0;
        }
        if (stable_samples < POWER_DEBOUNCE_SAMPLES) {
            if (++stable_samples < POWER_DEBOUNCE_SAMPLES) {
                continue;
            }
            /* T2 inverts PWR_ON: GPIO49 is HIGH while the button is pressed. */
            if (level) {
                pressed = armed;
            } else {
                armed = true;
                if (pressed) {
                    pressed = false;
                    /* Wait for release so this press cannot also power the PMIC back on. */
                    s_callback(s_user_ctx);
                }
            }
        }
    }
}

esp_err_t board_power_start(board_power_button_cb_t cb, void *user_ctx)
{
    ESP_RETURN_ON_FALSE(cb, ESP_ERR_INVALID_ARG, TAG, "missing button callback");
    ESP_RETURN_ON_FALSE(!s_button_task, ESP_ERR_INVALID_STATE, TAG, "already started");
    ESP_RETURN_ON_ERROR(bsp_i2c_init(), TAG, "I2C init failed");
    const i2c_device_config_t pmic_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = PMIC_ADDRESS,
        .scl_speed_hz = 100000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bsp_i2c_get_handle(), &pmic_cfg, &s_pmic),
                        TAG, "PMIC device init failed");

    uint8_t id = 0;
    esp_err_t err = pmic_read(PMIC_ID_REG, &id);
    if (err == ESP_OK && id != PMIC_ID) {
        ESP_LOGE(TAG, "unexpected PMIC ID 0x%02x (expected 0x%02x)", id, PMIC_ID);
        err = ESP_ERR_NOT_SUPPORTED;
    }
    if (err != ESP_OK) {
        goto fail;
    }
    const gpio_config_t button_cfg = {
        .pin_bit_mask = 1ULL << POWER_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&button_cfg);
    if (err != ESP_OK) {
        goto fail;
    }
    s_callback = cb;
    s_user_ctx = user_ctx;
    if (xTaskCreate(power_button_task, "power_button", 3072, NULL, 3,
                    &s_button_task) != pdPASS) {
        err = ESP_ERR_NO_MEM;
        goto fail;
    }
    ESP_LOGI(TAG, "AXP2101 ready; press and release PWR to power off");
    return ESP_OK;

fail:
    i2c_master_bus_rm_device(s_pmic);
    s_pmic = NULL;
    ESP_LOGE(TAG, "power button init failed: %s", esp_err_to_name(err));
    return err;
}

esp_err_t board_power_off(void)
{
    ESP_RETURN_ON_FALSE(s_pmic && s_button_task, ESP_ERR_INVALID_STATE, TAG, "not started");
    uint8_t config = 0;
    ESP_RETURN_ON_ERROR(pmic_read(PMIC_COMMON_CONFIG_REG, &config), TAG, "PMIC read failed");
    ESP_LOGI(TAG, "powering off; press PWR to boot again");
    int brightness = board_backlight_get();
    board_backlight_set(0);
    /* Preserve charging, rail voltages, and all unrelated PMIC configuration. */
    const uint8_t command[] = {PMIC_COMMON_CONFIG_REG, config | PMIC_SOFT_OFF};
    esp_err_t err = i2c_master_transmit(s_pmic, command, sizeof(command), PMIC_TIMEOUT_MS);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        ESP_LOGE(TAG, "PMIC accepted shutdown but the board is still powered");
        err = ESP_ERR_TIMEOUT;
    }
    board_backlight_set(brightness);
    return err;
}
