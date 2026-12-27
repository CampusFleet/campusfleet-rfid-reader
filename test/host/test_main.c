/*
 * Host tests for components/cf_setup. Every expected value comes from the platform (vectors.h is generated from
 * docs/test-vectors/reader-v1.json), so a pass means the firmware and the server agree byte for byte.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_bytes.h"
#include "cf_crypto.h"
#include "cf_frame.h"
#include "cf_msg.h"
#include "cf_outcome.h"
#include "vectors.h"

static int failures;
static int checks;

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        checks++;                                                                         \
        if (!(cond)) {                                                                    \
            failures++;                                                                   \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                                 \
    } while (0)

/* Blinding only: any bytes work, results do not depend on them. */
static int test_rng(void *ctx, unsigned char *out, size_t len)
{
    (void)ctx;
    for (size_t i = 0; i < len; i++) out[i] = (unsigned char)(rand() & 0xff);
    return 0;
}

static void test_base64_and_crc(void)
{
    const uint8_t data[] = {0xfb, 0xff, 0x00, 0x10};
    char text[16];
    CHECK(cf_b64url_encode(data, 4, text, sizeof text) == 6);
    CHECK(strcmp(text, "-_8AEA") == 0);
    uint8_t back[8];
    size_t n = 0;
    CHECK(cf_b64url_decode(text, 6, back, sizeof back, &n) == 0 && n == 4 && memcmp(back, data, 4) == 0);
    CHECK(cf_b64url_decode("-_8AEB", 6, back, sizeof back, &n) != 0); /* non-canonical trailing bits */
    CHECK(cf_b64url_decode("ab=", 3, back, sizeof back, &n) != 0);    /* padding is not allowed */
    CHECK(cf_crc32((const uint8_t *)"123456789", 9) == 0xcbf43926u);
}

static void test_frames(void)
{
    uint8_t payload[CF_FRAME_MAX_PAYLOAD];
    size_t len = 0;
    int type = -1;
    /* The platform's HELLO decodes here. */
    CHECK(cf_frame_decode(FRAME_HELLO, strlen(FRAME_HELLO), &type, payload, sizeof payload, &len) == CF_FRAME_OK);
    CHECK(type == CF_MSG_HELLO && len == 16 && payload[0] == 0x10 && payload[15] == 0x1f);
    /* Encoding the same payload gives the platform's line. */
    char line[CF_FRAME_LINE_CAP];
    size_t n = cf_frame_encode(CF_MSG_HELLO, payload, 16, line, sizeof line);
    CHECK(n == strlen(FRAME_HELLO) + 1 && line[n - 1] == '\n' && strncmp(line, FRAME_HELLO, n - 1) == 0);
    /* Log text is not a frame; a damaged frame is reported with its type. */
    CHECK(cf_frame_decode("I (25) wifi: started", 20, &type, payload, sizeof payload, &len) == CF_FRAME_NOT_FRAME);
    char bad[CF_FRAME_LINE_CAP];
    strcpy(bad, FRAME_HELLO);
    size_t bl = strlen(bad);
    bad[bl - 3] = bad[bl - 3] == 'A' ? 'B' : 'A';
    CHECK(cf_frame_decode(bad, bl, &type, payload, sizeof payload, &len) < 0 && type == CF_MSG_HELLO);
    /* "\r\n" endings are fine. */
    strcpy(bad, FRAME_HELLO);
    strcat(bad, "\r");
    CHECK(cf_frame_decode(bad, strlen(bad), &type, payload, sizeof payload, &len) == CF_FRAME_OK);
}

static void test_messages(void)
{
    /* INFO built here equals the platform's INFO vector. */
    uint8_t payload[CF_FRAME_MAX_PAYLOAD];
    size_t len = 0;
    int type = -1;
    CHECK(cf_frame_decode(FRAME_INFO, strlen(FRAME_INFO), &type, payload, sizeof payload, &len) == CF_FRAME_OK && type == CF_MSG_INFO);
    cf_info_t info = {
        .chip = 1,
        .chip_revision = 301,
        .flags = CF_FLAG_SET_UP | CF_FLAG_READER_OK | CF_FLAG_WIFI_SAVED,
        .bus_id = ENV_BUS_ID,
        .key_version = ENV_KEY_VERSION,
        .queue_depth = 2,
        .firmware = "1.0.0",
        .bus_number = ENV_BUS_NUMBER,
        .ssid = "Bus37-WiFi",
    };
    const uint8_t mac[6] = {0x24, 0x6f, 0x28, 0xab, 0xcd, 0xef};
    memcpy(info.mac, mac, 6);
    memcpy(info.public_key, ENV_DEVICEPUBLICKEY, 32);
    memcpy(info.device_nonce, ENV_DEVICENONCE, 16);
    for (int i = 0; i < 16; i++) info.host_nonce[i] = (uint8_t)(0x10 + i);
    uint8_t mine[CF_FRAME_MAX_PAYLOAD];
    size_t mine_len = cf_info_encode(&info, mine, sizeof mine);
    CHECK(mine_len == len && memcmp(mine, payload, len) == 0);

    /* WIFI_SET from the platform. */
    CHECK(cf_frame_decode(FRAME_WIFISET, strlen(FRAME_WIFISET), &type, payload, sizeof payload, &len) == CF_FRAME_OK && type == CF_MSG_WIFI_SET);
    cf_wifi_set_t w;
    CHECK(cf_wifi_set_parse(payload, len, &w));
    CHECK(w.mode == CF_WIFI_MODE_TEST && strcmp(w.ssid, "Bus37-WiFi") == 0 && strcmp(w.password, "bus37pass") == 0);
    /* Passwords of 1–7 characters are refused (WPA2 needs 8). */
    const uint8_t short_pw[] = {0, 2, 'h', 'i', 3, 'a', 'b', 'c'};
    CHECK(!cf_wifi_set_parse(short_pw, sizeof short_pw, &w));

    /* CARD built here equals the platform's CARD vector. */
    CHECK(cf_frame_decode(FRAME_CARD, strlen(FRAME_CARD), &type, payload, sizeof payload, &len) == CF_FRAME_OK && type == CF_MSG_CARD);
    const uint8_t uid[4] = {0x21, 0x84, 0xf5, 0x1d};
    uint8_t card[16];
    size_t card_len = cf_card_encode(uid, 4, 0x08, 0x0004, card, sizeof card);
    CHECK(card_len == len && memcmp(card, payload, len) == 0);
}

static void test_hpke_rfc(void)
{
    uint8_t pk[32];
    CHECK(cf_x25519_public(RFC_SKRM, pk, test_rng, NULL) == CF_CRYPTO_OK && memcmp(pk, RFC_PKRM, 32) == 0);
    uint8_t env[32 + sizeof RFC_CT];
    memcpy(env, RFC_ENC, 32);
    memcpy(env + 32, RFC_CT, sizeof RFC_CT);
    uint8_t pt[64];
    size_t pt_len = 0;
    int rc = cf_hpke_open_base(RFC_SKRM, RFC_INFO, sizeof RFC_INFO, RFC_AAD, sizeof RFC_AAD, env, sizeof env, pt, sizeof pt, &pt_len, test_rng, NULL);
    CHECK(rc == CF_CRYPTO_OK && pt_len == sizeof RFC_PT && memcmp(pt, RFC_PT, pt_len) == 0);
    env[sizeof env - 1] ^= 1;
    CHECK(cf_hpke_open_base(RFC_SKRM, RFC_INFO, sizeof RFC_INFO, RFC_AAD, sizeof RFC_AAD, env, sizeof env, pt, sizeof pt, &pt_len, test_rng, NULL) == CF_CRYPTO_ERR_AUTH);
}

static void test_envelope(void)
{
    uint8_t pk[32];
    CHECK(cf_x25519_public(ENV_DEVICESECRETKEY, pk, test_rng, NULL) == CF_CRYPTO_OK && memcmp(pk, ENV_DEVICEPUBLICKEY, 32) == 0);
    const char *info = CF_HPKE_INFO;
    uint8_t pt[256];
    size_t pt_len = 0;
    int rc = cf_hpke_open_base(ENV_DEVICESECRETKEY, (const uint8_t *)info, strlen(info), NULL, 0, ENV_ENVELOPE, sizeof ENV_ENVELOPE, pt, sizeof pt, &pt_len, test_rng, NULL);
    CHECK(rc == CF_CRYPTO_OK);
    cf_envelope_t e;
    CHECK(cf_envelope_parse(pt, pt_len, &e));
    CHECK(memcmp(e.setup_id, ENV_SETUPIDHEX, 16) == 0);
    CHECK(memcmp(e.device_nonce, ENV_DEVICENONCE, 16) == 0);
    CHECK(memcmp(e.device_key, ENV_DEVICEKEY, 32) == 0);
    CHECK(e.bus_id == ENV_BUS_ID && e.key_version == ENV_KEY_VERSION && e.server_time_ms == ENV_SERVER_TIME_MS);
    CHECK(strcmp(e.bus_number, ENV_BUS_NUMBER) == 0 && strcmp(e.api_base, ENV_API_BASE) == 0);
    const uint8_t mac[6] = {0x24, 0x6f, 0x28, 0xab, 0xcd, 0xef};
    CHECK(memcmp(e.mac, mac, 6) == 0);

    /* Another board's key cannot open it. */
    uint8_t other[32];
    memcpy(other, ENV_DEVICESECRETKEY, 32);
    other[5] ^= 0x55;
    CHECK(cf_hpke_open_base(other, (const uint8_t *)info, strlen(info), NULL, 0, ENV_ENVELOPE, sizeof ENV_ENVELOPE, pt, sizeof pt, &pt_len, test_rng, NULL) == CF_CRYPTO_ERR_AUTH);

    /* Proof the board sends back equals the platform's. */
    char key_text[65];
    cf_device_key_text(ENV_DEVICEKEY, key_text);
    uint8_t proof[16];
    CHECK(cf_setup_proof(key_text, e.setup_id, e.bus_id, e.key_version, proof) == CF_CRYPTO_OK && memcmp(proof, ENV_PROOF, 16) == 0);

    /* The envelope parser refuses a plain-http server and leftovers. */
    uint8_t copy[256];
    memcpy(copy, pt, pt_len);
    copy[pt_len] = 0;
    CHECK(!cf_envelope_parse(copy, pt_len + 1, &e));
    char *https = memchr(copy, 'h', pt_len);
    if (https && memcmp(https, "https://", 8) == 0) {
        https[4] = 'x';
        CHECK(!cf_envelope_parse(copy, pt_len, &e));
    }
}

static void test_signature(void)
{
    char key_text[65];
    cf_device_key_text(ENV_DEVICEKEY, key_text);
    CHECK(strcmp(key_text, SIG_KEYTEXT) == 0);
    char sig[65];
    int rc = cf_request_signature(key_text, SIG_TIMESTAMP, SIG_NONCE, SIG_METHOD, SIG_PATH, (const uint8_t *)SIG_BODY, strlen(SIG_BODY), sig);
    CHECK(rc == CF_CRYPTO_OK && strcmp(sig, SIG_SIGNATURE) == 0);
}

static void test_outcome_feedback(void)
{
    CHECK(cf_outcome_feedback("BOARDED") == CF_OUTCOME_FEEDBACK_OK);
    CHECK(cf_outcome_feedback("ALREADY") == CF_OUTCOME_FEEDBACK_ALREADY);
    const char *refused[] = {"WRONG_BUS", "NO_RIDE", "UNKNOWN_CARD", "SUSPENDED", "OFF", "STALE", "ERROR", "", "boarded", "BOARDED "};
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) CHECK(cf_outcome_feedback(refused[i]) == CF_OUTCOME_FEEDBACK_REFUSED);
    CHECK(cf_outcome_feedback(NULL) == CF_OUTCOME_FEEDBACK_REFUSED);
}
int main(void)
{
    test_base64_and_crc();
    test_frames();
    test_messages();
    test_hpke_rfc();
    test_envelope();
    test_signature();
    test_outcome_feedback();
    if (failures) {
        fprintf(stderr, "%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("cf_setup host tests: %d checks passed\n", checks);
    return 0;
}
