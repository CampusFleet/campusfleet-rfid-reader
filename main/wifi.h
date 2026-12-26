/*
 * Bus Wi-Fi (station only). Credentials come from the setup link and live in config (NVS), not in the
 * Wi-Fi driver's own storage. Reconnects on its own with back-off while credentials are saved.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "cf_msg.h"

esp_err_t wifi_init(void);
/* Connect with the saved credentials and keep reconnecting. */
void wifi_use_saved(void);
/* Try these credentials now (blocks up to timeout_ms). Returns a CF_WIFI_* status; fills rssi and ip when connected. */
uint8_t wifi_test(const char *ssid, const char *password, int timeout_ms, int8_t *rssi, uint8_t ip[4]);
/* Nearby networks, strongest first, duplicates removed. Blocks ~3 s. */
int wifi_scan(cf_wifi_ap_t *out, int max);
bool wifi_connected(void);
int8_t wifi_rssi(void);
void wifi_stop(void);
