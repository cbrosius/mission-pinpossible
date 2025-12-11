#include "pin_brute_force.h"
#include "config.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gpio_control.h"
#include <string.h>

static const char *TAG = "PIN_BRUTE";

// Global synchronization objects
EventGroupHandle_t pin_events = NULL;
SemaphoreHandle_t pin_state_mutex = NULL;
pin_state_t pin_state = {0};

// External config
extern config_t g_config;

// Helper function: interruptible delay that checks for stop flag
static bool interruptible_delay(uint32_t ms) {
  uint32_t chunks = ms / 100;
  uint32_t remainder = ms % 100;

  for (uint32_t i = 0; i < chunks; i++) {
    EventBits_t bits = xEventGroupGetBits(pin_events);
    if (bits & PIN_STOP_BIT) {
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  if (remainder > 0) {
    EventBits_t bits = xEventGroupGetBits(pin_events);
    if (bits & PIN_STOP_BIT) {
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(remainder));
  }

  return true;
}

// Helper: Delay with countdown status update
static bool delay_with_countdown(uint32_t ms, const char *prefix) {
  uint32_t remaining = ms;
  const uint32_t step = 100; // Update every 100ms

  while (remaining > 0) {
    // Check stop
    EventBits_t bits = xEventGroupGetBits(pin_events);
    if (bits & PIN_STOP_BIT)
      return false;

    // Update status
    xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
    snprintf(pin_state.status_message, sizeof(pin_state.status_message),
             "%s %lus", prefix, (remaining + 999) / 1000);
    xSemaphoreGive(pin_state_mutex);

    uint32_t sleep_time = (remaining > step) ? step : remaining;
    vTaskDelay(pdMS_TO_TICKS(sleep_time));
    remaining -= sleep_time;
  }
  return true;
}

// Send initialization sequence
static bool send_initialization(void) {
  ESP_LOGI(TAG, "Enable PIN-Entry-Mode (2 short pulses)");

  // Update status
  xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
  snprintf(pin_state.status_message, sizeof(pin_state.status_message),
           "Enable PIN-Entry-Mode (Sending 2 pulses)");
  xSemaphoreGive(pin_state_mutex);

  for (int i = 0; i < 2; i++) {
    gpio_send_pulse(g_config.pulse_duration_ms);
    if (i < 1) { // No gap after last pulse
      if (!interruptible_delay(g_config.pulse_gap_ms)) {
        return false;
      }
    }
  }

  ESP_LOGI(TAG, "Waiting %lu ms after Enable PIN-Entry-Mode",
           g_config.init_delay_ms);
  return delay_with_countdown(g_config.init_delay_ms,
                              "Enable PIN-Entry-Mode: Wait");
}

// Send a single digit (0-9) with position info
static bool send_digit(uint8_t digit, uint8_t position, uint16_t pin) {
  if (digit > 9) {
    ESP_LOGE(TAG, "Invalid digit: %d", digit);
    return false;
  }

  ESP_LOGD(TAG, "Sending digit: %d (%d pulses)", digit, digit);

  // Update status with digit position
  const char *position_names[] = {"1st", "2nd", "3rd", "4th"};
  xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
  snprintf(pin_state.status_message, sizeof(pin_state.status_message),
           "Sending %s digit (%d)", position_names[position], digit);
  xSemaphoreGive(pin_state_mutex);

  // Digit 0 = no pulses, just wait
  for (uint8_t i = 0; i < digit; i++) {
    gpio_send_pulse(g_config.pulse_duration_ms);
    if (i < digit - 1) { // No gap after last pulse
      if (!interruptible_delay(g_config.pulse_gap_ms)) {
        return false;
      }
    }
  }

  // Wait after digit
  return interruptible_delay(g_config.digit_delay_ms);
}

// Send complete PIN sequence
static bool send_pin_sequence(uint16_t pin) {
  if (pin > 9999) {
    ESP_LOGE(TAG, "Invalid PIN: %d", pin);
    return false;
  }

  ESP_LOGI(TAG, "Sending PIN: %04d", pin);

  // Extract digits
  uint8_t digits[4];
  digits[0] = (pin / 1000) % 10;
  digits[1] = (pin / 100) % 10;
  digits[2] = (pin / 10) % 10;
  digits[3] = pin % 10;

  // Send each digit with position info
  for (int i = 0; i < 4; i++) {
    if (!send_digit(digits[i], i, pin)) {
      return false;
    }
  }

  return true;
}

// Send menu sequence (to try enabling INFO mode and disable PIN mode)
static bool send_menu_sequence(uint16_t pin) {
  ESP_LOGI(TAG, "Try navigating menu blindly");

  int pulse_count = 13; // Default to bidirectional
  if (g_config.meter_type == METER_TYPE_UNIDIRECTIONAL) {
    pulse_count = 8;
  }

  // Status: Pulse count
  xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
  snprintf(pin_state.status_message, sizeof(pin_state.status_message),
           "Try navigating menu blindly (send %d pulses)", pulse_count);
  xSemaphoreGive(pin_state_mutex);

  // Send calculated number of short pulses
  for (int i = 0; i < pulse_count; i++) {
    gpio_send_pulse(g_config.pulse_duration_ms);
    if (!interruptible_delay(g_config.pulse_gap_ms)) {
      return false;
    }
  }

  // Status: Long pulse 1
  xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
  snprintf(pin_state.status_message, sizeof(pin_state.status_message),
           "Try enabling INFO-Mode");
  xSemaphoreGive(pin_state_mutex);

  // 1 long pulse (INF ON)
  gpio_send_pulse(g_config.long_pulse_ms);
  if (!interruptible_delay(g_config.pulse_gap_ms)) {
    return false;
  }

  snprintf(pin_state.status_message, sizeof(pin_state.status_message),
           "Move to PIN-Mode");

  // 1 short pulse
  gpio_send_pulse(g_config.pulse_duration_ms);
  if (!interruptible_delay(g_config.pulse_gap_ms)) {
    return false;
  }

  // Status: Long pulse 2
  xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
  snprintf(pin_state.status_message, sizeof(pin_state.status_message),
           "Try disabling PIN-Mode");
  xSemaphoreGive(pin_state_mutex);

  // 1 long pulse (PIN OFF)
  gpio_send_pulse(g_config.long_pulse_ms);
  if (!interruptible_delay(g_config.pulse_gap_ms)) {
    return false;
  }

  // 1 short pulse
  gpio_send_pulse(g_config.pulse_duration_ms);

  ESP_LOGI(TAG, "Sequence complete");
  return true;
}

// Main brute force task
void pin_brute_force_task(void *pvParameters) {
  ESP_LOGI(TAG, "PIN brute force task started");

  while (1) {
    // Wait for start event
    EventBits_t bits = xEventGroupWaitBits(pin_events, PIN_START_BIT,
                                           pdTRUE, // Clear on exit
                                           pdFALSE, portMAX_DELAY);

    if (!(bits & PIN_START_BIT)) {
      continue;
    }

    ESP_LOGI(TAG, "Starting PIN brute force");

    // Clear stop and found bits
    xEventGroupClearBits(pin_events,
                         PIN_STOP_BIT | PIN_FOUND_BIT | PIN_COMPLETE_BIT);

    // Update state
    xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
    pin_state.is_running = true;
    pin_state.attempt_count = 0;
    pin_state.correct_pin = 0xFFFF;
    strcpy(pin_state.status_message, "Initializing...");
    xSemaphoreGive(pin_state_mutex);

    // Start brute force loop
    uint16_t start_pin, end_pin;
    xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
    start_pin = pin_state.start_pin;
    end_pin = pin_state.end_pin;
    pin_state.current_pin = start_pin;
    strcpy(pin_state.status_message, "Brute forcing...");
    xSemaphoreGive(pin_state_mutex);

    int step = (start_pin <= end_pin) ? 1 : -1;
    bool more_pins = true;
    uint16_t pin = start_pin;

    while (more_pins) {
      // Update current PIN
      xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
      pin_state.current_pin = pin;
      pin_state.attempt_count++;
      pin_state.last_update_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
      xSemaphoreGive(pin_state_mutex);

      // Enable PIN mode (Initialization) BEFORE every PIN attempt
      // This ensures the meter is ready to receive the PIN even if it timed out
      if (!send_initialization()) {
        ESP_LOGW(TAG, "Initialization interrupted at %04d", pin);
        goto cleanup;
      }

      // Send PIN sequence
      if (!send_pin_sequence(pin)) {
        ESP_LOGW(TAG, "PIN sequence interrupted at %04d", pin);
        goto cleanup;
      }

      // Wait 3 seconds before next step (as requested)
      // Using 3000ms hardcoded as per instruction "wait again for 3 Seconds"
      // We can also use config if preferred, but explicit instruction overrides
      // generic delay
      char prefix[32];
      snprintf(prefix, sizeof(prefix), "Post-PIN delay");

      if (!delay_with_countdown(3000, prefix)) {
        ESP_LOGW(TAG, "Post-PIN delay interrupted at %04d", pin);
        goto cleanup;
      }

      // Send confirmation sequence (Request data)
      // Note: This uses the pattern defined in send_menu_sequence
      // (13 or 8-1-1-1-1 pulses)
      ESP_LOGI(TAG, "Sending menu navigation sequence");
      if (!send_menu_sequence(pin)) {
        goto cleanup;
      }

      // Wait for SML parser to update (give it time to read power value)
      // Use configured PIN attempt delay for the reading window (min 15000ms)
      uint32_t read_window = (g_config.pin_attempt_delay_ms > 15000)
                                 ? g_config.pin_attempt_delay_ms
                                 : 15000;

      ESP_LOGI(TAG, "Waiting %lu ms for SML data...", read_window);
      snprintf(prefix, sizeof(prefix), "Waiting for SML data");
      if (!delay_with_countdown(read_window, prefix)) {
        goto cleanup;
      }

      // Check if PIN was found (set by SML parser when power value is seen)
      bits = xEventGroupGetBits(pin_events);
      if (bits & PIN_FOUND_BIT) {
        ESP_LOGI(TAG, "Correct PIN found: %04d", pin);

        xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
        pin_state.correct_pin = pin;
        snprintf(pin_state.status_message, sizeof(pin_state.status_message),
                 "PIN found: %04d", pin);
        xSemaphoreGive(pin_state_mutex);

        // Send confirmation sequence - REMOVED
        // send_confirmation_sequence();
        goto cleanup;
      }

      // Check for stop request
      if (bits & PIN_STOP_BIT) {
        ESP_LOGI(TAG, "Brute force stopped by user at PIN %04d", pin);
        goto cleanup;
      }

      // Next PIN
      if (pin == end_pin) {
        more_pins = false;
      } else {
        pin += step;
      }
    }

    // Reached end without finding PIN
    ESP_LOGI(TAG, "Brute force complete - PIN not found");
    xEventGroupSetBits(pin_events, PIN_COMPLETE_BIT);

    xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
    strcpy(pin_state.status_message, "Complete - PIN not found");
    xSemaphoreGive(pin_state_mutex);

  cleanup:
    xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
    pin_state.is_running = false;
    xSemaphoreGive(pin_state_mutex);

    ESP_LOGI(TAG, "PIN brute force task finished");
  }
}

esp_err_t pin_brute_force_init(void) {
  // Create event group
  pin_events = xEventGroupCreate();
  if (pin_events == NULL) {
    ESP_LOGE(TAG, "Failed to create event group");
    return ESP_FAIL;
  }

  // Create mutex
  pin_state_mutex = xSemaphoreCreateMutex();
  if (pin_state_mutex == NULL) {
    ESP_LOGE(TAG, "Failed to create mutex");
    return ESP_FAIL;
  }

  // Initialize state
  memset(&pin_state, 0, sizeof(pin_state));
  pin_state.correct_pin = 0xFFFF;
  strcpy(pin_state.status_message, "Idle");

  ESP_LOGI(TAG, "PIN brute force initialized");
  return ESP_OK;
}

void pin_brute_force_start(uint16_t start_pin, uint16_t end_pin) {
  xSemaphoreTake(pin_state_mutex, portMAX_DELAY);
  pin_state.start_pin = start_pin;
  pin_state.end_pin = end_pin;
  xSemaphoreGive(pin_state_mutex);

  xEventGroupSetBits(pin_events, PIN_START_BIT);
  ESP_LOGI(TAG, "Brute force start requested from PIN %04d to %04d", start_pin,
           end_pin);
}

void pin_brute_force_stop(void) {
  xEventGroupSetBits(pin_events, PIN_STOP_BIT);
  ESP_LOGI(TAG, "Brute force stop requested");
}

bool pin_brute_force_get_state(pin_state_t *state) {
  if (xSemaphoreTake(pin_state_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
    memcpy(state, &pin_state, sizeof(pin_state_t));
    xSemaphoreGive(pin_state_mutex);
    return true;
  }
  return false;
}
