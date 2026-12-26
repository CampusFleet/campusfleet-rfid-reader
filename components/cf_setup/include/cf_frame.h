/*
 * Serial frames of the RFID reader setup protocol (docs/PROTOCOL.md "Serial link").
 * One frame per line: "CFR1:" + base64url(type u8 | length u16 BE | payload | crc32 u32 BE) + "\n".
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CF_FRAME_PREFIX "CFR1:"
#define CF_FRAME_PREFIX_LEN 5
#define CF_FRAME_MAX_PAYLOAD 400
#define CF_FRAME_MAX_LINE 600
/* Line buffer that always fits one encoded frame plus "\n" and a NUL. */
#define CF_FRAME_LINE_CAP (CF_FRAME_MAX_LINE + 2)

typedef enum {
    CF_FRAME_OK = 0,
    CF_FRAME_NOT_FRAME = 1, /* boot or log text: ignore */
    CF_FRAME_BAD_BASE64 = -1,
    CF_FRAME_BAD_LENGTH = -2,
    CF_FRAME_BAD_CRC = -3,
    CF_FRAME_TOO_LONG = -4,
} cf_frame_status_t;

/* Encodes one frame as a full line (with "\n" and a NUL). Returns the line length without the NUL, 0 on error. */
size_t cf_frame_encode(uint8_t type, const uint8_t *payload, size_t len, char *line, size_t cap);

/*
 * Decodes one line (without "\n"; a trailing "\r" is ignored). `type` is set whenever the first byte could be read,
 * also for a bad CRC or length, so the caller can answer ERROR BAD_FRAME for that request type.
 */
cf_frame_status_t cf_frame_decode(const char *line, size_t len, int *type, uint8_t *payload, size_t cap, size_t *payload_len);

#ifdef __cplusplus
}
#endif
