#include "gpio_control.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"


#include "config.h"
#include "esp_log.h"


extern config_t g_config;

static const char *TAG = "GPIO_CONTROL";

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

  // Set initial state to LOW
  gpio_set_level(g_config.gpio_tx_pin, 0);

  ESP_LOGI(TAG, "GPIO control initialized - TX pin: %ld", g_config.gpio_tx_pin);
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
