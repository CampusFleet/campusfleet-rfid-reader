/*
 * The board's identity: its MAC and an X25519 key pair made on the board at first boot (NVS namespace "cf_id").
 * The private key never leaves the board. The setup nonce changes at every boot and after every setup.
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"

#include "cf_crypto.h"
#include "cf_msg.h"

esp_err_t identity_init(void);
void identity_mac(uint8_t out[CF_MAC_LEN]);
/* "AA:BB:CC:DD:EE:FF" (the X-CF-Device header). */
const char *identity_mac_text(void);
void identity_public_key(uint8_t out[CF_KEY_LEN]);
void identity_nonce(uint8_t out[CF_NONCE_LEN]);
void identity_new_nonce(void);
/* Opens a setup envelope with the board's private key. */
int identity_open_envelope(const uint8_t *envelope, size_t len, uint8_t *plaintext, size_t cap, size_t *plaintext_len);
/* New key pair (after FORGET). */
esp_err_t identity_reset(void);
/* Hardware random bytes, for mbedTLS (blinding) and nonces. */
int identity_rng(void *ctx, unsigned char *out, size_t len);
