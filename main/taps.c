#include "taps.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

static const char *TAG = "taps";
static const char *NS = "cf_taps";

typedef struct {
    uint32_t version;
    uint32_t next_seq;
    uint32_t count;
    tap_t items[TAPS_MAX];
} store_t;

static store_t s_store;
static SemaphoreHandle_t s_lock;

static esp_err_t persist(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    size_t len = offsetof(store_t, items) + s_store.count * sizeof(tap_t);
    err = nvs_set_blob(h, "q", &s_store, len);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) ESP_LOGW(TAG, "Could not save the tap queue: %s", esp_err_to_name(err));
    return err;
}

esp_err_t taps_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    memset(&s_store, 0, sizeof s_store);
    s_store.version = 1;
    s_store.next_seq = 1;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return ESP_OK;
    size_t len = sizeof s_store;
    esp_err_t err = nvs_get_blob(h, "q", &s_store, &len);
    nvs_close(h);
    bool ok = err == ESP_OK && s_store.version == 1 && s_store.count <= TAPS_MAX && len == offsetof(store_t, items) + s_store.count * sizeof(tap_t);
    if (!ok) {
        memset(&s_store, 0, sizeof s_store);
        s_store.version = 1;
        s_store.next_seq = 1;
        return ESP_OK;
    }
    /* Taps from an earlier boot without a time can never get one: drop them. */
    uint32_t kept = 0;
    for (uint32_t i = 0; i < s_store.count; i++) {
        if (s_store.items[i].at_ms) s_store.items[kept++] = s_store.items[i];
    }
    if (kept != s_store.count) {
        ESP_LOGW(TAG, "Dropped %lu taps without a time", (unsigned long)(s_store.count - kept));
        s_store.count = kept;
        persist();
    }
    if (s_store.count) ESP_LOGI(TAG, "%lu taps waiting to be sent", (unsigned long)s_store.count);
    return ESP_OK;
}

esp_err_t taps_add(const uint8_t *uid, uint8_t uid_len, uint64_t at_ms, uint64_t uptime_ms, uint32_t *seq_out)
{
    if (uid_len < 4 || uid_len > CF_UID_MAX) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_store.count == TAPS_MAX) {
        memmove(&s_store.items[0], &s_store.items[1], (TAPS_MAX - 1) * sizeof(tap_t));
        s_store.count--;
        ESP_LOGW(TAG, "Queue full: dropped the oldest tap");
    }
    tap_t *t = &s_store.items[s_store.count++];
    memset(t, 0, sizeof *t);
    t->seq = s_store.next_seq++;
    t->at_ms = at_ms;
    t->boot_ms = uptime_ms ? uptime_ms : 1;
    memcpy(t->uid, uid, uid_len);
    t->uid_len = uid_len;
    if (seq_out) *seq_out = t->seq;
    esp_err_t err = persist();
    xSemaphoreGive(s_lock);
    return err;
}

int taps_peek(tap_t *out, int max)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = 0;
    for (uint32_t i = 0; i < s_store.count && n < max; i++) {
        if (s_store.items[i].at_ms) out[n++] = s_store.items[i];
    }
    xSemaphoreGive(s_lock);
    return n;
}

void taps_remove(const uint32_t *seqs, int count)
{
    if (count <= 0) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint32_t kept = 0;
    for (uint32_t i = 0; i < s_store.count; i++) {
        bool drop = false;
        for (int j = 0; j < count && !drop; j++) drop = s_store.items[i].seq == seqs[j];
        if (!drop) s_store.items[kept++] = s_store.items[i];
    }
    bool changed = kept != s_store.count;
    s_store.count = kept;
    if (changed) persist();
    xSemaphoreGive(s_lock);
}

void taps_fix_times(uint64_t now_ms, uint64_t uptime_ms)
{
    if (!now_ms) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool changed = false;
    for (uint32_t i = 0; i < s_store.count; i++) {
        tap_t *t = &s_store.items[i];
        if (t->at_ms == 0 && t->boot_ms && t->boot_ms <= uptime_ms) {
            t->at_ms = now_ms - (uptime_ms - t->boot_ms);
            changed = true;
        }
    }
    if (changed) persist();
    xSemaphoreGive(s_lock);
}

int taps_count(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = (int)s_store.count;
    xSemaphoreGive(s_lock);
    return n;
}

esp_err_t taps_clear(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_store.count = 0;
    esp_err_t err = persist();
    xSemaphoreGive(s_lock);
    return err;
}
