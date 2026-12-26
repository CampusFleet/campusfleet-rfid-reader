#include "link.h"

#include <string.h>

#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "cf_bytes.h"
#include "cf_crypto.h"
#include "cf_frame.h"
#include "cf_msg.h"
#include "clock.h"
#include "config.h"
#include "identity.h"
#include "reader.h"
#include "taps.h"
#include "uplink.h"
#include "wifi.h"

static const char *TAG = "link";

#define PORT UART_NUM_0
#define SESSION_MS 30000
#define WIFI_TEST_MS 15000

static SemaphoreHandle_t s_tx_lock;
static volatile uint64_t s_session_until;

static void send_frame(uint8_t type, const uint8_t *payload, size_t len)
{
    static char line[CF_FRAME_LINE_CAP];
    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    size_t n = cf_frame_encode(type, payload, len, line, sizeof line);
    /* One write per frame: a log line can come before or after it, never inside it. */
    if (n) uart_write_bytes(PORT, line, n);
    xSemaphoreGive(s_tx_lock);
}

static void send_error(int request_type, uint8_t code, const char *message)
{
    uint8_t p[3 + CF_ERROR_TEXT_MAX];
    size_t n = cf_error_encode(request_type < 0 ? 0 : (uint8_t)request_type, code, message, p, sizeof p);
    send_frame(CF_MSG_ERROR, p, n);
}

bool link_session_active(void)
{
    return clock_uptime_ms() < s_session_until;
}

void link_send_card(const uint8_t *uid, uint8_t uid_len, uint8_t sak, uint16_t atqa)
{
    uint8_t p[4 + CF_UID_MAX];
    size_t n = cf_card_encode(uid, uid_len, sak, atqa, p, sizeof p);
    if (n) send_frame(CF_MSG_CARD, p, n);
}

static uint8_t flags_now(const reader_config_t *c)
{
    uint8_t f = 0;
    if (c->set_up) f |= CF_FLAG_SET_UP;
    if (reader_ok()) f |= CF_FLAG_READER_OK;
    if (c->ssid[0]) f |= CF_FLAG_WIFI_SAVED;
    if (wifi_connected()) f |= CF_FLAG_WIFI_CONNECTED;
    if (clock_valid()) f |= CF_FLAG_CLOCK_VALID;
    if (uplink_server_ok()) f |= CF_FLAG_SERVER_OK;
    return f;
}

static void on_hello(const uint8_t *p, size_t len)
{
    if (len != CF_NONCE_LEN) {
        send_error(CF_MSG_HELLO, CF_ERR_BAD_PAYLOAD, "HELLO needs a 16-byte nonce");
        return;
    }
    reader_config_t c;
    config_get(&c);
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    cf_info_t info = {
        .chip = (uint8_t)chip.model,
        .chip_revision = chip.revision,
        .flags = flags_now(&c),
        .bus_id = c.set_up ? c.bus_id : 0,
        .key_version = c.set_up ? c.key_version : 0,
        .queue_depth = (uint16_t)taps_count(),
        .firmware = esp_app_get_description()->version,
        .bus_number = c.set_up ? c.bus_number : "",
        .ssid = c.ssid,
    };
    identity_mac(info.mac);
    identity_public_key(info.public_key);
    identity_nonce(info.device_nonce);
    memcpy(info.host_nonce, p, CF_NONCE_LEN);
    uint8_t out[CF_FRAME_MAX_PAYLOAD];
    size_t n = cf_info_encode(&info, out, sizeof out);
    cf_wipe(&c, sizeof c);
    if (n) send_frame(CF_MSG_INFO, out, n);
}

static void on_provision(const uint8_t *p, size_t len)
{
    uint64_t started = clock_uptime_ms();
    uint16_t elapsed = 0;
    const uint8_t *env = NULL;
    size_t env_len = 0;
    if (!cf_provision_parse(p, len, &elapsed, &env, &env_len)) {
        send_error(CF_MSG_PROVISION, CF_ERR_BAD_PAYLOAD, "Bad PROVISION");
        return;
    }
    uint8_t pt[CF_FRAME_MAX_PAYLOAD];
    size_t pt_len = 0;
    if (identity_open_envelope(env, env_len, pt, sizeof pt, &pt_len) != CF_CRYPTO_OK) {
        send_error(CF_MSG_PROVISION, CF_ERR_SEAL_INVALID, "The key was not sealed for this board");
        return;
    }
    cf_envelope_t e;
    bool ok = cf_envelope_parse(pt, pt_len, &e);
    cf_wipe(pt, sizeof pt);
    if (!ok) {
        cf_wipe(&e, sizeof e);
        send_error(CF_MSG_PROVISION, CF_ERR_BAD_PAYLOAD, "Bad envelope");
        return;
    }
    uint8_t nonce[CF_NONCE_LEN], mac[CF_MAC_LEN];
    identity_nonce(nonce);
    identity_mac(mac);
    uint8_t diff = 0;
    for (int i = 0; i < CF_NONCE_LEN; i++) diff |= nonce[i] ^ e.device_nonce[i];
    if (diff) {
        cf_wipe(&e, sizeof e);
        send_error(CF_MSG_PROVISION, CF_ERR_NONCE_MISMATCH, "Made for an earlier connection");
        return;
    }
    if (memcmp(mac, e.mac, CF_MAC_LEN) != 0) {
        cf_wipe(&e, sizeof e);
        send_error(CF_MSG_PROVISION, CF_ERR_WRONG_DEVICE, "Made for another board");
        return;
    }
    reader_config_t before;
    config_get(&before);
    bool same_bus = before.set_up && before.bus_id == e.bus_id;
    cf_wipe(&before, sizeof before);
    if (config_save_setup(&e) != ESP_OK) {
        cf_wipe(&e, sizeof e);
        send_error(CF_MSG_PROVISION, CF_ERR_STORAGE, "Could not save the key");
        return;
    }
    uint32_t wait = elapsed > 10000 ? 10000 : elapsed;
    clock_set_ms(e.server_time_ms + wait + (clock_uptime_ms() - started));
    char key_text[65];
    uint8_t proof[CF_PROOF_LEN];
    cf_device_key_text(e.device_key, key_text);
    int rc = cf_setup_proof(key_text, e.setup_id, e.bus_id, e.key_version, proof);
    cf_wipe(key_text, sizeof key_text);
    identity_new_nonce();
    identity_nonce(nonce);
    uint8_t out[64];
    size_t n = rc == CF_CRYPTO_OK ? cf_provisioned_encode(e.setup_id, e.bus_id, e.key_version, proof, nonce, out, sizeof out) : 0;
    cf_wipe(&e, sizeof e);
    if (!n) {
        send_error(CF_MSG_PROVISION, CF_ERR_STORAGE, "Could not answer");
        return;
    }
    /* Queued taps were made on the old bus: send them only when the reader stays on the same bus. */
    if (!same_bus) taps_clear();
    send_frame(CF_MSG_PROVISIONED, out, n);
    uplink_restart();
}

static void on_wifi_set(const uint8_t *p, size_t len)
{
    cf_wifi_set_t w;
    if (!cf_wifi_set_parse(p, len, &w)) {
        cf_wipe(&w, sizeof w);
        send_error(CF_MSG_WIFI_SET, CF_ERR_BAD_PAYLOAD, "Wi-Fi name 1-32 bytes, password empty or 8-64 characters");
        return;
    }
    uint8_t status = CF_WIFI_SAVED_NOT_TESTED;
    int8_t rssi = 0;
    uint8_t ip[4] = {0};
    bool saved = false;
    if (w.mode == CF_WIFI_MODE_TEST) {
        status = wifi_test(w.ssid, w.password, WIFI_TEST_MS, &rssi, ip);
        if (status == CF_WIFI_CONNECTED) saved = config_save_wifi(w.ssid, w.password) == ESP_OK;
    } else {
        saved = config_save_wifi(w.ssid, w.password) == ESP_OK;
    }
    cf_wipe(&w, sizeof w);
    /* Back to the saved network (the new one when it was saved, else the old one). */
    if (status != CF_WIFI_CONNECTED || !saved) wifi_use_saved();
    else uplink_restart();
    uint8_t out[8];
    size_t n = cf_wifi_result_encode(status, saved, rssi, ip, out, sizeof out);
    send_frame(CF_MSG_WIFI_RESULT, out, n);
}

static void on_wifi_scan(void)
{
    cf_wifi_ap_t aps[CF_WIFI_LIST_MAX];
    int n = wifi_scan(aps, CF_WIFI_LIST_MAX);
    uint8_t out[CF_FRAME_MAX_PAYLOAD];
    size_t len = cf_wifi_list_encode(aps, n < 0 ? 0 : (size_t)n, out, sizeof out);
    send_frame(CF_MSG_WIFI_LIST, out, len);
}

static void on_status(const uint8_t *p, size_t len)
{
    if (len != CF_NONCE_LEN) {
        send_error(CF_MSG_STATUS, CF_ERR_BAD_PAYLOAD, "STATUS needs a 16-byte nonce");
        return;
    }
    reader_config_t c;
    config_get(&c);
    cf_status_t s = {
        .flags = flags_now(&c),
        .bus_id = c.set_up ? c.bus_id : 0,
        .key_version = c.set_up ? c.key_version : 0,
        .queue_depth = (uint16_t)taps_count(),
        .rssi = wifi_rssi(),
        .last_server_code = uplink_last_code(),
        .last_server_age_s = uplink_last_age_s(),
        .uptime_s = (uint32_t)(clock_uptime_ms() / 1000),
        .time_ms = clock_now_ms(),
    };
    cf_wipe(&c, sizeof c);
    memcpy(s.host_nonce, p, CF_NONCE_LEN);
    uint8_t out[64];
    size_t n = cf_status_encode(&s, out, sizeof out);
    send_frame(CF_MSG_STATUS_REPLY, out, n);
}

static void on_forget(const uint8_t *p, size_t len)
{
    if (len != CF_NONCE_LEN) {
        send_error(CF_MSG_FORGET, CF_ERR_BAD_PAYLOAD, "FORGET needs a 16-byte nonce");
        return;
    }
    wifi_stop();
    esp_err_t err = config_forget();
    if (err == ESP_OK) err = taps_clear();
    if (err == ESP_OK) err = identity_reset();
    if (err != ESP_OK) {
        send_error(CF_MSG_FORGET, CF_ERR_STORAGE, "Could not erase");
        return;
    }
    ESP_LOGW(TAG, "Bus, key and Wi-Fi erased");
    send_frame(CF_MSG_FORGOTTEN, p, CF_NONCE_LEN);
}

static void handle_line(const char *line, size_t len)
{
    int type = -1;
    static uint8_t payload[CF_FRAME_MAX_PAYLOAD];
    size_t plen = 0;
    cf_frame_status_t st = cf_frame_decode(line, len, &type, payload, sizeof payload, &plen);
    if (st == CF_FRAME_NOT_FRAME) return;
    if (st != CF_FRAME_OK) {
        if (type >= 0) send_error(type, CF_ERR_BAD_FRAME, "Bad frame");
        return;
    }
    s_session_until = clock_uptime_ms() + SESSION_MS;
    switch (type) {
    case CF_MSG_HELLO:
        on_hello(payload, plen);
        break;
    case CF_MSG_PROVISION:
        on_provision(payload, plen);
        break;
    case CF_MSG_WIFI_SET:
        on_wifi_set(payload, plen);
        break;
    case CF_MSG_WIFI_SCAN:
        on_wifi_scan();
        break;
    case CF_MSG_STATUS:
        on_status(payload, plen);
        break;
    case CF_MSG_FORGET:
        on_forget(payload, plen);
        break;
    default:
        send_error(type, CF_ERR_UNSUPPORTED, "Unknown request");
        break;
    }
    cf_wipe(payload, plen);
    /* The session counts from the answer: a slow Wi-Fi test does not end it early. */
    s_session_until = clock_uptime_ms() + SESSION_MS;
}

static void task(void *arg)
{
    (void)arg;
    static char line[CF_FRAME_MAX_LINE + 1];
    size_t len = 0;
    bool dropping = false;
    uint8_t buf[128];
    for (;;) {
        int n = uart_read_bytes(PORT, buf, sizeof buf, pdMS_TO_TICKS(50));
        for (int i = 0; i < n; i++) {
            char ch = (char)buf[i];
            if (ch == '\n') {
                if (!dropping) handle_line(line, len);
                len = 0;
                dropping = false;
            } else if (!dropping) {
                if (len >= CF_FRAME_MAX_LINE) {
                    dropping = true; /* too long: skip to the next newline */
                    len = 0;
                } else {
                    line[len++] = ch;
                }
            }
        }
    }
}

void link_start(void)
{
    s_tx_lock = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(uart_driver_install(PORT, 2048, 2048, 0, NULL, 0));
    /* Logs go through the same driver, so a log line and a frame never mix inside one line. */
    uart_vfs_dev_use_driver(PORT);
    xTaskCreate(task, "setup_link", 8192, NULL, 6, NULL);
}
