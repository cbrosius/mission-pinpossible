#ifndef SML_PARSER_H
#define SML_PARSER_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

// SML message structure
typedef struct {
    uint8_t data[512];
    uint16_t length;
    uint32_t timestamp;
} sml_message_t;

// OBIS code structure
typedef struct {
    char obis_code[16];      // e.g., "1-0:16.7.0"
    double value;
    bool has_value;
} obis_data_t;

// Global synchronization objects
extern QueueHandle_t sml_data_queue;
extern SemaphoreHandle_t sml_data_mutex;

// Function declarations
void sml_parser_task(void *pvParameters);
esp_err_t sml_parser_init(void);
bool sml_parse_message(const uint8_t *data, uint16_t length, obis_data_t *obis_list, uint8_t *count);
bool sml_check_power_available(void);

#endif // SML_PARSER_H
