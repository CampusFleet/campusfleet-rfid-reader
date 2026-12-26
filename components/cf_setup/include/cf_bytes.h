/*
 * Byte helpers shared by the setup protocol: strict base64url, CRC-32, lowercase hex, and bounds-checked
 * big-endian readers / writers. Portable C (no ESP-IDF headers), so the host tests build it with plain CMake.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* base64url without padding (RFC 4648 §5). Writes a NUL. Returns the characters written, 0 when `cap` is too small. */
size_t cf_b64url_encode(const uint8_t *in, size_t len, char *out, size_t cap);

/* Strict decode: URL alphabet only, no padding, canonical trailing bits. 0 on success, -1 otherwise. */
int cf_b64url_decode(const char *in, size_t len, uint8_t *out, size_t cap, size_t *out_len);

/* CRC-32 (zlib / IEEE 802.3). */
uint32_t cf_crc32(const uint8_t *data, size_t len);

/* Lowercase hex; `out` needs 2 * len + 1 bytes. */
void cf_hex_lower(const uint8_t *in, size_t len, char *out);

/* Uppercase hex; `out` needs 2 * len + 1 bytes. */
void cf_hex_upper(const uint8_t *in, size_t len, char *out);

/* Write cursor. Every write checks bounds; `ok` turns false on the first overflow. */
typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t len;
    bool ok;
} cf_writer_t;

void cf_w_init(cf_writer_t *w, uint8_t *buf, size_t cap);
void cf_w_u8(cf_writer_t *w, uint8_t v);
void cf_w_u16(cf_writer_t *w, uint16_t v);
void cf_w_u32(cf_writer_t *w, uint32_t v);
void cf_w_u64(cf_writer_t *w, uint64_t v);
void cf_w_bytes(cf_writer_t *w, const uint8_t *p, size_t n);
/* 1-byte length + bytes; fails (ok = false) when n > max. */
void cf_w_str8(cf_writer_t *w, const char *s, size_t n, size_t max);

/* Read cursor. Every read checks bounds; `ok` turns false on the first short read (values read as zero). */
typedef struct {
    const uint8_t *buf;
    size_t len;
    size_t off;
    bool ok;
} cf_reader_t;

void cf_r_init(cf_reader_t *r, const uint8_t *buf, size_t len);
uint8_t cf_r_u8(cf_reader_t *r);
uint16_t cf_r_u16(cf_reader_t *r);
uint32_t cf_r_u32(cf_reader_t *r);
uint64_t cf_r_u64(cf_reader_t *r);
/* Copies n bytes into out (zero-filled on a short read). */
void cf_r_bytes(cf_reader_t *r, uint8_t *out, size_t n);
/* 1-byte length (min..max) + bytes into a NUL-terminated string; `cap` must be > max. */
void cf_r_str8(cf_reader_t *r, char *out, size_t cap, size_t min, size_t max);
/* True when every byte was read and nothing is left over. */
bool cf_r_done(const cf_reader_t *r);

#ifdef __cplusplus
}
#endif
