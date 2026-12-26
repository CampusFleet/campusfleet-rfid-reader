/*
 * Setup link on the USB serial port (UART0, 115200 8N1): the setup screen on the website or the CampusFleet Staff
 * app talks to the board with "CFR1:" frames (docs/PROTOCOL.md). Log lines share the port; both sides ignore them.
 *
 * Any frame from the screen starts a 30 s setup session. During a session card taps go to the screen (CARD frames)
 * and are not sent to the server, so testing cards and giving cards to students never marks anyone on board.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

void link_start(void);
bool link_session_active(void);
void link_send_card(const uint8_t *uid, uint8_t uid_len, uint8_t sak, uint16_t atqa);
