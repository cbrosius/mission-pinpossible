# Fix Plan: Common Code Issues

This document outlines the plan to fix all identified issues in the Mission PINpossible codebase.

## Overview

| Priority | Count |
|----------|-------|
| 🔴 Critical | 3 |
| 🟠 Moderate | 4 |
| 🟡 Minor | 3 |
| **Total** | **10** |

---

## 🔴 Critical Issues

### 1. DNS Server Blocking Socket Without Proper Shutdown

**File:** [`main/dns_server.c`](main/dns_server.c)  
**Lines:** 51-52, 101-104

**Problem:**
The `recvfrom()` call blocks indefinitely. When `dns_server_stop()` is called, it sets `dns_running = false` but the task remains blocked in `recvfrom()`.

**Solution:**
Set the socket to non-blocking mode using `fcntl()` and use `select()` with a timeout to periodically check the `dns_running` flag.

**Changes:**
```c
// Add after socket creation
int flags = fcntl(dns_socket, F_GETFL, 0);
fcntl(dns_socket, F_SETFL, flags | O_NONBLOCK);

// In the main loop, use select() with timeout
fd_set read_fds;
struct timeval tv;
tv.tv_sec = 0;
tv.tv_usec = 100000; // 100ms timeout

FD_ZERO(&read_fds);
FD_SET(dns_socket, &read_fds);

int sel_result = select(dns_socket + 1, &read_fds, NULL, NULL, &tv);
if (sel_result > 0 && FD_ISSET(dns_socket, &read_fds)) {
    int len = recvfrom(dns_socket, rx_buffer, sizeof(rx_buffer), 0, ...);
    // ... process packet
}
```

---

### 2. Task Creation Not Verified

**File:** [`main/dns_server.c`](main/dns_server.c)  
**Line:** 97

**Problem:**
`xTaskCreate()` can fail due to insufficient memory, but `dns_server_start()` always returns `true`.

**Solution:**
Check the return value of `xTaskCreate()` and return appropriate status.

**Changes:**
```c
bool dns_server_start(void) {
    if (dns_running) return true;
    BaseType_t ret = xTaskCreate(dns_server_task, "dns_server", 4096, NULL, 5, NULL);
    return ret == pdPASS;
}
```

---

### 3. Unsafe strcpy() Usage

**File:** [`main/config.c`](main/config.c)  
**Lines:** 30-31

**Problem:**
Using `strcpy()` can cause buffer overflows if source string is larger than destination.

**Solution:**
Replace with `strncpy()` and ensure null-termination.

**Changes:**
```c
strncpy(config->wifi_ssid, WIFI_SSID_DEFAULT, sizeof(config->wifi_ssid) - 1);
config->wifi_ssid[sizeof(config->wifi_ssid) - 1] = '\0';
strncpy(config->wifi_password, WIFI_PASSWORD_DEFAULT, sizeof(config->wifi_password) - 1);
config->wifi_password[sizeof(config->wifi_password) - 1] = '\0';
```

---

## 🟠 Moderate Issues

### 4. ESP_ERROR_CHECK in HTTP Handler

**File:** [`main/captive_portal.c`](main/captive_portal.c)  
**Line:** 205

**Problem:**
`ESP_ERROR_CHECK` aborts the program on error. HTTP handlers should return error responses instead.

**Solution:**
Replace with explicit error checking and return HTTP error response.

**Changes:**
```c
esp_err_t ret = esp_wifi_scan_start(&scan_config, true);
if (ret != ESP_OK) {
    ESP_LOGE(TAG, "WiFi scan failed: %s", esp_err_to_name(ret));
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "WiFi scan failed");
    return ESP_FAIL;
}
```

---

### 5. Race Condition on Global Config

**File:** [`main/main.c`](main/main.c), [`main/config.h`](main/config.h)  
**Line:** 33

**Problem:**
`g_config` is accessed from multiple tasks without mutex protection.

**Solution:**
Add a FreeRTOS mutex/semaphore for config access.

**Changes:**
- Add `SemaphoreHandle_t config_mutex;` to config module
- Create mutex in `config_init()`
- Wrap all config accesses with `xSemaphoreTake()`/`xSemaphoreGive()`
- Add `config_lock()` and `config_unlock()` helper functions

---

### 6. Small HTTP Buffer Sizes

**File:** [`main/web_server.c`](main/web_server.c) line 77, [`main/captive_portal.c`](main/captive_portal.c) line 138

**Problem:**
Buffers may be too small for large requests, leading to truncation.

**Solution:**
- Increase buffer sizes to 1024 bytes
- Add proper content length validation
- Handle partial reads with loop

**Changes:**
```c
char buf[1024];
int remaining = req->content_len;
if (remaining > sizeof(buf) - 1) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Content too long");
    return ESP_FAIL;
}
```

---

### 7. Invalid Catch-All URI Wildcard

**File:** [`main/captive_portal.c`](main/captive_portal.c)  
**Lines:** 459-465

**Problem:**
The `/*` wildcard is not supported by `esp_http_server`. It only matches the literal path `/*`.

**Solution:**
Remove the catch-all handler as it doesn't work as intended. The DNS server already redirects all traffic to the captive portal.

**Changes:**
Remove lines 459-466 (the catch-all URI registration).

---

## 🟡 Minor Issues

### 8. Missing Null-Termination After strncpy

**File:** [`main/main.c`](main/main.c)  
**Lines:** 119-122

**Problem:**
`strncpy()` doesn't guarantee null-termination if source >= dest size.

**Solution:**
Add explicit null-termination.

**Changes:**
```c
strncpy((char *)wifi_config.sta.ssid, g_config.wifi_ssid, sizeof(wifi_config.sta.ssid) - 1);
wifi_config.sta.ssid[sizeof(wifi_config.sta.ssid) - 1] = '\0';
strncpy((char *)wifi_config.sta.password, g_config.wifi_password, sizeof(wifi_config.sta.password) - 1);
wifi_config.sta.password[sizeof(wifi_config.sta.password) - 1] = '\0';
```

---

### 9. Task Handle Not Stored

**File:** [`main/gpio_control.c`](main/gpio_control.c)  
**Line:** 71

**Problem:**
Task handle is discarded, preventing clean task management.

**Solution:**
Store the task handle in a static variable.

**Changes:**
```c
static TaskHandle_t factory_reset_task_handle = NULL;
// ...
xTaskCreate(factory_reset_task, "factory_reset_task", 2048, NULL, 10, &factory_reset_task_handle);
```

---

### 10. Config Modified Without Persistence

**File:** [`main/web_server.c`](main/web_server.c)  
**Line:** 93

**Problem:**
`end_pin` is modified in `/api/start` handler but not saved to NVS.

**Solution:**
Either save the config after modification or document that `end_pin` in `/api/start` is transient.

**Changes:**
Add comment documenting the transient behavior:
```c
// Note: end_pin change is transient for this session only
// Use /api/config to persist changes
g_config.end_pin = (uint16_t)end_item->valueint;
```

---

## Implementation Order

1. **Critical #3** - Fix `strcpy()` in config.c (simplest, high impact)
2. **Critical #2** - Verify task creation in dns_server.c
3. **Critical #1** - Fix DNS server blocking socket
4. **Moderate #4** - Fix ESP_ERROR_CHECK in HTTP handler
5. **Moderate #7** - Remove invalid catch-all URI
6. **Minor #8** - Add null-termination in main.c
7. **Minor #9** - Store task handle
8. **Minor #10** - Document transient config behavior
9. **Moderate #6** - Increase HTTP buffer sizes
10. **Moderate #5** - Add mutex for config access (most complex)

---

## Files to Modify

| File | Issues |
|------|--------|
| `main/dns_server.c` | #1, #2 |
| `main/config.c` | #3 |
| `main/config.h` | #5 |
| `main/captive_portal.c` | #4, #6, #7 |
| `main/web_server.c` | #6, #10 |
| `main/main.c` | #8 |
| `main/gpio_control.c` | #9 |

---

## Testing Recommendations

After implementing fixes:

1. **DNS Server:** Test captive portal startup/shutdown cycles
2. **Config:** Test concurrent config access from multiple HTTP requests
3. **HTTP Handlers:** Test with oversized request bodies
4. **WiFi Scan:** Test with WiFi radio in various states
