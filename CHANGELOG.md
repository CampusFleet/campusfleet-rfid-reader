# Changelog
## 1.1.0
- New feedback for `ALREADY` (card already used on this trip): LED on and three short beeps, so the conductor checks
  the ID card. `BOARDED` keeps LED on and two beeps. Before, both played the same pattern.
- The outcome → feedback mapping moved to `components/cf_setup` (`cf_outcome`) and is covered by the host tests.

## 1.0.0

ESP-IDF rewrite of the Arduino sketch (which needed the Wi-Fi password and server in the source and sent unsigned
requests that the platform no longer accepts).

- Set up over USB from the engineer portal: firmware install, bus Wi-Fi (scan, test, save), and a per-reader key
  sealed by the server to the board's own X25519 key (HPKE, RFC 9180). Nothing to edit before flashing.
- Signed reports (HMAC-SHA256, timestamp, single-use nonce, body hash) to `/api/telematics/rfid`; HTTPS checked against
  the Mozilla root store.
- Offline queue in NVS (150 taps): taps without network are sent later with their original time.
- Setup sessions: taps while the setup screen is connected go to the screen only (testing, giving cards).
- LED and optional buzzer feedback from the server's answer; status blink when not set up or offline.
- Same RC522 wiring as before (VSPI pins 5, 18, 19, 23, RST 22).
- Repository renamed from `CampusFleet/esp32-rfid-terminal` to `CampusFleet/campusfleet-rfid-reader` (GitHub
  redirects the old address).
