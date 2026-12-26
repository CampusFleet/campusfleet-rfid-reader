#include "identity.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "nvs.h"

static const char *TAG = "identity";
static const char *NS = "cf_id";

static uint8_t s_mac[CF_MAC_LEN];
static char s_mac_text[18];
static uint8_t s_sk[CF_KEY_LEN];
static uint8_t s_pk[CF_KEY_LEN];
static uint8_t s_nonce[CF_NONCE_LEN];

int identity_rng(void *ctx, unsigned char *out, size_t len)
{
    (void)ctx;
    /* True random once Wi-Fi is started (main starts Wi-Fi before this module makes a key). */
    esp_fill_random(out, len);
    return 0;
}

static esp_err_t make_key_pair(void)
{
    identity_rng(NULL, s_sk, sizeof s_sk);
    if (cf_x25519_public(s_sk, s_pk, identity_rng, NULL) != CF_CRYPTO_OK) return ESP_FAIL;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "sk", s_sk, sizeof s_sk);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) ESP_LOGI(TAG, "New device key pair made");
    return err;
}

esp_err_t identity_init(void)
{
    ESP_ERROR_CHECK(esp_read_mac(s_mac, ESP_MAC_WIFI_STA));
    snprintf(s_mac_text, sizeof s_mac_text, "%02X:%02X:%02X:%02X:%02X:%02X", s_mac[0], s_mac[1], s_mac[2], s_mac[3], s_mac[4], s_mac[5]);

    nvs_handle_t h;
    size_t len = sizeof s_sk;
    bool have = false;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        have = nvs_get_blob(h, "sk", s_sk, &len) == ESP_OK && len == sizeof s_sk;
        nvs_close(h);
    }
    esp_err_t err = ESP_OK;
    if (have) {
        if (cf_x25519_public(s_sk, s_pk, identity_rng, NULL) != CF_CRYPTO_OK) err = ESP_FAIL;
    } else {
        err = make_key_pair();
    }
    identity_new_nonce();
    ESP_LOGI(TAG, "Device %s", s_mac_text);
    return err;
}

void identity_mac(uint8_t out[CF_MAC_LEN])
{
    memcpy(out, s_mac, CF_MAC_LEN);
}

const char *identity_mac_text(void)
{
    return s_mac_text;
}

void identity_public_key(uint8_t out[CF_KEY_LEN])
{
    memcpy(out, s_pk, CF_KEY_LEN);
}

void identity_nonce(uint8_t out[CF_NONCE_LEN])
{
    memcpy(out, s_nonce, CF_NONCE_LEN);
}

void identity_new_nonce(void)
{
    identity_rng(NULL, s_nonce, sizeof s_nonce);
}

int identity_open_envelope(const uint8_t *envelope, size_t len, uint8_t *plaintext, size_t cap, size_t *plaintext_len)
{
    const char *info = CF_HPKE_INFO;
    return cf_hpke_open_base(s_sk, (const uint8_t *)info, strlen(info), NULL, 0, envelope, len, plaintext, cap, plaintext_len, identity_rng, NULL);
}

esp_err_t identity_reset(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    cf_wipe(s_sk, sizeof s_sk);
    esp_err_t err = make_key_pair();
    identity_new_nonce();
    return err;
}
