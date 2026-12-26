/*
 * Card taps waiting to be sent (NVS namespace "cf_taps"), oldest first. A tap stays here until the server answers
 * for it, so taps made without network (or during a power cut) are sent later with their original time.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "cf_msg.h"

#define TAPS_MAX 150

typedef struct {
    uint32_t seq;
    uint64_t at_ms;   /* unix ms; 0 = clock not valid when tapped (fixed by taps_fix_times, same boot only) */
    uint64_t boot_ms; /* uptime at the tap, for taps_fix_times */
    uint8_t uid[CF_UID_MAX];
    uint8_t uid_len;
} tap_t;

esp_err_t taps_init(void);
/* Adds a tap (drops the oldest when full). `at_ms` 0 = clock not valid yet; `uptime_ms` fixes it later. */
esp_err_t taps_add(const uint8_t *uid, uint8_t uid_len, uint64_t at_ms, uint64_t uptime_ms, uint32_t *seq_out);
/* Up to `max` oldest taps that have a time. */
int taps_peek(tap_t *out, int max);
void taps_remove(const uint32_t *seqs, int count);
/* Gives a time to this boot's taps made before the clock was valid. */
void taps_fix_times(uint64_t now_ms, uint64_t uptime_ms);
int taps_count(void);
esp_err_t taps_clear(void);
