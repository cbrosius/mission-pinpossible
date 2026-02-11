#include "web_server.h"
#include "cJSON.h"
#include "config.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "pin_brute_force.h"
#include <string.h>

static const char *TAG = "WEB_SERVER";

// Global objects
QueueHandle_t web_update_queue = NULL;
httpd_handle_t server = NULL;

// External config
extern config_t g_config;

// Embedded web page (will be in separate file later)
extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");
extern const char icon_svg_start[] asm("_binary_icon_svg_start");
extern const char icon_svg_end[] asm("_binary_icon_svg_end");

// GET / - Serve main page
static esp_err_t root_handler(httpd_req_t *req) {
  const size_t index_html_size = (index_html_end - index_html_start);
  httpd_resp_set_type(req, "text/html");
  httpd_resp_send(req, index_html_start, index_html_size);
  return ESP_OK;
}

// GET /icon.svg - Serve favicon
static esp_err_t icon_handler(httpd_req_t *req) {
  const size_t icon_svg_size = (icon_svg_end - icon_svg_start);
  httpd_resp_set_type(req, "image/svg+xml");
  httpd_resp_send(req, icon_svg_start, icon_svg_size);
  return ESP_OK;
}

// GET /api/status - Get current state
static esp_err_t status_handler(httpd_req_t *req) {
  pin_state_t state;

  if (!pin_brute_force_get_state(&state)) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  cJSON *root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "current_pin", state.current_pin);
  cJSON_AddNumberToObject(root, "attempt_count", state.attempt_count);
  cJSON_AddBoolToObject(root, "is_running", state.is_running);
  cJSON_AddNumberToObject(root, "start_pin", state.start_pin);
  cJSON_AddNumberToObject(root, "end_pin", state.end_pin);
  cJSON_AddNumberToObject(root, "correct_pin", state.correct_pin);
  cJSON_AddStringToObject(root, "status_message", state.status_message);
  cJSON_AddStringToObject(root, "last_sml_status", state.last_sml_status);
  cJSON_AddNumberToObject(root, "last_update_ms", state.last_update_ms);
  cJSON_AddNumberToObject(root, "last_sml_received_ms",
                          state.last_sml_received_ms);
  cJSON_AddNumberToObject(root, "system_time_ms",
                          xTaskGetTickCount() * portTICK_PERIOD_MS);

  const char *json_str = cJSON_Print(root);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, json_str);

  free((void *)json_str);
  cJSON_Delete(root);

  return ESP_OK;
}

// POST /api/start - Start brute force
static esp_err_t start_handler(httpd_req_t *req) {
  char content[1024];
  int remaining = req->content_len;
  
  if (remaining > sizeof(content) - 1) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Content too long");
    return ESP_FAIL;
  }
  
  int ret = httpd_req_recv(req, content, remaining);
  if (ret <= 0) {
    if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
      httpd_resp_send_408(req);
    }
    return ESP_FAIL;
  }

  uint16_t start_pin = 0;

  if (ret > 0) {
    content[ret] = '\0';

    cJSON *root = cJSON_Parse(content);
    if (root != NULL) {
      cJSON *pin_item = cJSON_GetObjectItem(root, "start_pin");
      if (pin_item != NULL && cJSON_IsNumber(pin_item)) {
        start_pin = (uint16_t)pin_item->valueint;
      }
      // Check for end PIN, default to config if not present
      // Note: end_pin change is transient for this session only
      // Use /api/config to persist changes permanently
      cJSON *end_item = cJSON_GetObjectItem(root, "end_pin");
      if (end_item != NULL && cJSON_IsNumber(end_item)) {
        g_config.end_pin = (uint16_t)end_item->valueint;
      }
      cJSON_Delete(root);
    }
  }

  pin_brute_force_start(start_pin, g_config.end_pin);

  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, "{\"status\":\"started\"}");

  return ESP_OK;
}

// POST /api/stop - Stop brute force
static esp_err_t stop_handler(httpd_req_t *req) {
  pin_brute_force_stop();

  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, "{\"status\":\"stopped\"}");

  return ESP_OK;
}

// GET /api/config - Get configuration
static esp_err_t config_get_handler(httpd_req_t *req) {
  cJSON *root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "start_pin", g_config.start_pin);
  cJSON_AddNumberToObject(root, "end_pin", g_config.end_pin);
  cJSON_AddNumberToObject(root, "init_delay_ms", g_config.init_delay_ms);
  cJSON_AddNumberToObject(root, "digit_delay_ms", g_config.digit_delay_ms);
  cJSON_AddNumberToObject(root, "pulse_duration_ms",
                          g_config.pulse_duration_ms);
  cJSON_AddNumberToObject(root, "pulse_gap_ms", g_config.pulse_gap_ms);
  cJSON_AddNumberToObject(root, "long_pulse_ms", g_config.long_pulse_ms);
  cJSON_AddNumberToObject(root, "pin_attempt_delay_ms",
                          g_config.pin_attempt_delay_ms);
  cJSON_AddNumberToObject(root, "gpio_tx", g_config.gpio_tx_pin);
  cJSON_AddNumberToObject(root, "gpio_rx", g_config.gpio_rx_pin);
  cJSON_AddNumberToObject(root, "meter_type", (int)g_config.meter_type);
  cJSON_AddStringToObject(root, "wifi_ssid", g_config.wifi_ssid);

  const char *json_str = cJSON_Print(root);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, json_str);

  free((void *)json_str);
  cJSON_Delete(root);

  return ESP_OK;
}

// POST /api/config - Update configuration
static esp_err_t config_post_handler(httpd_req_t *req) {
  char content[1024];
  int remaining = req->content_len;
  
  if (remaining > sizeof(content) - 1) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Content too long");
    return ESP_FAIL;
  }
  
  int ret = httpd_req_recv(req, content, remaining);
  if (ret <= 0) {
    if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
      httpd_resp_send_408(req);
    }
    return ESP_FAIL;
  }

  content[ret] = '\0';

  cJSON *root = cJSON_Parse(content);
  if (root == NULL) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
    return ESP_FAIL;
  }

  // Update configuration
  cJSON *item;

  item = cJSON_GetObjectItem(root, "start_pin");
  if (item && cJSON_IsNumber(item)) {
    g_config.start_pin = (uint16_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "end_pin");
  if (item && cJSON_IsNumber(item)) {
    g_config.end_pin = (uint16_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "init_delay_ms");
  if (item && cJSON_IsNumber(item)) {
    g_config.init_delay_ms = (uint32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "digit_delay_ms");
  if (item && cJSON_IsNumber(item)) {
    g_config.digit_delay_ms = (uint32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "pulse_duration_ms");
  if (item && cJSON_IsNumber(item)) {
    g_config.pulse_duration_ms = (uint32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "pulse_gap_ms");
  if (item && cJSON_IsNumber(item)) {
    g_config.pulse_gap_ms = (uint32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "long_pulse_ms");
  if (item && cJSON_IsNumber(item)) {
    g_config.long_pulse_ms = (uint32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "pin_attempt_delay_ms");
  if (item && cJSON_IsNumber(item)) {
    g_config.pin_attempt_delay_ms = (uint32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "gpio_tx");
  if (item && cJSON_IsNumber(item)) {
    g_config.gpio_tx_pin = (int32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "gpio_rx");
  if (item && cJSON_IsNumber(item)) {
    g_config.gpio_rx_pin = (int32_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "meter_type");
  if (item && cJSON_IsNumber(item)) {
    g_config.meter_type = (meter_type_t)item->valueint;
  }

  item = cJSON_GetObjectItem(root, "wifi_ssid");
  if (item && cJSON_IsString(item)) {
    strncpy(g_config.wifi_ssid, item->valuestring,
            sizeof(g_config.wifi_ssid) - 1);
    g_config.wifi_ssid[sizeof(g_config.wifi_ssid) - 1] = '\0';
  }

  item = cJSON_GetObjectItem(root, "wifi_password");
  if (item && cJSON_IsString(item)) {
    strncpy(g_config.wifi_password, item->valuestring,
            sizeof(g_config.wifi_password) - 1);
    g_config.wifi_password[sizeof(g_config.wifi_password) - 1] = '\0';
  }

  cJSON_Delete(root);

  // Save to NVS
  config_save(&g_config);

  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr(req, "{\"status\":\"saved\"}");

  return ESP_OK;
}

esp_err_t web_server_init(void) {
  // Create queue
  web_update_queue = xQueueCreate(20, sizeof(web_update_t));
  if (web_update_queue == NULL) {
    ESP_LOGE(TAG, "Failed to create web update queue");
    return ESP_FAIL;
  }

  ESP_LOGI(TAG, "Web server initialized");
  return ESP_OK;
}

esp_err_t web_server_start(void) {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 10;
  config.stack_size = 8192;

  ESP_LOGI(TAG, "Starting HTTP server on port %d", config.server_port);

  if (httpd_start(&server, &config) != ESP_OK) {
    ESP_LOGE(TAG, "Failed to start HTTP server");
    return ESP_FAIL;
  }

  // Register URI handlers
  httpd_uri_t root_uri = {.uri = "/",
                          .method = HTTP_GET,
                          .handler = root_handler,
                          .user_ctx = NULL};
  httpd_register_uri_handler(server, &root_uri);

  httpd_uri_t icon_uri = {.uri = "/icon.svg",
                          .method = HTTP_GET,
                          .handler = icon_handler,
                          .user_ctx = NULL};
  httpd_register_uri_handler(server, &icon_uri);

  httpd_uri_t status_uri = {.uri = "/api/status",
                            .method = HTTP_GET,
                            .handler = status_handler,
                            .user_ctx = NULL};
  httpd_register_uri_handler(server, &status_uri);

  httpd_uri_t start_uri = {.uri = "/api/start",
                           .method = HTTP_POST,
                           .handler = start_handler,
                           .user_ctx = NULL};
  httpd_register_uri_handler(server, &start_uri);

  httpd_uri_t stop_uri = {.uri = "/api/stop",
                          .method = HTTP_POST,
                          .handler = stop_handler,
                          .user_ctx = NULL};
  httpd_register_uri_handler(server, &stop_uri);

  httpd_uri_t config_get_uri = {.uri = "/api/config",
                                .method = HTTP_GET,
                                .handler = config_get_handler,
                                .user_ctx = NULL};
  httpd_register_uri_handler(server, &config_get_uri);

  httpd_uri_t config_post_uri = {.uri = "/api/config",
                                 .method = HTTP_POST,
                                 .handler = config_post_handler,
                                 .user_ctx = NULL};
  httpd_register_uri_handler(server, &config_post_uri);

  ESP_LOGI(TAG, "HTTP server started successfully");
  return ESP_OK;
}

void web_server_stop(void) {
  if (server != NULL) {
    httpd_stop(server);
    server = NULL;
    ESP_LOGI(TAG, "HTTP server stopped");
  }
}

void web_server_task(void *pvParameters) {
  ESP_LOGI(TAG, "Web server task started");

  // Start the server
  web_server_start();

  // Main loop - could handle WebSocket updates here
  while (1) {
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void web_server_send_update(const char *type, const char *data) {
  web_update_t update;
  strncpy(update.type, type, sizeof(update.type) - 1);
  strncpy(update.data, data, sizeof(update.data) - 1);

  if (xQueueSend(web_update_queue, &update, 0) != pdTRUE) {
    ESP_LOGD(TAG, "Web update queue full");
  }
}
