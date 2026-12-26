# CampusFleet RFID reader

Firmware for the card reader at the door of a CampusFleet bus: an ESP32 DevKit with an MFRC522 (RC522) module.
A student taps their card; the reader sends the tap, signed with its own key, to CampusFleet, which marks the student
on **their own booked bus** for the shift at that time. Without network the tap is kept and sent later with its
original time.

There is nothing to edit before flashing: no Wi-Fi password, bus or key is compiled in. Transport engineers set each
reader up from the engineer portal over USB (Chrome or Edge on a computer, or Chrome on an Android phone with an OTG
cable): **RFID readers and cards → Set up reader**. The portal installs this firmware, sends the bus Wi-Fi over the
cable, and has the server seal a new key that only this board can open (see [docs/PROTOCOL.md](docs/PROTOCOL.md)).

## Wiring

| RC522 | ESP32 |
|---|---|
| 3.3V | 3V3 (never 5V) |
| GND | GND |
| RST | GPIO 22 |
| SDA | GPIO 5 |
| SCK | GPIO 18 |
| MOSI | GPIO 23 |
| MISO | GPIO 19 |

Optional buzzer module: VCC → 3V3, GND → GND, I/O → GPIO 4. Full table, checks and LED meanings:
[docs/WIRING.md](docs/WIRING.md).

## Build and test

Needs [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/get-started/) v5.5 (CI uses v5.5.6).

```bash
idf.py set-target esp32
idf.py build                 # first build downloads abobija/rc522 (pinned in dependencies.lock)
idf.py -p PORT flash monitor # development only; engineers use the portal

# Host tests: frames, messages, HPKE (RFC 9180 vector + the platform's vectors), request signatures
cmake -S test/host -B test/host/build -G Ninja && cmake --build test/host/build && ctest --test-dir test/host/build
```

## Releases

1. Bump `version.txt` and `CHANGELOG.md`, merge to `main`.
2. Tag `vX.Y.Z` (equal to `version.txt`) and push the tag. GitHub Actions builds the images and publishes a release
   with `bootloader.bin`, `partition-table.bin`, `ota_data_initial.bin`, `campusfleet-rfid-reader.bin`,
   `manifest.json` and `SHA256SUMS`.
3. In the platform, copy `version` and `files` from `manifest.json` into `src/lib/rfid-reader/firmware.ts`
   (`RFID_READER_FIRMWARE`). The portal installs only that pinned release and checks every file's SHA-256.

Flash layout (4 MB): bootloader `0x1000`, partition table `0x8000`, OTA data `0x1d000`, app `0x20000` (two 1.875 MB app
slots, so updates over Wi-Fi can be added without re-partitioning), NVS 80 KB, core dump 64 KB.

## How it works

| Part | Where |
|---|---|
| Setup protocol over USB (frames, messages, HPKE, signatures) | `components/cf_setup/` (portable C, host-tested) |
| Serial setup link and setup sessions | `main/link.c` |
| Signed reports, heartbeat, retries, clock from the server | `main/uplink.c` |
| Offline tap queue (NVS) | `main/taps.c` |
| RC522 reader (abobija/rc522) | `main/reader.c` |
| Bus Wi-Fi, scan, test | `main/wifi.c` |
| Keys and settings (NVS) | `main/identity.c`, `main/config.c` |
| LED and buzzer | `main/feedback.c` |

More: [docs/CODEMAP.md](docs/CODEMAP.md). Server side: the CampusFleet platform (`src/lib/rfid-reader/`,
`POST /api/telematics/rfid`).

## Security

- Each reader has its own key (rotated by every setup, revoked by removing the reader); the key never appears on a
  screen, in a log or on the serial link.
- Every report is signed (HMAC-SHA256 over time, single-use nonce, path and body hash); the server checks the clock
  window and refuses replays. HTTPS is verified against the Mozilla root store (ESP-IDF certificate bundle).
- The bus comes from the server's record of the reader, never from the report.
- The key is stored in NVS. Anyone with the board and its USB cable can read or replace the firmware; remove a lost
  reader in the portal so its key stops working. Flash encryption and secure boot can be added for higher assurance.
- Card UIDs can be copied (for example to "magic" MIFARE cards), as with every UID-only reader. CampusFleet limits the
  damage: a card only marks its own student on their own booked bus, and wrong-bus taps are kept for staff.

## License

MIT (see [LICENSE](LICENSE)). Uses ESP-IDF, Mbed TLS and [abobija/rc522](https://components.espressif.com/components/abobija/rc522)
(all Apache-2.0).
