/*
 * Crypto for the RFID reader (docs/PROTOCOL.md "Envelope" and "Signed requests"), on mbedTLS 3.6:
 *   - X25519 (RFC 7748) key agreement
 *   - HPKE (RFC 9180) mode Base, DHKEM(X25519, HKDF-SHA256), HKDF-SHA256, AES-128-GCM, single shot (open only)
 *   - request signature and setup proof (HMAC-SHA256), same as the platform's src/lib/gate/device-auth.ts
 * Portable C (only mbedTLS), tested on the host against RFC 9180 A.1.1 and the platform's vectors.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Same shape as mbedtls_f_rng_t. Used for scalar blinding only. */
typedef int (*cf_rng_fn)(void *ctx, unsigned char *out, size_t len);

#define CF_CRYPTO_OK 0
#define CF_CRYPTO_ERR_INPUT -1
#define CF_CRYPTO_ERR_KEY -2
#define CF_CRYPTO_ERR_AUTH -3 /* envelope not sealed to this key, or damaged */
#define CF_CRYPTO_ERR_INTERNAL -4

/* Public key of a 32-byte X25519 private key (clamped as in RFC 7748 decodeScalar25519). */
int cf_x25519_public(const uint8_t sk[32], uint8_t pk[32], cf_rng_fn rng, void *rng_ctx);

/* X25519(sk, peer). Fails (CF_CRYPTO_ERR_KEY) for an all-zero result (small-order peer key, RFC 9180 §7.1.4). */
int cf_x25519(const uint8_t sk[32], const uint8_t peer[32], uint8_t out[32], cf_rng_fn rng, void *rng_ctx);

/*
 * HPKE Base mode single-shot open. `envelope` = enc[32] || ciphertext (incl. the 16-byte GCM tag).
 * Writes envelope_len - 48 bytes of plaintext.
 */
int cf_hpke_open_base(const uint8_t skR[32], const uint8_t *info, size_t info_len, const uint8_t *aad, size_t aad_len,
                      const uint8_t *envelope, size_t envelope_len, uint8_t *plaintext, size_t plaintext_cap, size_t *plaintext_len,
                      cf_rng_fn rng, void *rng_ctx);

/* The key the reader signs with: lowercase hex of the 32-byte device key, used as ASCII bytes (64 characters + NUL). */
void cf_device_key_text(const uint8_t device_key[32], char out[65]);

/*
 * X-CF-Signature = hex(HMAC-SHA256(key_text, "<ts>\n<nonce>\n<METHOD>\n<path>\n<sha256_hex(body)>")).
 * `out_hex` gets 64 lowercase hex characters + NUL.
 */
int cf_request_signature(const char key_text[65], const char *ts, const char *nonce, const char *method, const char *path,
                         const uint8_t *body, size_t body_len, char out_hex[65]);

/* PROVISIONED proof = HMAC-SHA256(key_text, "CFLEET-RFID-ACK:<hex(setupId)>:<busId>:<keyVersion>")[0..16]. */
int cf_setup_proof(const char key_text[65], const uint8_t setup_id[16], uint32_t bus_id, uint32_t key_version, uint8_t proof[16]);

/* Overwrites memory with zeros in a way the compiler cannot drop. */
void cf_wipe(void *p, size_t n);

#ifdef __cplusplus
}
#endif
