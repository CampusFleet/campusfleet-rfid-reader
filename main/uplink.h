/*
 * Reports to CampusFleet: POST <api base>/api/telematics/rfid, signed with the device key (docs/PROTOCOL.md
 * "Reader reports"). Sends queued taps right away and a heartbeat every 30 s; keeps taps until the server answers.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

void uplink_start(void);
/* Wake the uplink now (new tap). */
void uplink_notify(void);
/* New key or Wi-Fi: drop the back-off and report within a few seconds. */
void uplink_restart(void);
/* HTTP status of the last report (0 = none yet) and its age in seconds (UINT32_MAX = never). */
uint16_t uplink_last_code(void);
uint32_t uplink_last_age_s(void);
/* The last report was accepted less than 2 minutes ago. */
bool uplink_server_ok(void);
