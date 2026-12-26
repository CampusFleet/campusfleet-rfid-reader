#include "cf_frame.h"

#include <string.h>

#include "cf_bytes.h"

size_t cf_frame_encode(uint8_t type, const uint8_t *payload, size_t len, char *line, size_t cap)
{
    if (len > CF_FRAME_MAX_PAYLOAD || cap < CF_FRAME_PREFIX_LEN + 2) return 0;
    uint8_t buf[3 + CF_FRAME_MAX_PAYLOAD + 4];
    buf[0] = type;
    buf[1] = (uint8_t)(len >> 8);
    buf[2] = (uint8_t)len;
    if (len) memcpy(buf + 3, payload, len);
    uint32_t crc = cf_crc32(buf, 3 + len);
    buf[3 + len] = (uint8_t)(crc >> 24);
    buf[4 + len] = (uint8_t)(crc >> 16);
    buf[5 + len] = (uint8_t)(crc >> 8);
    buf[6 + len] = (uint8_t)crc;
    memcpy(line, CF_FRAME_PREFIX, CF_FRAME_PREFIX_LEN);
    /* Leave one byte for "\n": encode writes text + NUL into cap - prefix - 1. */
    size_t n = cf_b64url_encode(buf, 7 + len, line + CF_FRAME_PREFIX_LEN, cap - CF_FRAME_PREFIX_LEN - 1);
    if (n == 0) return 0;
    line[CF_FRAME_PREFIX_LEN + n] = '\n';
    line[CF_FRAME_PREFIX_LEN + n + 1] = '\0';
    return CF_FRAME_PREFIX_LEN + n + 1;
}

cf_frame_status_t cf_frame_decode(const char *line, size_t len, int *type, uint8_t *payload, size_t cap, size_t *payload_len)
{
    *type = -1;
    *payload_len = 0;
    if (len && line[len - 1] == '\r') len--;
    if (len < CF_FRAME_PREFIX_LEN || memcmp(line, CF_FRAME_PREFIX, CF_FRAME_PREFIX_LEN) != 0) return CF_FRAME_NOT_FRAME;
    if (len > CF_FRAME_MAX_LINE) return CF_FRAME_TOO_LONG;
    /* A line of CF_FRAME_MAX_LINE characters decodes to at most 446 bytes. */
    uint8_t buf[((CF_FRAME_MAX_LINE - CF_FRAME_PREFIX_LEN) * 3) / 4 + 1];
    size_t n = 0;
    if (cf_b64url_decode(line + CF_FRAME_PREFIX_LEN, len - CF_FRAME_PREFIX_LEN, buf, sizeof buf, &n) != 0) return CF_FRAME_BAD_BASE64;
    if (n >= 1) *type = buf[0];
    if (n < 7) return CF_FRAME_BAD_LENGTH;
    size_t plen = ((size_t)buf[1] << 8) | buf[2];
    if (plen > CF_FRAME_MAX_PAYLOAD || n != 3 + plen + 4 || plen > cap) return CF_FRAME_BAD_LENGTH;
    uint32_t crc = ((uint32_t)buf[3 + plen] << 24) | ((uint32_t)buf[4 + plen] << 16) | ((uint32_t)buf[5 + plen] << 8) | buf[6 + plen];
    if (crc != cf_crc32(buf, 3 + plen)) return CF_FRAME_BAD_CRC;
    if (plen) memcpy(payload, buf + 3, plen);
    *payload_len = plen;
    return CF_FRAME_OK;
}
