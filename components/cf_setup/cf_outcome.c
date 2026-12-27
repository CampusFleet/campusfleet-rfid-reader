#include "cf_outcome.h"
#include <string.h>
cf_outcome_feedback_t cf_outcome_feedback(const char *outcome)
{
    if (!outcome) return CF_OUTCOME_FEEDBACK_REFUSED;
    if (!strcmp(outcome, "BOARDED")) return CF_OUTCOME_FEEDBACK_OK;
    if (!strcmp(outcome, "ALREADY")) return CF_OUTCOME_FEEDBACK_ALREADY;
    return CF_OUTCOME_FEEDBACK_REFUSED;
}
