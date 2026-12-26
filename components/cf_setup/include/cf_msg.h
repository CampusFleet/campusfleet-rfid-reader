/*
 * RFID reader setup protocol v1: message types, payload layouts and the envelope plaintext (docs/PROTOCOL.md).
 * The platform implements the same layouts in src/lib/rfid-reader/shared/protocol.ts; both test against
 * docs/test-vectors/reader-v1.json.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CF_PROTOCOL_VERSION 1
#define CF_NONCE_LEN 16
#define CF_KEY_LEN 32
#define CF_SETUP_ID_LEN 16
#define CF_PROOF_LEN 16
#define CF_MAC_LEN 6
#define CF_UID_MAX 10
#define CF_FIRMWARE_MAX 31
#define CF_BUS_NUMBER_MAX 15
#define CF_API_BASE_MAX 96
#define CF_SSID_MAX 32
#define CF_PASSWORD_MAX 64
#define CF_WIFI_LIST_MAX 10
#define CF_ERROR_TEXT_MAX 80
#define CF_HPKE_INFO "campusfleet/rfid-reader/provision/v1"
#define CF_ENVELOPE_FORMAT 1

enum {
    CF_MSG_HELLO = 0x01,
    CF_MSG_INFO = 0x81,
    CF_MSG_PROVISION = 0x02,
    CF_MSG_PROVISIONED = 0x82,
    CF_MSG_WIFI_SET = 0x03,
    CF_MSG_WIFI_RESULT = 0x83,
    CF_MSG_WIFI_SCAN = 0x04,
    CF_MSG_WIFI_LIST = 0x84,
    CF_MSG_STATUS = 0x05,
    CF_MSG_STATUS_REPLY = 0x85,
    CF_MSG_FORGET = 0x06,
    CF_MSG_FORGOTTEN = 0x86,
    CF_MSG_CARD = 0x90, /* board → host, unsolicited, only during a setup session */
    CF_MSG_ERROR = 0x7f,
};

enum {
    CF_ERR_BAD_FRAME = 1,
    CF_ERR_UNSUPPORTED = 2,
    CF_ERR_BAD_PAYLOAD = 3,
    CF_ERR_SEAL_INVALID = 4,
    CF_ERR_NONCE_MISMATCH = 5,
    CF_ERR_STORAGE = 6,
    CF_ERR_WRONG_DEVICE = 7,
    CF_ERR_BUSY = 8,
};

/* INFO / STATUS_REPLY flags. */
enum {
    CF_FLAG_SET_UP = 0x01,         /* has a device key and a bus */
    CF_FLAG_READER_OK = 0x02,      /* the RC522 passed its self test */
    CF_FLAG_WIFI_SAVED = 0x04,     /* Wi-Fi name and password saved */
    CF_FLAG_WIFI_CONNECTED = 0x08, /* connected now */
    CF_FLAG_CLOCK_VALID = 0x10,    /* unix time known (SNTP or server) */
    CF_FLAG_SERVER_OK = 0x20,      /* the last signed request was accepted, less than 2 minutes ago */
};

/* WIFI_SET mode and WIFI_RESULT status. */
enum { CF_WIFI_MODE_TEST = 0, CF_WIFI_MODE_SAVE_ONLY = 1 };
enum {
    CF_WIFI_CONNECTED = 0,
    CF_WIFI_NOT_FOUND = 1,
    CF_WIFI_WRONG_PASSWORD = 2,
    CF_WIFI_FAILED = 3,
    CF_WIFI_TIMEOUT = 4,
    CF_WIFI_SAVED_NOT_TESTED = 5,
};

typedef struct {
    uint8_t setup_id[CF_SETUP_ID_LEN];
    uint8_t mac[CF_MAC_LEN];
    uint8_t device_nonce[CF_NONCE_LEN];
    uint32_t bus_id;
    uint32_t key_version;
    uint8_t device_key[CF_KEY_LEN];
    uint64_t server_time_ms;
    char bus_number[CF_BUS_NUMBER_MAX + 1];
    char api_base[CF_API_BASE_MAX + 1];
} cf_envelope_t;

typedef struct {
    uint8_t chip;
    uint16_t chip_revision;
    uint8_t mac[CF_MAC_LEN];
    uint8_t public_key[CF_KEY_LEN];
    uint8_t device_nonce[CF_NONCE_LEN];
    uint8_t host_nonce[CF_NONCE_LEN];
    uint8_t flags;
    uint32_t bus_id;
    uint32_t key_version;
    uint16_t queue_depth;
    const char *firmware;
    const char *bus_number;
    const char *ssid;
} cf_info_t;

typedef struct {
    uint8_t host_nonce[CF_NONCE_LEN];
    uint8_t flags;
    uint32_t bus_id;
    uint32_t key_version;
    uint16_t queue_depth;
    int8_t rssi;
    uint16_t last_server_code;
    uint32_t last_server_age_s; /* 0xFFFFFFFF = never */
    uint32_t uptime_s;
    uint64_t time_ms; /* 0 = clock not valid */
} cf_status_t;

typedef struct {
    int8_t rssi;
    bool secure;
    char ssid[CF_SSID_MAX + 1];
} cf_wifi_ap_t;

typedef struct {
    uint8_t mode;
    char ssid[CF_SSID_MAX + 1];
    char password[CF_PASSWORD_MAX + 1];
} cf_wifi_set_t;

/* Envelope plaintext → fields. Checks the format byte, every length and that nothing is left over. */
bool cf_envelope_parse(const uint8_t *plaintext, size_t len, cf_envelope_t *out);

/* PROVISION payload → elapsed ms and a pointer to the envelope inside `payload`. */
bool cf_provision_parse(const uint8_t *payload, size_t len, uint16_t *elapsed_ms, const uint8_t **envelope, size_t *envelope_len);

/* WIFI_SET payload → mode, SSID (1–32 bytes) and password (0 or 8–64 bytes). */
bool cf_wifi_set_parse(const uint8_t *payload, size_t len, cf_wifi_set_t *out);

/* Payload encoders. Each returns the payload length, 0 when `cap` is too small or a field is out of range. */
size_t cf_info_encode(const cf_info_t *info, uint8_t *out, size_t cap);
size_t cf_provisioned_encode(const uint8_t setup_id[16], uint32_t bus_id, uint32_t key_version, const uint8_t proof[16],
                             const uint8_t next_nonce[16], uint8_t *out, size_t cap);
size_t cf_status_encode(const cf_status_t *s, uint8_t *out, size_t cap);
size_t cf_wifi_result_encode(uint8_t status, bool saved, int8_t rssi, const uint8_t ip[4], uint8_t *out, size_t cap);
size_t cf_wifi_list_encode(const cf_wifi_ap_t *aps, size_t count, uint8_t *out, size_t cap);
size_t cf_card_encode(const uint8_t *uid, uint8_t uid_len, uint8_t sak, uint16_t atqa, uint8_t *out, size_t cap);
size_t cf_error_encode(uint8_t request_type, uint8_t code, const char *message, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
