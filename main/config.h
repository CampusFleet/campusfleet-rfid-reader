/*
 * Saved settings (NVS namespace "cf"): the device key and bus from the sealed setup, and the bus Wi-Fi.
 * Nothing here is ever printed or sent over the serial link.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "cf_msg.h"

typedef struct {
    bool set_up;
    uint8_t device_key[CF_KEY_LEN];
    uint32_t key_version;
    uint32_t bus_id;
    char bus_number[CF_BUS_NUMBER_MAX + 1];
    char api_base[CF_API_BASE_MAX + 1];
    char ssid[CF_SSID_MAX + 1];
    char password[CF_PASSWORD_MAX + 1];
} reader_config_t;

esp_err_t config_init(void);
/* Copy of the settings (callers wipe the copy when they are done with the key). */
void config_get(reader_config_t *out);
bool config_is_set_up(void);
bool config_has_wifi(void);
esp_err_t config_save_setup(const cf_envelope_t *e);
esp_err_t config_save_wifi(const char *ssid, const char *password);
/* Erases the key, bus and Wi-Fi. */
esp_err_t config_forget(void);
