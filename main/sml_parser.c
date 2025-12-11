#include "sml_parser.h"
#include "config.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "gpio_control.h"
#include "pin_brute_force.h"
#include <string.h>

extern config_t g_config;

static const char *TAG = "SML_PARSER";

// Global synchronization objects
QueueHandle_t sml_data_queue = NULL;
SemaphoreHandle_t sml_data_mutex = NULL;

// UART configuration
#define UART_NUM UART_NUM_1
#define UART_BUF_SIZE 2048
// #define UART_RX_PIN     GPIO_RX_PIN
#define UART_TX_PIN UART_PIN_NO_CHANGE

// SML message markers
#define SML_START_SEQ 0x1B1B1B1B
#define SML_END_SEQ 0x1A

// Power available flag
static bool power_data_available = false;

esp_err_t sml_parser_init(void) {
  // Create queue
  sml_data_queue = xQueueCreate(10, sizeof(sml_message_t));
  if (sml_data_queue == NULL) {
    ESP_LOGE(TAG, "Failed to create SML data queue");
    return ESP_FAIL;
  }

  // Create mutex
  sml_data_mutex = xSemaphoreCreateMutex();
  if (sml_data_mutex == NULL) {
    ESP_LOGE(TAG, "Failed to create SML data mutex");
    return ESP_FAIL;
  }

  // Configure UART
  uart_config_t uart_config = {
      .baud_rate = 9600,
      .data_bits = UART_DATA_8_BITS,
      .parity = UART_PARITY_DISABLE,
      .stop_bits = UART_STOP_BITS_1,
      .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
      .source_clk = UART_SCLK_DEFAULT,
  };

  esp_err_t ret =
      uart_driver_install(UART_NUM, UART_BUF_SIZE * 2, 0, 0, NULL, 0);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to install UART driver: %s", esp_err_to_name(ret));
    return ret;
  }

  ret = uart_param_config(UART_NUM, &uart_config);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to configure UART: %s", esp_err_to_name(ret));
    return ret;
  }

  ret = uart_set_pin(UART_NUM, UART_TX_PIN, g_config.gpio_rx_pin,
                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to set UART pins: %s", esp_err_to_name(ret));
    return ret;
  }

  ESP_LOGI(TAG, "SML parser initialized - UART%d @ 9600 baud, RX pin: %ld",
           UART_NUM, g_config.gpio_rx_pin);
  return ESP_OK;
}

// Simple OBIS code search in SML data
static bool find_obis_code(const uint8_t *data, uint16_t length,
                           const char *obis_code) {
  // This is a simplified search - a full SML parser would be more complex
  // We're looking for the OBIS code string in the data
  const char *search_codes[] = {
      "1-0:16.7.0", // Power (W)
      "16.7.0",     // Alternative format
  };

  for (int i = 0; i < sizeof(search_codes) / sizeof(search_codes[0]); i++) {
    if (strstr((const char *)data, search_codes[i]) != NULL) {
      return true;
    }
  }

  // Also check for hex representation of OBIS code
  // 1-0:16.7.0 in hex: 01 00 10 07 00
  const uint8_t obis_hex[] = {0x01, 0x00, 0x10, 0x07, 0x00};
  for (uint16_t i = 0; i < length - sizeof(obis_hex); i++) {
    if (memcmp(&data[i], obis_hex, sizeof(obis_hex)) == 0) {
      return true;
    }
  }

  return false;
}

bool sml_parse_message(const uint8_t *data, uint16_t length,
                       obis_data_t *obis_list, uint8_t *count) {
  if (data == NULL || length == 0) {
    return false;
  }

  *count = 0;

  // Check for power OBIS code (1-0:16.7.0)
  if (find_obis_code(data, length, "1-0:16.7.0")) {
    ESP_LOGI(TAG, "Found power OBIS code 1-0:16.7.0 in SML data!");

    if (obis_list != NULL) {
      strcpy(obis_list[*count].obis_code, "1-0:16.7.0");
      obis_list[*count].has_value = true;
      obis_list[*count].value =
          0.0; // Would extract actual value in full implementation
      (*count)++;
    }

    return true;
  }

  return false;
}

bool sml_check_power_available(void) {
  xSemaphoreTake(sml_data_mutex, portMAX_DELAY);
  bool available = power_data_available;
  xSemaphoreGive(sml_data_mutex);
  return available;
}

void sml_parser_task(void *pvParameters) {
  ESP_LOGI(TAG, "SML parser task started");

  uint8_t *data = (uint8_t *)malloc(UART_BUF_SIZE);
  if (data == NULL) {
    ESP_LOGE(TAG, "Failed to allocate buffer");
    vTaskDelete(NULL);
    return;
  }

  while (1) {
    // Read data from UART
    int len =
        uart_read_bytes(UART_NUM, data, UART_BUF_SIZE - 1, pdMS_TO_TICKS(1000));

    if (len > 0) {
      data[len] = 0; // Null terminate for string operations

      ESP_LOGD(TAG, "Received %d bytes from UART", len);

      // Update last received timestamp
      xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
      pin_state.last_sml_received_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
      xSemaphoreGive(pin_state_mutex);

      // Parse SML message
      obis_data_t obis_list[10];
      uint8_t count = 0;

      if (sml_parse_message(data, len, obis_list, &count)) {
        // Power data found - correct PIN!
        ESP_LOGI(TAG, "Power data detected - PIN is correct!");

        xSemaphoreTake(sml_data_mutex, portMAX_DELAY);
        power_data_available = true;
        xSemaphoreGive(sml_data_mutex);

        // Update status for web UI
        xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
        snprintf(pin_state.last_sml_status, sizeof(pin_state.last_sml_status),
                 "Success: Power data found");
        xSemaphoreGive(pin_state_mutex);

        // Signal PIN found
        xEventGroupSetBits(pin_events, PIN_FOUND_BIT);
      } else {
        // No power data found in this frame
        xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
        snprintf(pin_state.last_sml_status, sizeof(pin_state.last_sml_status),
                 "No power data (len=%d)", len);
        xSemaphoreGive(pin_state_mutex);
      }

      // Create SML message for queue
      sml_message_t msg;
      msg.length = (len < sizeof(msg.data)) ? len : sizeof(msg.data);
      memcpy(msg.data, data, msg.length);
      msg.timestamp = xTaskGetTickCount() * portTICK_PERIOD_MS;

      // Try to send to queue (non-blocking)
      if (xQueueSend(sml_data_queue, &msg, 0) != pdTRUE) {
        ESP_LOGD(TAG, "SML queue full, discarding message");
      }
    }

    // Small delay to prevent task starvation
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  free(data);
  vTaskDelete(NULL);
}
