#include "config.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/semphr.h"
#include <string.h>

// Try to include wifi_credentials.h, otherwise use defaults
#if __has_include("wifi_credentials.h")
#include "wifi_credentials.h"
#else
#define WIFI_SSID_DEFAULT "YourSSID"
#define WIFI_PASSWORD_DEFAULT "YourPassword"
#endif

static const char *TAG = "CONFIG";
static const char *NVS_NAMESPACE = "pin_config";
static SemaphoreHandle_t config_mutex = NULL;

void config_lock(void) {
    if (config_mutex != NULL) {
        xSemaphoreTake(config_mutex, portMAX_DELAY);
    }
}

void config_unlock(void) {
    if (config_mutex != NULL) {
        xSemaphoreGive(config_mutex);
    }
}

void config_get_default(config_t *config) {
  config->start_pin = 0;
  config->end_pin = 9999;
  config->init_delay_ms = 1000;
  config->digit_delay_ms = 3000;
  config->pulse_duration_ms = 500;
  config->pulse_gap_ms = 500;
  config->long_pulse_ms = 1000;
  config->pin_attempt_delay_ms = 15000; // 15 seconds between PIN attempts
  config->gpio_tx_pin = 21;
  config->gpio_rx_pin = 20;
  config->meter_type = METER_TYPE_UNIDIRECTIONAL;
  // Use strncpy with explicit null-termination for safety
  strncpy(config->wifi_ssid, WIFI_SSID_DEFAULT, sizeof(config->wifi_ssid) - 1);
  config->wifi_ssid[sizeof(config->wifi_ssid) - 1] = '\0';
  strncpy(config->wifi_password, WIFI_PASSWORD_DEFAULT, sizeof(config->wifi_password) - 1);
  config->wifi_password[sizeof(config->wifi_password) - 1] = '\0';
}

esp_err_t config_init(void) {
  // Create config mutex for thread-safe access
  config_mutex = xSemaphoreCreateMutex();
  if (config_mutex == NULL) {
    ESP_LOGE(TAG, "Failed to create config mutex");
    return ESP_ERR_NO_MEM;
  }

  esp_err_t ret = nvs_flash_init();
  if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
      ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_LOGW(TAG, "NVS partition was truncated, erasing...");
    ESP_ERROR_CHECK(nvs_flash_erase());
    ret = nvs_flash_init();
  }

  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to initialize NVS: %s", esp_err_to_name(ret));
    return ret;
  }

  ESP_LOGI(TAG, "NVS initialized successfully");
  return ESP_OK;
}

esp_err_t config_load(config_t *config) {
  nvs_handle_t nvs_handle;
  esp_err_t ret;

  // Always start with defaults
  config_get_default(config);

  ret = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs_handle);
  if (ret != ESP_OK) {
    ESP_LOGW(TAG, "Failed to open NVS for reading, using defaults: %s",
             esp_err_to_name(ret));
    return ret;
  }

  // Try to load configuration values (keep defaults if not found)
  size_t required_size;

  nvs_get_u16(nvs_handle, "start_pin", &config->start_pin);
  nvs_get_u16(nvs_handle, "end_pin", &config->end_pin);
  nvs_get_u32(nvs_handle, "init_delay", &config->init_delay_ms);
  nvs_get_u32(nvs_handle, "digit_delay", &config->digit_delay_ms);
  nvs_get_u32(nvs_handle, "pulse_dur", &config->pulse_duration_ms);
  nvs_get_u32(nvs_handle, "pulse_gap", &config->pulse_gap_ms);
  nvs_get_u32(nvs_handle, "long_pulse", &config->long_pulse_ms);
  nvs_get_u32(nvs_handle, "pin_delay", &config->pin_attempt_delay_ms);
  nvs_get_i32(nvs_handle, "gpio_tx", &config->gpio_tx_pin);
  nvs_get_i32(nvs_handle, "gpio_rx", &config->gpio_rx_pin);

  uint8_t meter_type = 0;
  if (nvs_get_u8(nvs_handle, "meter_type", &meter_type) == ESP_OK) {
    config->meter_type = (meter_type_t)meter_type;
  }

  required_size = sizeof(config->wifi_ssid);
  ret = nvs_get_str(nvs_handle, "wifi_ssid", config->wifi_ssid, &required_size);
  if (ret != ESP_OK) {
    ESP_LOGW(TAG, "WiFi SSID not in NVS, using default: %s", config->wifi_ssid);
  }

  required_size = sizeof(config->wifi_password);
  ret = nvs_get_str(nvs_handle, "wifi_pass", config->wifi_password,
                    &required_size);
  if (ret != ESP_OK) {
    ESP_LOGW(TAG, "WiFi password not in NVS, using default");
  }

  nvs_close(nvs_handle);

  ESP_LOGI(TAG, "Configuration loaded (SSID: %s)", config->wifi_ssid);
  return ESP_OK;
}

esp_err_t config_save(const config_t *config) {
  nvs_handle_t nvs_handle;
  esp_err_t ret;

  ret = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs_handle);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to open NVS for writing: %s", esp_err_to_name(ret));
    return ret;
  }

  // Save configuration values
  nvs_set_u16(nvs_handle, "start_pin", config->start_pin);
  nvs_set_u16(nvs_handle, "end_pin", config->end_pin);
  nvs_set_u32(nvs_handle, "init_delay", config->init_delay_ms);
  nvs_set_u32(nvs_handle, "digit_delay", config->digit_delay_ms);
  nvs_set_u32(nvs_handle, "pulse_dur", config->pulse_duration_ms);
  nvs_set_u32(nvs_handle, "pulse_gap", config->pulse_gap_ms);
  nvs_set_u32(nvs_handle, "long_pulse", config->long_pulse_ms);
  nvs_set_u32(nvs_handle, "pin_delay", config->pin_attempt_delay_ms);
  nvs_set_i32(nvs_handle, "gpio_tx", config->gpio_tx_pin);
  nvs_set_i32(nvs_handle, "gpio_rx", config->gpio_rx_pin);
  nvs_set_u8(nvs_handle, "meter_type", (uint8_t)config->meter_type);
  nvs_set_str(nvs_handle, "wifi_ssid", config->wifi_ssid);
  nvs_set_str(nvs_handle, "wifi_pass", config->wifi_password);

  ret = nvs_commit(nvs_handle);
  nvs_close(nvs_handle);

  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to commit NVS: %s", esp_err_to_name(ret));
    return ret;
  }

  ESP_LOGI(TAG, "Configuration saved to NVS");
  return ESP_OK;
}

esp_err_t config_reset(void) {
  ESP_LOGW(TAG, "Resetting configuration to defaults...");

  // Erase NVS partition
  esp_err_t ret = nvs_flash_erase();
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to erase NVS: %s", esp_err_to_name(ret));
    return ret;
  }

  // Reinitialize NVS
  ret = nvs_flash_init();
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to reinitialize NVS: %s", esp_err_to_name(ret));
    return ret;
  }

  ESP_LOGI(TAG,
           "Configuration reset complete - defaults will be used on next boot");
  return ESP_OK;
}

// Thread-safe versions - caller must hold lock
esp_err_t config_load_locked(config_t *config) {
  return config_load(config);
}

esp_err_t config_save_locked(const config_t *config) {
  return config_save(config);
}
