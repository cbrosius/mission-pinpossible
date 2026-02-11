#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "gpio_control.h"
#include "pin_brute_force.h"
#include "sml_parser.h"
#include "web_server.h"
#include "captive_portal.h"

/**
 * @brief Check if WiFi credentials are configured
 * @return true if credentials are configured, false otherwise
 */
static bool wifi_credentials_configured(void)
{
    config_t config;
    config_load(&config);
    return strlen(config.wifi_ssid) > 0 && strcmp(config.wifi_ssid, "pinpossible") != 0;
}

static const char *TAG = "MAIN";

// Global configuration
config_t g_config;

// WiFi event handler
static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data) {
  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    ESP_LOGI(TAG, "WiFi started, connecting to SSID: %s", g_config.wifi_ssid);
    esp_wifi_connect();
  } else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {
    wifi_event_sta_disconnected_t *disconnected =
        (wifi_event_sta_disconnected_t *)event_data;

    // Stop web server on disconnect
    web_server_stop();

    ESP_LOGW(TAG, "WiFi disconnected, reason: %d", disconnected->reason);
    ESP_LOGW(TAG, "Reconnecting to WiFi...");
    vTaskDelay(pdMS_TO_TICKS(1000)); // Wait 1 second before reconnecting
    esp_wifi_connect();
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    ESP_LOGI(TAG, "★★★ WiFi Connected! ★★★");
    ESP_LOGI(TAG, "IP Address: " IPSTR, IP2STR(&event->ip_info.ip));
    ESP_LOGI(TAG, "Netmask:    " IPSTR, IP2STR(&event->ip_info.netmask));
    ESP_LOGI(TAG, "Gateway:    " IPSTR, IP2STR(&event->ip_info.gw));
    ESP_LOGI(TAG, "Access web interface at: http://" IPSTR "/",
             IP2STR(&event->ip_info.ip));

    // Start web server only after we have an IP
    if (server == NULL) {
      web_server_start();
    }
  }
}

// Initialize WiFi
static void wifi_init_and_start(void) {
  ESP_LOGI(TAG, "Initializing WiFi (AP+STA)...");

  // Suppress WiFi driver logs
  esp_log_level_set("wifi", ESP_LOG_WARN);

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  
  esp_netif_create_default_wifi_sta();
  esp_netif_t *ap_netif = esp_netif_create_default_wifi_ap();

  // Set AP IP to 192.168.4.1 for DNS redirection
  esp_netif_ip_info_t ip_info;
  IP4_ADDR(&ip_info.ip, 192, 168, 4, 1);
  IP4_ADDR(&ip_info.gw, 192, 168, 4, 1);
  IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);
  esp_netif_dhcps_stop(ap_netif);
  esp_netif_set_ip_info(ap_netif, &ip_info);
  esp_netif_dhcps_start(ap_netif);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));

  ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                             &wifi_event_handler, NULL));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                             &wifi_event_handler, NULL));

  wifi_config_t wifi_config = {
      .sta =
          {
              .threshold.authmode = WIFI_AUTH_OPEN,
              .pmf_cfg = {.capable = true, .required = false},
          },
  };

  wifi_config_t ap_config = {
      .ap = {
          .ssid = "pinpossible",
          .ssid_len = strlen("pinpossible"),
          .channel = 1,
          .password = "",
          .max_connection = 4,
          .authmode = WIFI_AUTH_OPEN,
      },
  };

  // Copy SSID and password with explicit null-termination
  strncpy((char *)wifi_config.sta.ssid, g_config.wifi_ssid,
          sizeof(wifi_config.sta.ssid) - 1);
  wifi_config.sta.ssid[sizeof(wifi_config.sta.ssid) - 1] = '\0';
  strncpy((char *)wifi_config.sta.password, g_config.wifi_password,
          sizeof(wifi_config.sta.password) - 1);
  wifi_config.sta.password[sizeof(wifi_config.sta.password) - 1] = '\0';

  ESP_LOGI(TAG, "WiFi Configuration:");
  ESP_LOGI(TAG, "  STA SSID: %s", wifi_config.sta.ssid);
  ESP_LOGI(TAG, "  AP SSID:  %s", ap_config.ap.ssid);

  // Set to AP+STA mode so we can scan while being an AP
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));
  ESP_ERROR_CHECK(esp_wifi_start());
}

void app_main(void) {
  ESP_LOGI(TAG, "=== Mission PINpossible ===");
  ESP_LOGI(TAG, "ESP-IDF Version: %s", esp_get_idf_version());

  // Initialize NVS
  ESP_ERROR_CHECK(config_init());

  // Load configuration
  esp_err_t ret = config_load(&g_config);
  if (ret != ESP_OK) {
    ESP_LOGW(TAG, "Failed to load config, using defaults");
    config_get_default(&g_config);
    config_save(&g_config);
  }

  ESP_LOGI(TAG, "Configuration loaded:");
  ESP_LOGI(TAG, "  Start PIN: %d", g_config.start_pin);
  ESP_LOGI(TAG, "  Init delay: %lu ms", g_config.init_delay_ms);
  ESP_LOGI(TAG, "  Digit delay: %lu ms", g_config.digit_delay_ms);
  ESP_LOGI(TAG, "  Pulse duration: %lu ms", g_config.pulse_duration_ms);
  ESP_LOGI(TAG, "  Pulse gap: %lu ms", g_config.pulse_gap_ms);
  ESP_LOGI(TAG, "  Long pulse: %lu ms", g_config.long_pulse_ms);
  ESP_LOGI(TAG, "  PIN attempt delay: %lu ms", g_config.pin_attempt_delay_ms);

  // Initialize GPIO
  ESP_ERROR_CHECK(gpio_control_init());

  // Initialize PIN brute force
  ESP_ERROR_CHECK(pin_brute_force_init());

  // Initialize SML parser
  ESP_ERROR_CHECK(sml_parser_init());

  // Initialize web server
  ESP_ERROR_CHECK(web_server_init());

  // Initialize and Start WiFi (Mode STA)
  wifi_init_and_start();

  // Start captive portal for WiFi configuration only if no credentials are stored
  if (!wifi_credentials_configured()) {
    captive_portal_start();
  }

  // Create tasks
  ESP_LOGI(TAG, "Creating FreeRTOS tasks...");

  // Task 1: PIN Brute Force (Priority 5)
  xTaskCreate(pin_brute_force_task, "pin_brute_force", 4096, NULL, 5, NULL);

  // Task 2: SML Parser (Priority 6 - higher, time-sensitive)
  xTaskCreate(sml_parser_task, "sml_parser", 8192, NULL, 6, NULL);

  ESP_LOGI(TAG, "System initialized successfully!");
  ESP_LOGI(TAG, "Access web interface at: http://<device-ip>/");
  ESP_LOGI(TAG, "Use /api/start to begin brute force");

  // Main loop - status monitoring
  while (1) {
    vTaskDelay(pdMS_TO_TICKS(10000));

    pin_state_t state;
    if (pin_brute_force_get_state(&state)) {
      if (state.is_running) {
        ESP_LOGI(TAG, "Status: PIN %04d, Attempts: %d, %s", state.current_pin,
                 state.attempt_count, state.status_message);
      }
    }
  }
}
