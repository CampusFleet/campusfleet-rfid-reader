/*
 * What the rider sees and hears: the board LED (GPIO 2) and an optional buzzer module (Kconfig, default GPIO 4).
 * Patterns are queued and played by one task, so a tap never waits for the LED.
 */
#pragma once

#include <stdbool.h>

typedef enum {
    FEEDBACK_READ,     /* card read: short beep */
    FEEDBACK_OK,       /* boarded: LED on, two beeps */
    FEEDBACK_ALREADY,  /* already used on this trip: LED on, three short beeps (conductor checks the ID card) */
    FEEDBACK_SAVED,    /* no network: tap saved, sent later */
    FEEDBACK_REFUSED,  /* wrong bus, no booking, unknown card, switched off */
} feedback_t;

void feedback_init(void);
void feedback_play(feedback_t f);
/* Background status blink: not set up (double blink), setup session (slow blink), offline (short blink). */
void feedback_set_status(bool set_up, bool session, bool online);
