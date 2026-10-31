# 🚌 CampusFleet ESP32 RFID Bus Terminal

Production firmware for physical ESP32 microcontrollers paired with MFRC522 (RC522) RFID card readers deployed on university transit buses.

Directly integrates with the [CampusFleet Cloud Platform](https://campusfleet.vercel.app) to provide:
1. **Dynamic Real-Time Tap Verification**: Physical student RFID smart card taps instantly confirm booking seats and verify authorization.
2. **Sub-2ms Redis Heartbeat Pipeline**: Pings Upstash Redis every 20 seconds to report live online telematics status with **0 SQL database queries**.
3. **Hardware MAC Auto-Resolution**: Automatically maps device identity via factory MAC address — no hardcoded bus IDs needed in firmware!

---

## 📌 Wiring Diagram (ESP32 $\leftrightarrow$ MFRC522 RC522)

Connect the MFRC522 pinout to the ESP32 Dev Board as follows:

| MFRC522 Pin | ESP32 Pin | Function | Wiring Note |
|:---|:---|:---|:---|
| **3.3V** | **3V3** | VCC Power | **CRITICAL: Connect ONLY to 3.3V** (5V will destroy the RC522 chip) |
| **GND** | **GND** | Common Ground | Connect to ESP32 ground |
| **RST** | **GPIO 22** | Hardware Reset | Configurable via `#define RST_PIN` |
| **SDA (SS)** | **GPIO 5** | SPI Chip Select | Configurable via `#define SS_PIN` |
| **MOSI** | **GPIO 23** | SPI Master Out | Hardware SPI |
| **MISO** | **GPIO 19** | SPI Master In | Hardware SPI |
| **SCK** | **GPIO 18** | SPI Clock | Hardware SPI |
| **IRQ** | *Unconnected* | Interrupt | Not required for polling mode |
| **Status LED** | **GPIO 2** | Visual Feedback | Uses ESP32 onboard blue LED |

---

## 🚀 Flashing & Quick Start

You can build and flash using either **PlatformIO** (recommended) or the **Arduino IDE**.

### Option A: Using PlatformIO (VS Code / CLI)

1. Clone this repository:
   ```bash
   git clone https://github.com/CampusFleet/esp32-rfid-terminal.git
   cd esp32-rfid-terminal
   ```
2. Open the folder in **VS Code with PlatformIO IDE**.
3. Update Wi-Fi / Hotspot credentials in `src/main.cpp`:
   ```cpp
   const char* ssid = "YOUR_BUS_WIFI_HOTSPOT";
   const char* password = "YOUR_HOTSPOT_PASSWORD";
   ```
4. Connect your ESP32 via micro-USB and click **Upload** (or run `pio run -t upload`).
5. Open Serial Monitor at **115200 baud** (`pio device monitor`).

---

### Option B: Using Arduino IDE

1. Install the **ESP32 Board Package** in Arduino IDE:
   - Go to `Settings` $\to$ `Additional Board Manager URLs` $\to$ add:
     `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
   - In Board Manager, install `esp32 by Espressif Systems`.
2. Install the **MFRC522 Library**:
   - In Library Manager, search for `MFRC522` by **GithubCommunity / miguelbalboa** (v1.4.11+) and click Install.
3. Open `esp32-rfid-terminal.ino`.
4. Select Board: **ESP32 Dev Module**, set Baud Rate to **115200**.
5. Upload the sketch!

---

## ⚡ Cloud Protocol Specification

### 1. Heartbeat Ping (Every 20 seconds)
```http
POST /api/telematics/rfid HTTP/1.1
Host: campusfleet.vercel.app
Content-Type: application/json

{
  "deviceId": "24:6F:28:AB:CD:EF"
}
```
* **Backend Action**: Refreshes device key in Upstash Redis (`rfid:device:24:6F:28:AB:CD:EF`) with 60s sliding TTL.
* **Response**: `200 OK {"success": true, "online": true}`

### 2. Card Tap Verification
```http
POST /api/telematics/rfid HTTP/1.1
Host: campusfleet.vercel.app
Content-Type: application/json

{
  "deviceId": "24:6F:28:AB:CD:EF",
  "rfidCardId": "2184F51D"
}
```
* **Response Codes**:
  - `200 OK`: Valid passenger confirmed & boarded! (LED flashes 3 times).
  - `404 Not Found`: Card UID is unregistered in Student Desk.
  - `400 Bad Request`: ESP32 MAC address has not been assigned to a bus yet in Transport Admin.

---

## 🔗 Related Repositories

- [CampusFleet Core Platform](https://github.com/CampusFleet/CampusFleet): Next.js fullstack platform, dynamic allocation engine, and dispatch dashboards.

---

## 📄 License
MIT License. Developed for CampusFleet University Transit Systems.
