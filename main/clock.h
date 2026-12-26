/*
 * Wall clock for tap times and signed requests (the server accepts ±300 s). Set by SNTP when the bus Wi-Fi is up,
 * by the server time inside the setup envelope, and by `serverTime` in every server reply.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

void clock_init(void);
/* Called on every Wi-Fi IP; starts SNTP once. */
void clock_network_up(void);
bool clock_valid(void);
/* Unix time in ms, 0 while the clock is not valid. */
uint64_t clock_now_ms(void);
/* Sets the clock when it is not valid or more than 2 s off. */
void clock_set_ms(uint64_t unix_ms);
/* Milliseconds since boot. */
uint64_t clock_uptime_ms(void);
