#include "config.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include "cf_crypto.h"

static const char *TAG = "config";
static const char *NS = "cf";

static reader_config_t s_cfg;
static SemaphoreHandle_t s_lock;

static void read_str(nvs_handle_t h, const char *key, char *out, size_t cap)
{
    size_t len = cap;
    if (nvs_get_str(h, key, out, &len) != ESP_OK) out[0] = '\0';
}

esp_err_t config_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    memset(&s_cfg, 0, sizeof s_cfg);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK; /* first boot */
    if (err != ESP_OK) return err;
    size_t key_len = sizeof s_cfg.device_key;
    bool has_key = nvs_get_blob(h, "dkey", s_cfg.device_key, &key_len) == ESP_OK && key_len == sizeof s_cfg.device_key;
    nvs_get_u32(h, "kver", &s_cfg.key_version);
    nvs_get_u32(h, "bus", &s_cfg.bus_id);
    read_str(h, "busno", s_cfg.bus_number, sizeof s_cfg.bus_number);
    read_str(h, "api", s_cfg.api_base, sizeof s_cfg.api_base);
    read_str(h, "ssid", s_cfg.ssid, sizeof s_cfg.ssid);
    read_str(h, "pass", s_cfg.password, sizeof s_cfg.password);
    nvs_close(h);
    s_cfg.set_up = has_key && s_cfg.key_version > 0 && s_cfg.bus_id > 0 && s_cfg.api_base[0];
    ESP_LOGI(TAG, "%s, Wi-Fi %s", s_cfg.set_up ? "set up" : "not set up", s_cfg.ssid[0] ? "saved" : "not saved");
    return ESP_OK;
}

void config_get(reader_config_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_cfg;
    xSemaphoreGive(s_lock);
}

bool config_is_set_up(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool v = s_cfg.set_up;
    xSemaphoreGive(s_lock);
    return v;
}

bool config_has_wifi(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool v = s_cfg.ssid[0] != '\0';
    xSemaphoreGive(s_lock);
    return v;
}

esp_err_t config_save_setup(const cf_envelope_t *e)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "dkey", e->device_key, CF_KEY_LEN);
    if (err == ESP_OK) err = nvs_set_u32(h, "kver", e->key_version);
    if (err == ESP_OK) err = nvs_set_u32(h, "bus", e->bus_id);
    if (err == ESP_OK) err = nvs_set_str(h, "busno", e->bus_number);
    if (err == ESP_OK) err = nvs_set_str(h, "api", e->api_base);
    /* One commit: the key and the bus are saved together or not at all. */
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return err;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_cfg.device_key, e->device_key, CF_KEY_LEN);
    s_cfg.key_version = e->key_version;
    s_cfg.bus_id = e->bus_id;
    strlcpy(s_cfg.bus_number, e->bus_number, sizeof s_cfg.bus_number);
    strlcpy(s_cfg.api_base, e->api_base, sizeof s_cfg.api_base);
    s_cfg.set_up = true;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "Set up for Bus %s (key version %lu)", e->bus_number, (unsigned long)e->key_version);
    return ESP_OK;
}

esp_err_t config_save_wifi(const char *ssid, const char *password)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, "ssid", ssid);
    if (err == ESP_OK) err = nvs_set_str(h, "pass", password);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return err;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strlcpy(s_cfg.ssid, ssid, sizeof s_cfg.ssid);
    strlcpy(s_cfg.password, password, sizeof s_cfg.password);
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t config_forget(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_erase_all(h);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    } else if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cf_wipe(&s_cfg, sizeof s_cfg);
    xSemaphoreGive(s_lock);
    return err;
}
