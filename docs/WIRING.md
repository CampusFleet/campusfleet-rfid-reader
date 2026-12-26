# Wiring

The pin map the firmware is built with (`main/Kconfig.projbuild`). The engineer portal's animated guide and the setup
video read the same map from the platform (`src/lib/rfid-reader/shared/wiring.ts`); change both together.

Parts: ESP32 DevKit (ESP32-WROOM-32, 30 or 38 pins), MFRC522 "RC522" 13.56 MHz module, optional 3-pin active buzzer
module, female–female jumper wires, a USB data cable.

| RC522 pin | ESP32 pin (label on a 30-pin DevKit) | Wire | What it does |
|---|---|---|---|
| 3.3V | 3V3 | red | Power, **3.3 V only** (5 V destroys the RC522) |
| GND | GND | black | Ground |
| RST | GPIO 22 (D22) | purple | Reset |
| SDA | GPIO 5 (D5) | orange | SPI chip select |
| SCK | GPIO 18 (D18) | yellow | SPI clock |
| MOSI | GPIO 23 (D23) | blue | Data to the reader |
| MISO | GPIO 19 (D19) | green | Data from the reader |
| IRQ | (leave empty) | | Not used (the firmware polls) |

| Buzzer module pin (optional) | ESP32 pin | Wire |
|---|---|---|
| VCC | 3V3 | red |
| GND | GND | black |
| I/O | GPIO 4 (D4) | white |

The board's blue LED is GPIO 2. Labels differ between makers: D5, G5, IO5 and GPIO 5 are the same pin. These are the
standard VSPI pins, the same as the old Arduino sketch, so readers wired for it work unchanged.

Before power: 3.3V to 3V3 (not 5V or VIN); SDA on GPIO 5 and RST on GPIO 22; MOSI on 23 and MISO on 19 (not swapped);
no bare wire ends touching.

In the bus: power from a 12/24 V → 5 V USB adapter (2 A) or the bus USB socket; reader at the door at chest height
behind plastic, not metal; solder the wires or use a screw-terminal board; keep the bus Wi-Fi on while the bus runs.

## LED and buzzer

| Pattern | Meaning |
|---|---|
| LED on and two beeps | On board: the student is marked on this bus |
| Four fast blinks and a long beep | Not marked: wrong bus, no booking now, unknown card, or RFID off for this bus |
| Two slow blinks | No network: the tap is saved and sent when the Wi-Fi is back |
| Double blink every 2 s | Not set up yet |
| Slow blink | Connected to the setup screen (taps go to the screen only) |
| Short blink every 2 s | Set up, but not reaching CampusFleet |
