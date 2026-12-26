#include "cf_bytes.h"

#include <string.h>

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

size_t cf_b64url_encode(const uint8_t *in, size_t len, char *out, size_t cap)
{
    size_t need = (len / 3) * 4 + ((len % 3) ? (len % 3) + 1 : 0);
    if (need + 1 > cap) return 0;
    size_t o = 0;
    size_t i = 0;
    for (; i + 2 < len; i += 3) {
        uint32_t n = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8) | in[i + 2];
        out[o++] = B64[(n >> 18) & 63];
        out[o++] = B64[(n >> 12) & 63];
        out[o++] = B64[(n >> 6) & 63];
        out[o++] = B64[n & 63];
    }
    size_t rest = len - i;
    if (rest == 1) {
        uint32_t n = (uint32_t)in[i] << 16;
        out[o++] = B64[(n >> 18) & 63];
        out[o++] = B64[(n >> 12) & 63];
    } else if (rest == 2) {
        uint32_t n = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8);
        out[o++] = B64[(n >> 18) & 63];
        out[o++] = B64[(n >> 12) & 63];
        out[o++] = B64[(n >> 6) & 63];
    }
    out[o] = '\0';
    return o;
}

static int b64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '-') return 62;
    if (c == '_') return 63;
    return -1;
}

int cf_b64url_decode(const char *in, size_t len, uint8_t *out, size_t cap, size_t *out_len)
{
    if (len % 4 == 1) return -1;
    if ((len * 3) / 4 > cap) return -1;
    uint32_t acc = 0;
    int bits = 0;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        int v = b64_value(in[i]);
        if (v < 0) return -1;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[o++] = (uint8_t)((acc >> bits) & 0xff);
        }
    }
    /* Leftover bits must be zero (canonical encoding), same rule as the platform's decoder. */
    if (bits > 0 && (acc & ((1u << bits) - 1u)) != 0) return -1;
    *out_len = o;
    return 0;
}

uint32_t cf_crc32(const uint8_t *data, size_t len)
{
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        c ^= data[i];
        for (int k = 0; k < 8; k++) c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1;
    }
    return c ^ 0xffffffffu;
}

static void hex(const uint8_t *in, size_t len, char *out, const char *digits)
{
    for (size_t i = 0; i < len; i++) {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 15];
    }
    out[2 * len] = '\0';
}

void cf_hex_lower(const uint8_t *in, size_t len, char *out)
{
    hex(in, len, out, "0123456789abcdef");
}

void cf_hex_upper(const uint8_t *in, size_t len, char *out)
{
    hex(in, len, out, "0123456789ABCDEF");
}

void cf_w_init(cf_writer_t *w, uint8_t *buf, size_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->ok = true;
}

void cf_w_bytes(cf_writer_t *w, const uint8_t *p, size_t n)
{
    if (!w->ok || w->len + n > w->cap) {
        w->ok = false;
        return;
    }
    if (n) memcpy(w->buf + w->len, p, n);
    w->len += n;
}

void cf_w_u8(cf_writer_t *w, uint8_t v)
{
    cf_w_bytes(w, &v, 1);
}

void cf_w_u16(cf_writer_t *w, uint16_t v)
{
    uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v};
    cf_w_bytes(w, b, 2);
}

void cf_w_u32(cf_writer_t *w, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    cf_w_bytes(w, b, 4);
}

void cf_w_u64(cf_writer_t *w, uint64_t v)
{
    cf_w_u32(w, (uint32_t)(v >> 32));
    cf_w_u32(w, (uint32_t)v);
}

void cf_w_str8(cf_writer_t *w, const char *s, size_t n, size_t max)
{
    if (n > max) {
        w->ok = false;
        return;
    }
    cf_w_u8(w, (uint8_t)n);
    cf_w_bytes(w, (const uint8_t *)s, n);
}

void cf_r_init(cf_reader_t *r, const uint8_t *buf, size_t len)
{
    r->buf = buf;
    r->len = len;
    r->off = 0;
    r->ok = true;
}

void cf_r_bytes(cf_reader_t *r, uint8_t *out, size_t n)
{
    if (!r->ok || r->off + n > r->len) {
        r->ok = false;
        if (out && n) memset(out, 0, n);
        return;
    }
    if (out && n) memcpy(out, r->buf + r->off, n);
    r->off += n;
}

uint8_t cf_r_u8(cf_reader_t *r)
{
    uint8_t b = 0;
    cf_r_bytes(r, &b, 1);
    return b;
}

uint16_t cf_r_u16(cf_reader_t *r)
{
    uint8_t b[2];
    cf_r_bytes(r, b, 2);
    return (uint16_t)((b[0] << 8) | b[1]);
}

uint32_t cf_r_u32(cf_reader_t *r)
{
    uint8_t b[4];
    cf_r_bytes(r, b, 4);
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

uint64_t cf_r_u64(cf_reader_t *r)
{
    uint64_t hi = cf_r_u32(r);
    uint64_t lo = cf_r_u32(r);
    return (hi << 32) | lo;
}

void cf_r_str8(cf_reader_t *r, char *out, size_t cap, size_t min, size_t max)
{
    out[0] = '\0';
    uint8_t n = cf_r_u8(r);
    if (!r->ok || n < min || n > max || n >= cap) {
        r->ok = false;
        return;
    }
    cf_r_bytes(r, (uint8_t *)out, n);
    out[r->ok ? n : 0] = '\0';
}

bool cf_r_done(const cf_reader_t *r)
{
    return r->ok && r->off == r->len;
}
