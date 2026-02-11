#include "gpio_control.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "esp_system.h"

#include "config.h"

#define BOOT_BUTTON_GPIO 9
#define RESET_HOLD_TIME_MS 10000

extern config_t g_config;

static const char *TAG = "GPIO_CONTROL";
static TaskHandle_t factory_reset_task_handle = NULL;

static void factory_reset_task(void *pvParameters) {
    int hold_time = 0;
    while (1) {
        // Boot button is active LOW
        if (gpio_get_level(BOOT_BUTTON_GPIO) == 0) {
            hold_time += 100;
            if (hold_time >= RESET_HOLD_TIME_MS) {
                ESP_LOGW(TAG, "!!! FACTORY RESET TRIGGERED !!!");
                ESP_LOGW(TAG, "Erasing NVS and restarting...");
                nvs_flash_erase();
                esp_restart();
            }
            if (hold_time % 1000 == 0) {
                ESP_LOGI(TAG, "Reset button held for %d seconds...", hold_time / 1000);
            }
        } else {
            hold_time = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t gpio_control_init(void) {
  // Configure TX pin (output)
  gpio_config_t io_conf = {
      .pin_bit_mask = (1ULL << g_config.gpio_tx_pin),
      .mode = GPIO_MODE_OUTPUT,
      .pull_up_en = GPIO_PULLUP_DISABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type = GPIO_INTR_DISABLE,
  };

  esp_err_t ret = gpio_config(&io_conf);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to configure GPIO %ld: %s", g_config.gpio_tx_pin,
             esp_err_to_name(ret));
    return ret;
  }

  // Configure Boot Button (GPIO 9) as input with pull-up
  gpio_config_t btn_conf = {
      .pin_bit_mask = (1ULL << BOOT_BUTTON_GPIO),
      .mode = GPIO_MODE_INPUT,
      .pull_up_en = GPIO_PULLUP_ENABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type = GPIO_INTR_DISABLE,
  };
  gpio_config(&btn_conf);

  // Set initial state to LOW
  gpio_set_level(g_config.gpio_tx_pin, 0);

  // Start Factory Reset monitoring task
  BaseType_t task_ret = xTaskCreate(factory_reset_task, "factory_reset_task", 2048, NULL, 10, &factory_reset_task_handle);
  if (task_ret != pdPASS) {
    ESP_LOGE(TAG, "Failed to create factory reset task");
    return ESP_FAIL;
  }

  ESP_LOGI(TAG, "GPIO control initialized - TX pin: %ld, Reset pin: %d", g_config.gpio_tx_pin, BOOT_BUTTON_GPIO);
  return ESP_OK;
}

void gpio_send_pulse(uint32_t duration_ms) {
  gpio_set_level(g_config.gpio_tx_pin, 1);
  vTaskDelay(pdMS_TO_TICKS(duration_ms));
  gpio_set_level(g_config.gpio_tx_pin, 0);
}

void gpio_set_output(bool state) {
  gpio_set_level(g_config.gpio_tx_pin, state ? 1 : 0);
}
