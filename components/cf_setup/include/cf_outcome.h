/*
 * Server tap outcome (docs/PROTOCOL.md, `results[].outcome`) → what the rider sees and hears. Pure, so the host tests
 * cover it; main/uplink.c turns the result into a `feedback_t`.
 */
#pragma once
typedef enum {
    CF_OUTCOME_FEEDBACK_OK,      /* BOARDED: LED on, two beeps */
    CF_OUTCOME_FEEDBACK_ALREADY, /* ALREADY: LED on, three short beeps (conductor checks the ID card) */
    CF_OUTCOME_FEEDBACK_REFUSED, /* everything else, and NULL */
} cf_outcome_feedback_t;
cf_outcome_feedback_t cf_outcome_feedback(const char *outcome);
