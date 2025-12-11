#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include <stdint.h>
#include "esp_err.h"
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

// Web update message structure
typedef struct {
    char type[16];           // "status", "config", etc.
    char data[256];          // JSON data
} web_update_t;

// Global objects
extern QueueHandle_t web_update_queue;
extern httpd_handle_t server;

// Function declarations
void web_server_task(void *pvParameters);
esp_err_t web_server_init(void);
esp_err_t web_server_start(void);
void web_server_stop(void);
void web_server_send_update(const char *type, const char *data);

#endif // WEB_SERVER_H
