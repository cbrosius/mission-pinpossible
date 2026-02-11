#ifndef CONFIG_H
#define CONFIG_H

#include "esp_err.h"
#include "freertos/semphr.h"
#include <stdbool.h>
#include <stdint.h>

// Meter type enumeration
typedef enum {
  METER_TYPE_UNIDIRECTIONAL = 0, // Single direction (receipt only)
  METER_TYPE_BIDIRECTIONAL = 1   // Bidirectional (receipt and delivery)
} meter_type_t;

// Configuration structure stored in NVS
typedef struct {
  uint16_t start_pin;            // Default: 0
  uint16_t end_pin;              // Default: 9999
  uint32_t init_delay_ms;        // Default: 1000
  uint32_t digit_delay_ms;       // Default: 3000
  uint32_t pulse_duration_ms;    // Default: 500
  uint32_t pulse_gap_ms;         // Default: 500
  uint32_t long_pulse_ms;        // Default: 1000
  uint32_t pin_attempt_delay_ms; // Default: 15000 (delay between PIN attempts)
  int32_t gpio_tx_pin;           // Default: 21
  int32_t gpio_rx_pin;           // Default: 20
  meter_type_t meter_type;       // Default: METER_TYPE_UNIDIRECTIONAL
  char wifi_ssid[32];
  char wifi_password[64];
} config_t;

// Function declarations
esp_err_t config_init(void);
esp_err_t config_load(config_t *config);
esp_err_t config_save(const config_t *config);
esp_err_t config_reset(void);
void config_get_default(config_t *config);

// Thread-safe config access functions
void config_lock(void);
void config_unlock(void);
esp_err_t config_load_locked(config_t *config);  // Must hold lock before calling
esp_err_t config_save_locked(const config_t *config);  // Must hold lock before calling

#endif // CONFIG_H
