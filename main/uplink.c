#include "uplink.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "cf_bytes.h"
#include "cf_crypto.h"
#include "cf_outcome.h"
#include "clock.h"
#include "config.h"
#include "feedback.h"
#include "identity.h"
#include "reader.h"
#include "taps.h"
#include "wifi.h"

static const char *TAG = "uplink";

#define PATH "/api/telematics/rfid"
#define BATCH_MAX 20
#define HEARTBEAT_MS 30000
#define FRESH_TAP_MS 15000 /* feedback only for taps the rider is still standing at */
#define RESPONSE_MAX 4096

static TaskHandle_t s_task;
static volatile bool s_restart;
static volatile uint16_t s_last_code;
static volatile uint64_t s_last_at_ms; /* uptime of the last answer */
static volatile uint64_t s_last_ok_ms; /* uptime of the last accepted report */

typedef struct {
    char *buf;
    int len;
} response_t;

static esp_err_t on_http(esp_http_client_event_t *e)
{
    response_t *r = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_DATA && r && e->data_len > 0) {
        int room = RESPONSE_MAX - 1 - r->len;
        int n = e->data_len < room ? e->data_len : room;
        if (n > 0) {
            memcpy(r->buf + r->len, e->data, n);
            r->len += n;
        }
    }
    return ESP_OK;
}

void uplink_notify(void)
{
    if (s_task) xTaskNotifyGive(s_task);
}

void uplink_restart(void)
{
    s_restart = true;
    uplink_notify();
}

uint16_t uplink_last_code(void)
{
    return s_last_code;
}

uint32_t uplink_last_age_s(void)
{
    if (!s_last_at_ms) return UINT32_MAX;
    return (uint32_t)((clock_uptime_ms() - s_last_at_ms) / 1000);
}

bool uplink_server_ok(void)
{
    return s_last_ok_ms && clock_uptime_ms() - s_last_ok_ms < 120000;
}

/* {"firmware":"1.0.0","uptimeS":12,"rssi":-60,"queueDepth":1,"readerOk":true,"taps":[{"seq":1,"uid":"2184F51D","at":1798...}]} */
static int build_body(char *out, size_t cap, const tap_t *taps, int n)
{
    int len = snprintf(out, cap, "{\"firmware\":\"%s\",\"uptimeS\":%" PRIu64 ",\"rssi\":%d,\"queueDepth\":%d,\"readerOk\":%s,\"taps\":[",
                       esp_app_get_description()->version, clock_uptime_ms() / 1000, wifi_rssi(), taps_count(), reader_ok() ? "true" : "false");
    for (int i = 0; i < n && len > 0 && (size_t)len < cap; i++) {
        char uid[2 * CF_UID_MAX + 1];
        cf_hex_upper(taps[i].uid, taps[i].uid_len, uid);
        len += snprintf(out + len, cap - len, "%s{\"seq\":%" PRIu32 ",\"uid\":\"%s\",\"at\":%" PRIu64 "}", i ? "," : "", taps[i].seq, uid, taps[i].at_ms);
    }
    if (len > 0 && (size_t)len < cap) len += snprintf(out + len, cap - len, "]}");
    return (len > 0 && (size_t)len < cap) ? len : -1;
}

static feedback_t feedback_for(const char *outcome)
{
    switch (cf_outcome_feedback(outcome)) {
    case CF_OUTCOME_FEEDBACK_OK:
        return FEEDBACK_OK;
    case CF_OUTCOME_FEEDBACK_ALREADY:
        return FEEDBACK_ALREADY;
    default:
        return FEEDBACK_REFUSED;
    }
}

/*
 * One signed report. Returns the HTTP status (0 = no answer) and the error `code` of a refusal
 * ("CLOCK", "REVOKED", …); removes the taps the server answered for.
 */
static int send_report(esp_http_client_handle_t *client, const reader_config_t *c, const tap_t *taps, int n, char *code, size_t code_cap)
{
    code[0] = '\0';
    static char body[2048];
    static char resp_buf[RESPONSE_MAX];
    int body_len = build_body(body, sizeof body, taps, n);
    if (body_len < 0) return 0;

    char url[CF_API_BASE_MAX + sizeof PATH];
    snprintf(url, sizeof url, "%s%s", c->api_base, PATH);
    response_t resp = {.buf = resp_buf, .len = 0};
    if (!*client) {
        esp_http_client_config_t hc = {
            .url = url,
            .method = HTTP_METHOD_POST,
            .timeout_ms = 10000,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .keep_alive_enable = true,
            .event_handler = on_http,
            .buffer_size = 2048,
            .buffer_size_tx = 1024,
        };
        *client = esp_http_client_init(&hc);
        if (!*client) return 0;
    }
    esp_http_client_set_url(*client, url);
    esp_http_client_set_method(*client, HTTP_METHOD_POST);
    esp_http_client_set_user_data(*client, &resp);

    char key_text[65], ts[24], nonce[33], sig[65];
    uint8_t nonce_bytes[16];
    identity_rng(NULL, nonce_bytes, sizeof nonce_bytes);
    cf_hex_lower(nonce_bytes, sizeof nonce_bytes, nonce);
    snprintf(ts, sizeof ts, "%" PRIu64, clock_now_ms() / 1000);
    cf_device_key_text(c->device_key, key_text);
    int rc = cf_request_signature(key_text, ts, nonce, "POST", PATH, (const uint8_t *)body, (size_t)body_len, sig);
    cf_wipe(key_text, sizeof key_text);
    if (rc != CF_CRYPTO_OK) return 0;

    esp_http_client_set_header(*client, "Content-Type", "application/json");
    esp_http_client_set_header(*client, "X-CF-Device", identity_mac_text());
    esp_http_client_set_header(*client, "X-CF-Timestamp", ts);
    esp_http_client_set_header(*client, "X-CF-Nonce", nonce);
    esp_http_client_set_header(*client, "X-CF-Signature", sig);
    esp_http_client_set_post_field(*client, body, body_len);

    esp_err_t err = esp_http_client_perform(*client);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Report failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(*client);
        *client = NULL;
        return 0;
    }
    int status = esp_http_client_get_status_code(*client);
    resp_buf[resp.len] = '\0';
    s_last_code = (uint16_t)status;
    s_last_at_ms = clock_uptime_ms();

    cJSON *root = cJSON_Parse(resp_buf);
    const cJSON *server_time = root ? cJSON_GetObjectItemCaseSensitive(root, "serverTime") : NULL;
    if (cJSON_IsNumber(server_time)) clock_set_ms((uint64_t)server_time->valuedouble);

    if (status == 200) {
        s_last_ok_ms = s_last_at_ms;
        uint32_t done[BATCH_MAX];
        int done_n = 0;
        uint64_t now = clock_now_ms();
        const cJSON *results = cJSON_GetObjectItemCaseSensitive(root, "results");
        const cJSON *r;
        cJSON_ArrayForEach(r, results)
        {
            const cJSON *seq = cJSON_GetObjectItemCaseSensitive(r, "seq");
            const cJSON *outcome = cJSON_GetObjectItemCaseSensitive(r, "outcome");
            if (!cJSON_IsNumber(seq) || !cJSON_IsString(outcome)) continue;
            /* ERROR = the server could not decide now: keep the tap and send it again later. */
            if (!strcmp(outcome->valuestring, "ERROR")) continue;
            for (int i = 0; i < n; i++) {
                if (taps[i].seq != (uint32_t)seq->valuedouble || done_n >= BATCH_MAX) continue;
                done[done_n++] = taps[i].seq;
                if (now && now - taps[i].at_ms < FRESH_TAP_MS) feedback_play(feedback_for(outcome->valuestring));
                ESP_LOGI(TAG, "Tap %" PRIu32 ": %s", taps[i].seq, outcome->valuestring);
            }
        }
        taps_remove(done, done_n);
    } else {
        const cJSON *c_code = root ? cJSON_GetObjectItemCaseSensitive(root, "code") : NULL;
        if (cJSON_IsString(c_code)) strlcpy(code, c_code->valuestring, code_cap);
        ESP_LOGW(TAG, "Server answered %d %s", status, code);
    }
    cJSON_Delete(root);
    return status;
}

static void task(void *arg)
{
    (void)arg;
    esp_http_client_handle_t client = NULL;
    uint64_t last_report = 0;
    uint32_t backoff_ms = 0;
    tap_t batch[BATCH_MAX];
    for (;;) {
        uint32_t wait = backoff_ms ? backoff_ms : 2000;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait));
        if (s_restart) {
            /* New key or Wi-Fi: forget the back-off and report soon (the setup screen confirms the key first). */
            s_restart = false;
            backoff_ms = 0;
            last_report = 0;
            vTaskDelay(pdMS_TO_TICKS(3000));
        }
        if (!config_is_set_up() || !wifi_connected()) continue;
        uint64_t up = clock_uptime_ms();
        taps_fix_times(clock_now_ms(), up);
        int n = taps_peek(batch, BATCH_MAX);
        bool heartbeat_due = !last_report || up - last_report >= HEARTBEAT_MS;
        if (n == 0 && !heartbeat_due) {
            backoff_ms = 0;
            continue;
        }
        reader_config_t c;
        config_get(&c);
        char code[24];
        int status = send_report(&client, &c, batch, n, code, sizeof code);
        cf_wipe(&c, sizeof c);
        last_report = clock_uptime_ms();
        if (status == 200) {
            backoff_ms = 0;
            if (taps_peek(batch, 1) > 0) xTaskNotifyGive(s_task); /* more queued: send the next batch now */
        } else if (status == 401 && !strcmp(code, "CLOCK") && clock_valid() && backoff_ms < 5000) {
            backoff_ms = 5000; /* the clock was just set from serverTime: sign again soon */
        } else if (status == 401 || status == 403) {
            /*
             * Removed or replaced reader, or a key the server does not accept (yet: right after a setup the server
             * accepts the new key once the setup screen confirms it). Ask less and less often, up to every 10 minutes.
             */
            backoff_ms = backoff_ms < 5000 ? 5000 : (backoff_ms >= 600000 ? 600000 : backoff_ms * 2);
        } else {
            backoff_ms = backoff_ms ? (backoff_ms >= 60000 ? 60000 : backoff_ms * 2) : 5000;
        }
    }
}

void uplink_start(void)
{
    xTaskCreate(task, "uplink", 8192, NULL, 5, &s_task);
}
