# Working on this repo

ESP-IDF v5.5 firmware for the CampusFleet bus RFID reader. Read `docs/CODEMAP.md` first; the wire format is
`docs/PROTOCOL.md` (normative, shared with the platform repo `CampusFleet/platform`, `src/lib/rfid-reader/`).

## Commands

- Build: `idf.py set-target esp32 && idf.py build` (with ESP-IDF v5.5 exported)
- Host tests: `cmake -S test/host -B test/host/build -G Ninja && cmake --build test/host/build && ctest --test-dir test/host/build --output-on-failure`
- Release: bump `version.txt` + `CHANGELOG.md`, tag `vX.Y.Z`, then pin the release in the platform's
  `src/lib/rfid-reader/firmware.ts`.

## Rules

- C11, ESP-IDF APIs, no Arduino. `components/cf_setup` stays free of ESP-IDF headers (host tests build it).
- Keys and passwords never go to logs, the serial link (except the sealed envelope coming in) or the server.
- Every buffer read and write is bounds-checked (`cf_reader_t` / `cf_writer_t`); keep the strict decoders strict.
- Protocol or pin changes go to both repos in the same change (see `docs/CODEMAP.md` "Rules").
- Commit `dependencies.lock` changes; never commit `build/`, `managed_components/` or `sdkconfig`.
