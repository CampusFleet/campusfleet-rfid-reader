#include "cf_msg.h"

#include <string.h>

#include "cf_bytes.h"

static bool printable(const char *s)
{
    for (; *s; s++) {
        if ((unsigned char)*s < 0x20 || (unsigned char)*s > 0x7e) return false;
    }
    return true;
}

/* Bus numbers: ASCII letters, digits, space, dot and dash (same rule as the platform). */
static bool label_ok(const char *s)
{
    for (; *s; s++) {
        char c = *s;
        bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == ' ' || c == '.' || c == '-';
        if (!ok) return false;
    }
    return true;
}

bool cf_envelope_parse(const uint8_t *plaintext, size_t len, cf_envelope_t *out)
{
    cf_reader_t r;
    cf_r_init(&r, plaintext, len);
    memset(out, 0, sizeof *out);
    if (cf_r_u8(&r) != CF_ENVELOPE_FORMAT) return false;
    cf_r_bytes(&r, out->setup_id, CF_SETUP_ID_LEN);
    cf_r_bytes(&r, out->mac, CF_MAC_LEN);
    cf_r_bytes(&r, out->device_nonce, CF_NONCE_LEN);
    out->bus_id = cf_r_u32(&r);
    out->key_version = cf_r_u32(&r);
    cf_r_bytes(&r, out->device_key, CF_KEY_LEN);
    out->server_time_ms = cf_r_u64(&r);
    cf_r_str8(&r, out->bus_number, sizeof out->bus_number, 1, CF_BUS_NUMBER_MAX);
    cf_r_str8(&r, out->api_base, sizeof out->api_base, 8, CF_API_BASE_MAX);
    if (!cf_r_done(&r)) return false;
    if (out->bus_id == 0 || out->key_version == 0) return false;
    if (!label_ok(out->bus_number) || !printable(out->api_base)) return false;
    /* Only HTTPS servers, never a path or query: the reader appends /api/telematics/rfid itself. */
    if (strncmp(out->api_base, "https://", 8) != 0 || strchr(out->api_base + 8, '/') || strchr(out->api_base, '?')) return false;
    return true;
}

bool cf_provision_parse(const uint8_t *payload, size_t len, uint16_t *elapsed_ms, const uint8_t **envelope, size_t *envelope_len)
{
    cf_reader_t r;
    cf_r_init(&r, payload, len);
    *elapsed_ms = cf_r_u16(&r);
    uint16_t n = cf_r_u16(&r);
    if (!r.ok || r.off + n != len || n < 48) return false;
    *envelope = payload + r.off;
    *envelope_len = n;
    return true;
}

bool cf_wifi_set_parse(const uint8_t *payload, size_t len, cf_wifi_set_t *out)
{
    cf_reader_t r;
    cf_r_init(&r, payload, len);
    memset(out, 0, sizeof *out);
    out->mode = cf_r_u8(&r);
    /* SSIDs may hold any bytes except NUL; a NUL would cut the string we pass to the Wi-Fi driver. */
    cf_r_str8(&r, out->ssid, sizeof out->ssid, 1, CF_SSID_MAX);
    cf_r_str8(&r, out->password, sizeof out->password, 0, CF_PASSWORD_MAX);
    if (!cf_r_done(&r) || out->mode > CF_WIFI_MODE_SAVE_ONLY) return false;
    if (strlen(out->ssid) != payload[1]) return false;
    size_t plen = strlen(out->password);
    if (plen != payload[2 + payload[1]]) return false;
    return plen == 0 || plen >= 8; /* WPA2 needs 8–63 characters (64 = raw hex key) */
}

size_t cf_info_encode(const cf_info_t *i, uint8_t *out, size_t cap)
{
    const char *fw = i->firmware ? i->firmware : "";
    const char *bus = i->bus_number ? i->bus_number : "";
    const char *ssid = i->ssid ? i->ssid : "";
    size_t fw_len = strlen(fw);
    if (fw_len < 1) return 0;
    cf_writer_t w;
    cf_w_init(&w, out, cap);
    cf_w_u8(&w, CF_PROTOCOL_VERSION);
    cf_w_u8(&w, i->chip);
    cf_w_u16(&w, i->chip_revision);
    cf_w_bytes(&w, i->mac, CF_MAC_LEN);
    cf_w_bytes(&w, i->public_key, CF_KEY_LEN);
    cf_w_bytes(&w, i->device_nonce, CF_NONCE_LEN);
    cf_w_bytes(&w, i->host_nonce, CF_NONCE_LEN);
    cf_w_u8(&w, i->flags);
    cf_w_u32(&w, i->bus_id);
    cf_w_u32(&w, i->key_version);
    cf_w_u16(&w, i->queue_depth);
    cf_w_str8(&w, fw, fw_len, CF_FIRMWARE_MAX);
    cf_w_str8(&w, bus, strlen(bus), CF_BUS_NUMBER_MAX);
    cf_w_str8(&w, ssid, strlen(ssid), CF_SSID_MAX);
    return w.ok ? w.len : 0;
}

size_t cf_provisioned_encode(const uint8_t setup_id[16], uint32_t bus_id, uint32_t key_version, const uint8_t proof[16],
                             const uint8_t next_nonce[16], uint8_t *out, size_t cap)
{
    cf_writer_t w;
    cf_w_init(&w, out, cap);
    cf_w_bytes(&w, setup_id, CF_SETUP_ID_LEN);
    cf_w_u32(&w, bus_id);
    cf_w_u32(&w, key_version);
    cf_w_bytes(&w, proof, CF_PROOF_LEN);
    cf_w_bytes(&w, next_nonce, CF_NONCE_LEN);
    return w.ok ? w.len : 0;
}

size_t cf_status_encode(const cf_status_t *s, uint8_t *out, size_t cap)
{
    cf_writer_t w;
    cf_w_init(&w, out, cap);
    cf_w_bytes(&w, s->host_nonce, CF_NONCE_LEN);
    cf_w_u8(&w, s->flags);
    cf_w_u32(&w, s->bus_id);
    cf_w_u32(&w, s->key_version);
    cf_w_u16(&w, s->queue_depth);
    cf_w_u8(&w, (uint8_t)s->rssi);
    cf_w_u16(&w, s->last_server_code);
    cf_w_u32(&w, s->last_server_age_s);
    cf_w_u32(&w, s->uptime_s);
    cf_w_u64(&w, s->time_ms);
    return w.ok ? w.len : 0;
}

size_t cf_wifi_result_encode(uint8_t status, bool saved, int8_t rssi, const uint8_t ip[4], uint8_t *out, size_t cap)
{
    static const uint8_t no_ip[4] = {0, 0, 0, 0};
    cf_writer_t w;
    cf_w_init(&w, out, cap);
    cf_w_u8(&w, status);
    cf_w_u8(&w, saved ? 1 : 0);
    cf_w_u8(&w, (uint8_t)rssi);
    cf_w_bytes(&w, ip ? ip : no_ip, 4);
    return w.ok ? w.len : 0;
}

size_t cf_wifi_list_encode(const cf_wifi_ap_t *aps, size_t count, uint8_t *out, size_t cap)
{
    if (count > CF_WIFI_LIST_MAX) count = CF_WIFI_LIST_MAX;
    cf_writer_t w;
    cf_w_init(&w, out, cap);
    cf_w_u8(&w, (uint8_t)count);
    for (size_t i = 0; i < count; i++) {
        cf_w_u8(&w, (uint8_t)aps[i].rssi);
        cf_w_u8(&w, aps[i].secure ? 1 : 0);
        cf_w_str8(&w, aps[i].ssid, strlen(aps[i].ssid), CF_SSID_MAX);
    }
    return w.ok ? w.len : 0;
}

size_t cf_card_encode(const uint8_t *uid, uint8_t uid_len, uint8_t sak, uint16_t atqa, uint8_t *out, size_t cap)
{
    if (uid_len < 4 || uid_len > CF_UID_MAX) return 0;
    cf_writer_t w;
    cf_w_init(&w, out, cap);
    cf_w_u8(&w, uid_len);
    cf_w_bytes(&w, uid, uid_len);
    cf_w_u8(&w, sak);
    cf_w_u16(&w, atqa);
    return w.ok ? w.len : 0;
}

size_t cf_error_encode(uint8_t request_type, uint8_t code, const char *message, uint8_t *out, size_t cap)
{
    size_t n = message ? strlen(message) : 0;
    if (n > CF_ERROR_TEXT_MAX) n = CF_ERROR_TEXT_MAX;
    cf_writer_t w;
    cf_w_init(&w, out, cap);
    cf_w_u8(&w, request_type);
    cf_w_u8(&w, code);
    cf_w_str8(&w, message ? message : "", n, CF_ERROR_TEXT_MAX);
    return w.ok ? w.len : 0;
}
