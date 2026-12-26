#include "wifi.h"

#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "clock.h"
#include "config.h"

static const char *TAG = "wifi";

#define CONNECTED_BIT BIT0
#define FAILED_BIT BIT1

static EventGroupHandle_t s_events;
static esp_timer_handle_t s_retry_timer;
static volatile bool s_auto;
static volatile bool s_testing;
static volatile uint8_t s_last_reason;
static volatile uint32_t s_ip;
static int s_backoff_ms = 1000;

static void retry_cb(void *arg)
{
    (void)arg;
    if (s_auto && !s_testing) esp_wifi_connect();
}

static void schedule_retry(void)
{
    esp_timer_stop(s_retry_timer);
    esp_timer_start_once(s_retry_timer, (uint64_t)s_backoff_ms * 1000);
    s_backoff_ms = s_backoff_ms >= 30000 ? 30000 : s_backoff_ms * 2;
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        s_last_reason = d->reason;
        s_ip = 0;
        xEventGroupClearBits(s_events, CONNECTED_BIT);
        xEventGroupSetBits(s_events, FAILED_BIT);
        if (s_auto && !s_testing) schedule_retry();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        s_ip = e->ip_info.ip.addr;
        s_backoff_ms = 1000;
        xEventGroupSetBits(s_events, CONNECTED_BIT);
        clock_network_up();
        ESP_LOGI(TAG, "Connected, IP " IPSTR, IP2STR(&e->ip_info.ip));
    }
}

esp_err_t wifi_init(void)
{
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL, NULL));
    const esp_timer_create_args_t t = {.callback = retry_cb, .name = "wifi_retry"};
    ESP_ERROR_CHECK(esp_timer_create(&t, &s_retry_timer));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    /* Starting the radio also makes esp_fill_random() a true random source (identity keys). */
    return esp_wifi_start();
}

static void apply(const char *ssid, const char *password)
{
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, ssid, sizeof wc.sta.ssid);
    strlcpy((char *)wc.sta.password, password, sizeof wc.sta.password);
    /* Phone hotspots and bus routers: WPA2 or WPA3 (transition mode), or open. */
    wc.sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    esp_wifi_set_config(WIFI_IF_STA, &wc);
}

void wifi_use_saved(void)
{
    reader_config_t c;
    config_get(&c);
    if (!c.ssid[0]) {
        memset(&c, 0, sizeof c);
        return;
    }
    s_auto = false;
    esp_wifi_disconnect();
    apply(c.ssid, c.password);
    memset(&c, 0, sizeof c);
    s_auto = true;
    s_backoff_ms = 1000;
    esp_wifi_connect();
}

static uint8_t status_of_reason(uint8_t reason)
{
    switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        return CF_WIFI_NOT_FOUND;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
        return CF_WIFI_WRONG_PASSWORD;
    default:
        return CF_WIFI_FAILED;
    }
}

uint8_t wifi_test(const char *ssid, const char *password, int timeout_ms, int8_t *rssi, uint8_t ip[4])
{
    s_testing = true;
    s_auto = false;
    esp_timer_stop(s_retry_timer);
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(200));
    apply(ssid, password);
    uint8_t status = CF_WIFI_TIMEOUT;
    int64_t until = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    /* Two tries: a phone hotspot often refuses the first association right after it wakes up. */
    for (int attempt = 0; attempt < 2; attempt++) {
        int64_t left_ms = (until - esp_timer_get_time()) / 1000;
        if (left_ms <= 500) break;
        xEventGroupClearBits(s_events, CONNECTED_BIT | FAILED_BIT);
        esp_wifi_connect();
        EventBits_t bits = xEventGroupWaitBits(s_events, CONNECTED_BIT | FAILED_BIT, pdFALSE, pdFALSE, pdMS_TO_TICKS(left_ms));
        if (bits & CONNECTED_BIT) {
            status = CF_WIFI_CONNECTED;
            break;
        }
        if (bits & FAILED_BIT) {
            status = status_of_reason(s_last_reason);
            if (status == CF_WIFI_NOT_FOUND) break;
        }
    }
    *rssi = 0;
    memset(ip, 0, 4);
    if (status == CF_WIFI_CONNECTED) {
        *rssi = wifi_rssi();
        uint32_t a = s_ip;
        memcpy(ip, &a, 4);
    }
    s_testing = false;
    return status;
}

int wifi_scan(cf_wifi_ap_t *out, int max)
{
    bool was_auto = s_auto;
    s_auto = false; /* a scan while connecting fails with "busy" */
    esp_timer_stop(s_retry_timer);
    wifi_scan_config_t sc = {.show_hidden = false};
    int n = 0;
    if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
        uint16_t count = 20;
        wifi_ap_record_t recs[20];
        if (esp_wifi_scan_get_ap_records(&count, recs) == ESP_OK) {
            /* Records come sorted by signal; keep the first record of each name. */
            for (int i = 0; i < count && n < max; i++) {
                const char *name = (const char *)recs[i].ssid;
                if (!name[0]) continue;
                bool dup = false;
                for (int j = 0; j < n; j++) dup = dup || strcmp(out[j].ssid, name) == 0;
                if (dup) continue;
                strlcpy(out[n].ssid, name, sizeof out[n].ssid);
                out[n].rssi = recs[i].rssi;
                out[n].secure = recs[i].authmode != WIFI_AUTH_OPEN;
                n++;
            }
        }
    }
    s_auto = was_auto;
    if (s_auto && !wifi_connected()) esp_wifi_connect();
    return n;
}

bool wifi_connected(void)
{
    return (xEventGroupGetBits(s_events) & CONNECTED_BIT) != 0;
}

int8_t wifi_rssi(void)
{
    wifi_ap_record_t ap;
    if (!wifi_connected() || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return 0;
    return ap.rssi;
}

void wifi_stop(void)
{
    s_auto = false;
    esp_timer_stop(s_retry_timer);
    esp_wifi_disconnect();
}
