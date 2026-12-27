# Code map

Read this before changing code. Keep it current in the same commit as the change.

## Layout

| Path | What |
|---|---|
| `CMakeLists.txt`, `version.txt` | ESP-IDF project; `PROJECT_VER` comes from `version.txt` (the release tag must match) |
| `sdkconfig.defaults` | ESP32, 4 MB flash, custom partitions, UART0 console 115200, certificate bundle, core dump |
| `partitions.csv` | nvs 80 KB, otadata, phy_init, ota_0 / ota_1 1.875 MB, coredump 64 KB (offsets are fixed: the release manifest uses them) |
| `dependencies.lock` | pinned components (abobija/rc522 4.0.1 + hash); commit changes to it |
| `components/cf_setup/` | portable protocol code, no ESP-IDF APIs: `cf_bytes` (base64url, CRC-32, hex, readers/writers), `cf_frame` ("CFR1:" lines), `cf_msg` (payloads, envelope parse), `cf_crypto` (X25519, HPKE Base open, request signature, setup proof), `cf_outcome` (server outcome → feedback) |
| `main/main.c` | start-up order (NVS → feedback → config → Wi-Fi → identity → taps → link → reader → uplink), tap handling |
| `main/link.c` | UART0 line reader, frame handlers (HELLO, PROVISION, WIFI_SET, WIFI_SCAN, STATUS, FORGET), CARD frames, 30 s setup session |
| `main/uplink.c` | signed `POST /api/telematics/rfid`, heartbeat 30 s, batches of 20, outcomes → feedback (`cf_outcome_feedback`), back-off, clock from `serverTime` |
| `main/taps.c` | NVS-backed queue (150 taps, oldest dropped when full), time fix-up for taps made before the clock was valid |
| `main/reader.c` | RC522 on SPI3 (VSPI), 3 s same-card cooldown, retries the self test every 10 s |
| `main/wifi.c` | station mode, RAM storage (credentials live in `config`), reconnect back-off 1–30 s, test connect, scan |
| `main/clock.c` | SNTP (time.google.com, pool.ntp.org) after the first IP; `clock_set_ms` from the envelope and server replies |
| `main/identity.c` | MAC, X25519 key pair (NVS `cf_id`), setup nonce, envelope open |
| `main/config.c` | device key, key version, bus, bus number, API base, Wi-Fi (NVS `cf`) |
| `main/feedback.c` | LED (GPIO 2) and buzzer (GPIO 4) patterns (READ, OK = LED on + two beeps, ALREADY = LED on + three short beeps, SAVED, REFUSED), background status blink |
| `test/host/` | CMake host tests of `cf_setup` against `docs/test-vectors/reader-v1.json` (mbedTLS from `$IDF_PATH`, else Mbed TLS 3.6 from GitHub) |
| `tools/make_manifest.py` | stages a release: fixed file names, `manifest.json`, `SHA256SUMS` |
| `.github/workflows/firmware.yml` | host tests → build → (tag) release |

## NVS

| Namespace / key | Type | What |
|---|---|---|
| `cf_id/sk` | blob 32 | board X25519 private key (FORGET makes a new one) |
| `cf/dkey` | blob 32 | device key (from the envelope) |
| `cf/kver`, `cf/bus` | u32 | key version, bus id |
| `cf/busno`, `cf/api` | str | bus number, API base (`https://host`) |
| `cf/ssid`, `cf/pass` | str | bus Wi-Fi |
| `cf_taps/q` | blob | tap queue (`version`, `next_seq`, `count`, taps) |

## Rules

- Protocol changes: edit `docs/PROTOCOL.md`, `components/cf_setup`, and the platform's
  `src/lib/rfid-reader/shared/protocol.ts` together; regenerate the vectors in the platform
  (`UPDATE_RFID_VECTORS=1 npx vitest --run src/test/rfid-reader-protocol.test.ts`), copy them to
  `docs/test-vectors/reader-v1.json`, run both test suites. A breaking change bumps `PROTOCOL_VERSION` and the frame
  prefix (`CFR2:`).
- Pins: `main/Kconfig.projbuild`, `docs/WIRING.md` and the platform's `src/lib/rfid-reader/shared/wiring.ts` together.
- Never log or send the device key, the board private key or the Wi-Fi password; wipe copies with `cf_wipe`.
- One write per frame (`send_frame`), so log lines never land inside a frame.
- No settings compiled in: everything comes from the setup link.
