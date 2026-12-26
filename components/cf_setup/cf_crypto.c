#include "cf_crypto.h"

#include <stdio.h>
#include <string.h>

#include "mbedtls/ecdh.h"
#include "mbedtls/ecp.h"
#include "mbedtls/gcm.h"
#include "mbedtls/md.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"

#include "cf_bytes.h"

void cf_wipe(void *p, size_t n)
{
    mbedtls_platform_zeroize(p, n);
}

typedef struct {
    const uint8_t *p;
    size_t n;
} part_t;

#define PART(ptr, len) ((part_t){(const uint8_t *)(ptr), (len)})
#define TEXT(s) PART((s), strlen(s))

/* HMAC-SHA256 over the concatenation of `parts`, without a temporary buffer. */
static int hmac_parts(const uint8_t *key, size_t key_len, const part_t *parts, size_t count, uint8_t out[32])
{
    mbedtls_md_context_t c;
    mbedtls_md_init(&c);
    int rc = mbedtls_md_setup(&c, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
    if (rc == 0) rc = mbedtls_md_hmac_starts(&c, key, key_len);
    for (size_t i = 0; rc == 0 && i < count; i++) {
        if (parts[i].n) rc = mbedtls_md_hmac_update(&c, parts[i].p, parts[i].n);
    }
    if (rc == 0) rc = mbedtls_md_hmac_finish(&c, out);
    mbedtls_md_free(&c);
    return rc == 0 ? CF_CRYPTO_OK : CF_CRYPTO_ERR_INTERNAL;
}

/* ── X25519 ───────────────────────────────────────────────────────────────── */

/* RFC 7748 decodeScalar25519: little-endian with bits 0-2 and 255 cleared, bit 254 set. */
static int load_scalar(mbedtls_mpi *d, const uint8_t sk[32])
{
    uint8_t k[32];
    memcpy(k, sk, 32);
    k[0] &= 248;
    k[31] &= 127;
    k[31] |= 64;
    int rc = mbedtls_mpi_read_binary_le(d, k, 32);
    cf_wipe(k, sizeof k);
    return rc;
}

int cf_x25519_public(const uint8_t sk[32], uint8_t pk[32], cf_rng_fn rng, void *rng_ctx)
{
    mbedtls_ecp_group grp;
    mbedtls_ecp_point q;
    mbedtls_mpi d;
    size_t olen = 0;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&q);
    mbedtls_mpi_init(&d);
    int rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_CURVE25519);
    if (rc == 0) rc = load_scalar(&d, sk);
    if (rc == 0) rc = mbedtls_ecp_mul(&grp, &q, &d, &grp.G, rng, rng_ctx);
    if (rc == 0) rc = mbedtls_ecp_point_write_binary(&grp, &q, MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, pk, 32);
    if (rc == 0 && olen != 32) rc = -1;
    mbedtls_mpi_free(&d);
    mbedtls_ecp_point_free(&q);
    mbedtls_ecp_group_free(&grp);
    return rc == 0 ? CF_CRYPTO_OK : CF_CRYPTO_ERR_KEY;
}

int cf_x25519(const uint8_t sk[32], const uint8_t peer[32], uint8_t out[32], cf_rng_fn rng, void *rng_ctx)
{
    mbedtls_ecp_group grp;
    mbedtls_ecp_point p;
    mbedtls_mpi d;
    mbedtls_mpi z;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&p);
    mbedtls_mpi_init(&d);
    mbedtls_mpi_init(&z);
    int rc = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_CURVE25519);
    /* read_binary masks the top bit of the u-coordinate (RFC 7748 §5). */
    if (rc == 0) rc = mbedtls_ecp_point_read_binary(&grp, &p, peer, 32);
    if (rc == 0) rc = load_scalar(&d, sk);
    if (rc == 0) rc = mbedtls_ecdh_compute_shared(&grp, &z, &p, &d, rng, rng_ctx);
    if (rc == 0) rc = mbedtls_mpi_write_binary_le(&z, out, 32);
    mbedtls_mpi_free(&z);
    mbedtls_mpi_free(&d);
    mbedtls_ecp_point_free(&p);
    mbedtls_ecp_group_free(&grp);
    if (rc != 0) return CF_CRYPTO_ERR_KEY;
    uint8_t acc = 0;
    for (int i = 0; i < 32; i++) acc |= out[i];
    if (acc == 0) {
        return CF_CRYPTO_ERR_KEY;
    }
    return CF_CRYPTO_OK;
}

/* ── HPKE (RFC 9180) ──────────────────────────────────────────────────────── */

static const uint8_t KEM_SUITE[5] = {'K', 'E', 'M', 0x00, 0x20};
static const uint8_t HPKE_SUITE[10] = {'H', 'P', 'K', 'E', 0x00, 0x20, 0x00, 0x01, 0x00, 0x01};
static const uint8_t ZEROS[32] = {0};

/* LabeledExtract(salt, label, ikm) = HKDF-Extract(salt, "HPKE-v1" || suite || label || ikm). Empty salt = 32 zeros. */
static int labeled_extract(const uint8_t *suite, size_t suite_len, const uint8_t *salt, size_t salt_len, const char *label,
                           const uint8_t *ikm, size_t ikm_len, uint8_t out[32])
{
    part_t parts[] = {TEXT("HPKE-v1"), PART(suite, suite_len), TEXT(label), PART(ikm, ikm_len)};
    return hmac_parts(salt_len ? salt : ZEROS, salt_len ? salt_len : sizeof ZEROS, parts, 4, out);
}

/* LabeledExpand(prk, label, info, L), L <= 32 (one HKDF block is enough for every value this suite needs). */
static int labeled_expand(const uint8_t *suite, size_t suite_len, const uint8_t prk[32], const char *label, const uint8_t *info,
                          size_t info_len, uint8_t *out, size_t length)
{
    if (length > 32) return CF_CRYPTO_ERR_INPUT;
    const uint8_t len2[2] = {(uint8_t)(length >> 8), (uint8_t)length};
    const uint8_t counter = 1;
    uint8_t t[32];
    part_t parts[] = {PART(len2, 2), TEXT("HPKE-v1"), PART(suite, suite_len), TEXT(label), PART(info, info_len), PART(&counter, 1)};
    int rc = hmac_parts(prk, 32, parts, 6, t);
    if (rc == CF_CRYPTO_OK) memcpy(out, t, length);
    cf_wipe(t, sizeof t);
    return rc;
}

int cf_hpke_open_base(const uint8_t skR[32], const uint8_t *info, size_t info_len, const uint8_t *aad, size_t aad_len,
                      const uint8_t *envelope, size_t envelope_len, uint8_t *plaintext, size_t plaintext_cap, size_t *plaintext_len,
                      cf_rng_fn rng, void *rng_ctx)
{
    *plaintext_len = 0;
    if (envelope_len < 32 + 16) return CF_CRYPTO_ERR_INPUT;
    const size_t pt_len = envelope_len - 32 - 16;
    if (pt_len > plaintext_cap) return CF_CRYPTO_ERR_INPUT;
    const uint8_t *enc = envelope;
    const uint8_t *ct = envelope + 32;
    const uint8_t *tag = envelope + envelope_len - 16;

    uint8_t pkR[32], dh[32], kem_context[64], prk[32], shared[32];
    uint8_t psk_id_hash[32], info_hash[32], ks_context[65], secret[32], key[16], nonce[12];
    int rc = cf_x25519_public(skR, pkR, rng, rng_ctx);
    if (rc == CF_CRYPTO_OK) rc = cf_x25519(skR, enc, dh, rng, rng_ctx);
    if (rc == CF_CRYPTO_OK) {
        /* Decap: shared_secret = ExtractAndExpand(dh, enc || pkR). */
        memcpy(kem_context, enc, 32);
        memcpy(kem_context + 32, pkR, 32);
        rc = labeled_extract(KEM_SUITE, sizeof KEM_SUITE, NULL, 0, "eae_prk", dh, 32, prk);
    }
    if (rc == CF_CRYPTO_OK) rc = labeled_expand(KEM_SUITE, sizeof KEM_SUITE, prk, "shared_secret", kem_context, 64, shared, 32);
    /* KeySchedule, mode Base (0x00), no PSK. */
    if (rc == CF_CRYPTO_OK) rc = labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, NULL, 0, "psk_id_hash", NULL, 0, psk_id_hash);
    if (rc == CF_CRYPTO_OK) rc = labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, NULL, 0, "info_hash", info, info_len, info_hash);
    if (rc == CF_CRYPTO_OK) {
        ks_context[0] = 0x00;
        memcpy(ks_context + 1, psk_id_hash, 32);
        memcpy(ks_context + 33, info_hash, 32);
        rc = labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, shared, 32, "secret", NULL, 0, secret);
    }
    if (rc == CF_CRYPTO_OK) rc = labeled_expand(HPKE_SUITE, sizeof HPKE_SUITE, secret, "key", ks_context, sizeof ks_context, key, 16);
    if (rc == CF_CRYPTO_OK) rc = labeled_expand(HPKE_SUITE, sizeof HPKE_SUITE, secret, "base_nonce", ks_context, sizeof ks_context, nonce, 12);
    if (rc == CF_CRYPTO_OK) {
        /* Sequence 0: the nonce is base_nonce unchanged. */
        mbedtls_gcm_context gcm;
        mbedtls_gcm_init(&gcm);
        int g = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 128);
        if (g == 0) g = mbedtls_gcm_auth_decrypt(&gcm, pt_len, nonce, sizeof nonce, aad, aad_len, tag, 16, ct, plaintext);
        mbedtls_gcm_free(&gcm);
        if (g != 0) {
            cf_wipe(plaintext, pt_len);
            rc = CF_CRYPTO_ERR_AUTH;
        } else {
            *plaintext_len = pt_len;
        }
    } else if (rc == CF_CRYPTO_ERR_KEY) {
        rc = CF_CRYPTO_ERR_AUTH;
    }
    cf_wipe(dh, sizeof dh);
    cf_wipe(prk, sizeof prk);
    cf_wipe(shared, sizeof shared);
    cf_wipe(secret, sizeof secret);
    cf_wipe(key, sizeof key);
    cf_wipe(nonce, sizeof nonce);
    return rc;
}

/* ── Request signatures (platform src/lib/gate/device-auth.ts) ────────────── */

void cf_device_key_text(const uint8_t device_key[32], char out[65])
{
    cf_hex_lower(device_key, 32, out);
}

int cf_request_signature(const char key_text[65], const char *ts, const char *nonce, const char *method, const char *path,
                         const uint8_t *body, size_t body_len, char out_hex[65])
{
    uint8_t body_hash[32];
    char body_hex[65];
    if (mbedtls_sha256(body, body_len, body_hash, 0) != 0) return CF_CRYPTO_ERR_INTERNAL;
    cf_hex_lower(body_hash, 32, body_hex);
    part_t parts[] = {TEXT(ts), TEXT("\n"), TEXT(nonce), TEXT("\n"), TEXT(method), TEXT("\n"), TEXT(path), TEXT("\n"), PART(body_hex, 64)};
    uint8_t mac[32];
    int rc = hmac_parts((const uint8_t *)key_text, 64, parts, sizeof parts / sizeof parts[0], mac);
    if (rc == CF_CRYPTO_OK) cf_hex_lower(mac, 32, out_hex);
    cf_wipe(mac, sizeof mac);
    return rc;
}

int cf_setup_proof(const char key_text[65], const uint8_t setup_id[16], uint32_t bus_id, uint32_t key_version, uint8_t proof[16])
{
    char id_hex[33];
    char msg[96];
    cf_hex_lower(setup_id, 16, id_hex);
    int n = snprintf(msg, sizeof msg, "CFLEET-RFID-ACK:%s:%lu:%lu", id_hex, (unsigned long)bus_id, (unsigned long)key_version);
    if (n <= 0 || (size_t)n >= sizeof msg) return CF_CRYPTO_ERR_INTERNAL;
    uint8_t mac[32];
    part_t parts[] = {PART(msg, (size_t)n)};
    int rc = hmac_parts((const uint8_t *)key_text, 64, parts, 1, mac);
    if (rc == CF_CRYPTO_OK) memcpy(proof, mac, 16);
    cf_wipe(mac, sizeof mac);
    return rc;
}
