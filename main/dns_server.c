#include "dns_server.h"
#include "esp_log.h"
#include "lwip/sockets.h"
#include "lwip/err.h"
#include "lwip/sys.h"
#include "freertos/task.h"
#include <string.h>
#include <errno.h>

static const char *TAG = "DNS_SERVER";
static int dns_socket = -1;
static bool dns_running = false;
static TaskHandle_t dns_task_handle = NULL;

#define DNS_PORT 53
#define DNS_MAX_PACKET_SIZE 512
#define DNS_SELECT_TIMEOUT_MS 100

typedef struct __attribute__((packed)) {
    uint16_t id;
    uint16_t flags;
    uint16_t qd_count;
    uint16_t an_count;
    uint16_t ns_count;
    uint16_t ar_count;
} dns_header_t;

static void dns_server_task(void *pvParameters) {
    uint8_t rx_buffer[DNS_MAX_PACKET_SIZE];
    uint8_t tx_buffer[DNS_MAX_PACKET_SIZE];
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_addr_len = sizeof(client_addr);

    dns_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (dns_socket < 0) {
        ESP_LOGE(TAG, "Unable to create socket: errno %d", errno);
        dns_running = false;
        vTaskDelete(NULL);
        return;
    }

    // Set socket to non-blocking mode
    int flags = fcntl(dns_socket, F_GETFL, 0);
    if (flags == -1 || fcntl(dns_socket, F_SETFL, flags | O_NONBLOCK) == -1) {
        ESP_LOGE(TAG, "Failed to set non-blocking mode: errno %d", errno);
        close(dns_socket);
        dns_socket = -1;
        dns_running = false;
        vTaskDelete(NULL);
        return;
    }

    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(DNS_PORT);

    if (bind(dns_socket, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        ESP_LOGE(TAG, "Socket unable to bind: errno %d", errno);
        close(dns_socket);
        dns_socket = -1;
        dns_running = false;
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "DNS Server listening on port %d", DNS_PORT);
    dns_running = true;

    while (dns_running) {
        // Use select() with timeout to allow checking dns_running periodically
        fd_set read_fds;
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = DNS_SELECT_TIMEOUT_MS * 1000;

        FD_ZERO(&read_fds);
        FD_SET(dns_socket, &read_fds);

        int sel_result = select(dns_socket + 1, &read_fds, NULL, NULL, &tv);
        if (sel_result < 0) {
            if (dns_running) {
                ESP_LOGE(TAG, "select failed: errno %d", errno);
            }
            break;
        }

        if (sel_result == 0) {
            // Timeout - check dns_running and continue
            continue;
        }

        if (!FD_ISSET(dns_socket, &read_fds)) {
            continue;
        }

        int len = recvfrom(dns_socket, rx_buffer, sizeof(rx_buffer), 0, 
                          (struct sockaddr *)&client_addr, &client_addr_len);
        if (len < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue; // No data available
            }
            if (dns_running) {
                ESP_LOGE(TAG, "recvfrom failed: errno %d", errno);
            }
            break;
        }

        if (len < sizeof(dns_header_t)) continue;

        dns_header_t *header = (dns_header_t *)rx_buffer;
        
        // Prepare response
        memcpy(tx_buffer, rx_buffer, len);
        dns_header_t *resp_header = (dns_header_t *)tx_buffer;
        resp_header->flags = htons(0x8400); // Response, Authoritative
        resp_header->an_count = resp_header->qd_count;

        int tx_len = len;
        uint8_t *answer_ptr = tx_buffer + tx_len;

        // Simple answer: redirect everything to 192.168.4.1 (ESP32 AP default)
        // This repeats the question and adds a 16-byte answer record
        for (int i = 0; i < ntohs(header->qd_count); i++) {
            *answer_ptr++ = 0xc0; // Pointer to domain name
            *answer_ptr++ = 0x0c; // Offset 12 (start of question)
            *answer_ptr++ = 0x00; *answer_ptr++ = 0x01; // Type A
            *answer_ptr++ = 0x00; *answer_ptr++ = 0x01; // Class IN
            *answer_ptr++ = 0x00; *answer_ptr++ = 0x00; // TTL
            *answer_ptr++ = 0x00; *answer_ptr++ = 0x3c; // 60 seconds
            *answer_ptr++ = 0x00; *answer_ptr++ = 0x04; // Data length 4
            *answer_ptr++ = 192; *answer_ptr++ = 168; *answer_ptr++ = 4; *answer_ptr++ = 1; // IP
            tx_len += 16;
        }

        sendto(dns_socket, tx_buffer, tx_len, 0, (struct sockaddr *)&client_addr, client_addr_len);
    }

    if (dns_socket != -1) {
        close(dns_socket);
        dns_socket = -1;
    }
    dns_running = false;
    dns_task_handle = NULL;
    vTaskDelete(NULL);
}

bool dns_server_start(void) {
    if (dns_running) return true;
    
    BaseType_t ret = xTaskCreate(dns_server_task, "dns_server", 4096, NULL, 5, &dns_task_handle);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create DNS server task");
        return false;
    }
    
    // Wait for the task to actually start and set dns_running
    int timeout = 100; // 100 * 10ms = 1 second timeout
    while (!dns_running && timeout-- > 0) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (!dns_running) {
        ESP_LOGE(TAG, "DNS server task failed to start");
        dns_task_handle = NULL;
        return false;
    }
    return true;
}

void dns_server_stop(void) {
    if (!dns_running) return;
    
    dns_running = false;
    
    // With non-blocking socket and select() timeout, the task will exit gracefully
    // Wait for the task to finish
    if (dns_task_handle != NULL) {
        vTaskDelay(pdMS_TO_TICKS(DNS_SELECT_TIMEOUT_MS * 2)); // Wait for task to notice flag and exit
        dns_task_handle = NULL;
    }
}
