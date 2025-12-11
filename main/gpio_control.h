#ifndef GPIO_CONTROL_H
#define GPIO_CONTROL_H

#include "driver/gpio.h"
#include "esp_err.h"
#include <stdint.h>


// GPIO Pin definitions
// #define GPIO_TX_PIN     GPIO_NUM_21  // Configured in config_t
// #define GPIO_RX_PIN     GPIO_NUM_20  // Configured in config_t

// Function declarations
esp_err_t gpio_control_init(void);
void gpio_send_pulse(uint32_t duration_ms);
void gpio_set_output(bool state);

#endif // GPIO_CONTROL_H
