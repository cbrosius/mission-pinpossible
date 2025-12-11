#ifndef PIN_BRUTE_FORCE_H
#define PIN_BRUTE_FORCE_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <stdint.h>

// Event bits
#define PIN_START_BIT BIT0
#define PIN_STOP_BIT BIT1
#define PIN_FOUND_BIT BIT2
#define PIN_COMPLETE_BIT BIT3

// Shared state structure (protected by mutex)
typedef struct {
  uint16_t current_pin;          // 0-9999
  uint32_t attempt_count;        // Total attempts
  bool is_running;               // Brute force active
  uint16_t start_pin;            // Configurable start PIN
  uint16_t end_pin;              // Configurable end PIN
  uint16_t correct_pin;          // Found PIN (0xFFFF if not found)
  char status_message[64];       // Current status
  char last_sml_status[64];      // Result of last SML check
  uint32_t last_update_ms;       // Timestamp
  uint32_t last_sml_received_ms; // Timestamp of last valid SML data received
                                 // (any data)
} pin_state_t;

// Global synchronization objects
extern EventGroupHandle_t pin_events;
extern SemaphoreHandle_t pin_state_mutex;
extern pin_state_t pin_state;

// Function declarations
void pin_brute_force_task(void *pvParameters);
esp_err_t pin_brute_force_init(void);
void pin_brute_force_start(uint16_t start_pin, uint16_t end_pin);
void pin_brute_force_stop(void);
bool pin_brute_force_get_state(pin_state_t *state);

#endif // PIN_BRUTE_FORCE_H
