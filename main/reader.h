/*
 * MFRC522 (RC522) card reader on SPI (pins in Kconfig, docs/WIRING.md). Calls `on_card` once per card presented;
 * the same card is ignored for 3 s so one tap is one tap.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*reader_card_cb)(const uint8_t *uid, uint8_t uid_len, uint8_t sak, uint16_t atqa);

/* Starts the reader; retries every 10 s while the RC522 does not answer (wiring fixed later). */
void reader_start(reader_card_cb on_card);
/* True once the RC522 passed its read/write self test. */
bool reader_ok(void);
