# ESP32 OBD-II Dashboard

A standalone, touchscreen-based OBD-II live telemetry display running on an **ESP32 "Cheap Yellow Display" (CYD / 2432S028R)**. It connects to a standard OBD-II adapter via **Bluetooth Low Energy (BLE)** or **WiFi** to fetch and render vehicle metrics in real time. Compatible with the widely available, inexpensive OBD-II adapters ("ELM327 clones") found on AliExpress, Amazon, eBay, etc.

**YouTube Video:** Click on the image to watch the build & setup video!

<a href="https://youtu.be/sQkHgnIDmUY" target="_blank">
  <img src="https://img.youtube.com/vi/sQkHgnIDmUY/maxresdefault.jpg" alt="DIY OBD-II Dashboard with the ESP32 Cheap Yellow Display – watch the video on YouTube" width="960" />
</a>

## ⚠️ Disclaimer & Safety

**Use at your own risk.** This is a non-commercial hobby project, provided "as is" without warranty of any kind (see [LICENSE](LICENSE)). To the extent permitted by applicable law, the author accepts no liability for any damage or loss arising from building, installing or using this project, including:

- **personal injury** (e.g. caused by an improperly mounted or placed display, loose cables or distraction while driving),
- damage to vehicles, adapters, electronics or other property,
- fines or any other consequences.

You alone are responsible for whether, where and how you install and use the device, and for complying with all laws and regulations that apply to you.

- **Do not operate the device while driving.** Configure it only while the vehicle is safely parked. Using a touchscreen while driving can be distracting, dangerous and illegal in many countries (e.g. § 23 (1a) StVO in Germany). Always follow your local traffic laws.
- **Mount it safely.** The display and cables must not obstruct your view, airbags, pedals or any controls, and must be secured so they cannot become projectiles in a crash or under hard braking.
- **Not a replacement for your vehicle's instruments.** Displayed values can be delayed, inaccurate, unavailable or wrong (e.g. due to adapter clones, ECU differences or scaling). Never rely on them for safety-relevant decisions; always trust the vehicle's own instruments and warning lights.
- **Battery drain.** OBD-II adapters are usually powered permanently by the OBD port and can drain the vehicle battery when left plugged in. Unplug the adapter if the vehicle is parked for longer periods.
- **Read-only operation.** The firmware only sends ELM327 `AT` configuration commands and standard OBD-II Mode 01 (live data) requests. It does not clear trouble codes or write anything to the vehicle's control units. However, the author cannot guarantee how third-party adapters or individual vehicles react to these requests.
- **Electrical work** (e.g. 12 V power supplies or step-down modules) is your own responsibility. If in doubt, ask a qualified person.
- **Adapter security.** Most WiFi and BLE OBD-II adapters have no password or PIN. While the adapter is powered, anyone nearby may be able to connect to it and send commands to your vehicle. Unplug it when you are not using it.

### Trademarks

All product names, trademarks and registered trademarks (e.g. ELM327, OBDLink, Vgate, V-LINK, KONNWEI, ESP32, Arduino, Bluetooth, Wi-Fi) are the property of their respective owners. They are used for identification and compatibility purposes only. This project is not affiliated with, endorsed by or sponsored by any of these companies or by any vehicle manufacturer.

---

## Features

- **Configurable Dashboard (up to 21 pages):**
  - Assign any of **21 supported sensors** to any page position (supports up to 21 full-width Center-mode pages or dual-card pages).
  - **Dual Mode:** Two sensor cards side by side (Left / Right).
  - **Center/Widescreen Mode:** Single sensor card, full-width with larger font.
  - Tap the **⚙ gear icon** in the status bar to open the configuration screen.
  - **Intuitive Slot+Picker UI:** Tap L, R, or C slot on a page preview → select sensor from a 4×6 grid.
  - Already-assigned sensors show their current page (`P1`, `P2`, etc.) in the picker.
  - Each sensor can only be on one slot – assigning it elsewhere auto-removes the old assignment.
  - **Smart Dynamic Pages:** Browse configured pages plus one empty page to add more without clutter; empty pages are automatically removed on save.
  - **DEFAULT** button restores the standard 3-page layout.
- **21 Supported Sensor Types:**

  | Category | Sensor | PID | Unit |
  |----------|--------|-----|------|
  | Core | RPM | `010C` | rpm |
  | Core | Speed | `010D` | km/h |
  | Core | Engine Load | `0104` | % |
  | Core | Throttle | `0111` | % |
  | Core | Coolant Temp | `0105` | °C |
  | Core | Intake Air Temp | `010F` | °C |
  | Extended | Fuel Level | `012F` | % |
  | Extended | Barometric Pressure | `0133` | kPa |
  | Extended | MAF Air Flow | `0110` | g/s |
  | Extended | Engine Run Time | `011F` | sec |
  | Extended | Control Module Voltage | `0142` | V |
  | Extended | Fuel Pressure | `010A` | kPa |
  | **Useful** | **Ambient Air Temp** | `0146` | °C |
  | **Useful** | **Oil Temperature** | `015C` | °C |
  | **Useful** | **Fuel Rate** | `015E` | L/h |
  | **Diag** | **MAP Pressure** | `010B` | kPa |
  | **Diag** | **Commanded EGR** | `012C` | % |
  | **Diag** | **O2 Lambda (AFR)** | `0134` | ratio |
  | **Diag** | **O2 Bank 1 Voltage** | `0114` | mV |
  | **Diag** | **Dist since DTC clear** | `0131` | km |
  | **Diag** | **Dist with MIL on** | `0121` | km |

- **"NO DATA" Handling:** If the vehicle doesn't support a PID, the card gracefully shows "NO DATA" instead of crashing.
- **Persistent Configuration:** Dashboard layout and theme are saved to NVS (non-volatile storage) and survive reboots.
- **Touch Navigation:** Modern chevron arrows (‹ / ›) for page switching with continuous wrap-around; cards show `---` until the first value arrives.
- **Adaptive Page Indicator:** Dynamic indicator dots (≤ 6 pages) or clean automotive pill badge (7+ pages) showing the current page.
- **Dark / Light Mode:** Sun/moon toggle in the status bar – switch themes via touch. Preference is saved.
- **Automotive Warning Colors:** Values change from white → yellow → red at critical thresholds:
  - RPM > 5500 (yellow) / > 6500 (red)
  - Coolant Temp > 95°C (yellow) / > 105°C (red)
  - Engine Load > 80% (yellow) / > 95% (red)
  - Intake Temp > 50°C (yellow) / > 70°C (red)
  - Oil Temp > 120°C (yellow) / > 140°C (red)
- **Per-Page PID Queries:** Only the currently displayed PIDs are queried, minimizing ELM327 traffic.
- **Dual View Modes (Touch-Switchable):**
  - **Dashboard View:** Sleek automotive gauge cards.
  - **Debug Log View:** Real-time terminal showing raw ELM327 AT commands, responses, and connection states with a 14-line ring buffer.
- **Built-in Demo Mode:**
  - Simulates all 21 telemetry values using smooth sine wave curves without needing a physical car or OBD adapter.
  - Select **Demo** on the start screen and tap **START**, or press `d`/`D` in the Serial Monitor (115200 baud).
- **Connection Mode Selection & Protocol Portfolio:**
  - **Start screen** with a connection selector: **BT** | **WiFi** | **Demo**
  - **Select Adapter:** Scan for nearby Bluetooth devices or WiFi networks on the device itself and tap your adapter. The choice is saved and tried first on every start – no code changes needed.
  - Protocol detection runs automatically; a specific protocol can be forced via **Advanced >** (Protocol Override).
  - **Prioritized ISO 14230-4 KWP Support:** Fast, direct connection using 5-baud init (`ATSP4`) and lenient keyword handling (`ATKW0`).
  - BLE: Auto-scans and connects to known BLE OBD-II adapter names (e.g., "OBDII", "V-LINK") and automatically discovers ELM327 services.
  - WiFi: Auto-scans for known OBD-II SSIDs (open or password-protected) and cycles through common IPs/Ports (e.g., 192.168.0.1:35000).
- **Intelligent Multi-Protocol Fallback & NVS Caching:**
  - Full support for all 9 standard ELM327 protocols (v1.5 standard):
    | Protocol | ELM327 Command | Baudrate / Init | v1.5 (Recommended) | v2.1 |
    |---|---|---|:---:|:---:|
    | **SAE J1850 PWM** | `ATSP1` | 41.6 Kbaud | ✅ | ❌ |
    | **SAE J1850 VPW** | `ATSP2` | 10.4 Kbaud | ✅ | ❌ |
    | **ISO 9141-2** | `ATSP3` | 5-Baud init, 10.4 Kbaud | ✅ | ✅ |
    | **ISO 14230-4 KWP** | `ATSP4` (`ATKW0`) | 5-Baud init, 10.4 Kbaud | ✅ | ✅ |
    | **ISO 14230-4 KWP** | `ATSP5` (`ATKW0`) | Fast init, 10.4 Kbaud | ✅ | ✅ |
    | **ISO 15765-4 CAN** | `ATSP6` | 11-bit ID, 500 Kbaud | ✅ | ✅ |
    | **ISO 15765-4 CAN** | `ATSP7` | 29-bit ID, 500 Kbaud | ✅ | ✅ |
    | **ISO 15765-4 CAN** | `ATSP8` | 11-bit ID, 250 Kbaud | ✅ | ✅ |
    | **ISO 15765-4 CAN** | `ATSP9` | 29-bit ID, 250 Kbaud | ✅ | ✅ |
  - Automatic detection of adapter version via `ATI` query displayed in debug log and Serial Monitor.
  - The working protocol is saved to NVS (flash memory), allowing subsequent boots to connect directly in < 1 second!
  - The active protocol description (`ATDP`) is displayed on the connection screen and in the debug log.
- **Display Color Inversion (CYD Hardware Compatibility):**
  - Many ESP32-2432S028R ("CYD") units (especially 2-USB variants and newer batches) use IPS / "Normally Black" panels that require hardware display inversion (`tft.invertDisplay(true)` / `TFT_INVON`) so colors display accurately instead of photographic negatives (e.g. green appearing as purple/magenta, yellow as blue, and red as cyan/mint).
  - Enabled by default (`displayInverted = true`) and persists in NVS.
  - Can be toggled at runtime via the **Advanced Mode** touchscreen panel (`Invert: ON/OFF`) or by pressing `i` in the Serial Monitor (115200 baud).

---

## Hardware Requirements

| Component | Description |
|---|---|
| **Microcontroller & Screen** | ESP32-2432S028R ("Cheap Yellow Display" / CYD) with 2.8" ILI9341 SPI TFT (320x240) + XPT2046 Touch |
| **OBD-II Adapter** | ELM327-compatible Bluetooth Low Energy (BLE) or WiFi OBD-II adapter (widely available, ~€5-10). Classic Bluetooth adapters are not supported. Preferably firmware **v1.5**: many cheap "v2.1" clones lack older protocols (e.g. SAE J1850), see the protocol table above. |
| **Enclosure (optional)** | 3D-printed [ESP32 Cheap Yellow Display (CYD) Enclosure with Pen](https://www.printables.com/model/769863-esp32-cheap-yellow-display-cyd-enclosure-with-pen-) from Printables, by **aamott**, licensed under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). Not part of this repository. |
| **Tested board** | ESP32-2432S028R with both a Micro-USB and a USB-C port. Other versions of the board may need different settings. |
| **Power Supply** | 5V via the board's USB port (Micro-USB or USB-C, depending on the board version) from a car USB adapter or a 12V-to-5V step-down module |

---

## Pinout Configuration (ESP32-2432S028R)

The display pins are set in [CYD_Setup/User_Setup.h](CYD_Setup/User_Setup.h), which you copy into the TFT_eSPI library (see [Setup & Flashing](#setup--flashing)). The touch pins are set in the sketch.

### TFT Display (ILI9341, HSPI)
- **MOSI:** `GPIO 13`
- **MISO:** `GPIO 12`
- **SCLK:** `GPIO 14`
- **CS:** `GPIO 15`
- **DC:** `GPIO 2`
- **RST:** connected to the ESP32 reset (`-1`)
- **Backlight (BL):** `GPIO 21`

### Touch Controller (XPT2046)
- **TP_MOSI:** `GPIO 32`
- **TP_MISO:** `GPIO 39`
- **TP_CLK:** `GPIO 25`
- **TP_CS:** `GPIO 33`
- **TP_IRQ:** `GPIO 36`

---

## Required Libraries

Install these via the **Arduino Library Manager**:

1. **[TFT_eSPI](https://github.com/Bodmer/TFT_eSPI)** by *Bodmer*
2. **[XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen)** by *Paul Stoffregen*
3. **WiFi** (Included in the ESP32 Arduino Core)
4. **BLE** (Included in the ESP32 Arduino Core: `BLEDevice`, `BLEClient`, etc.)
5. **Preferences** (Included in the ESP32 Arduino Core)

> [!IMPORTANT]
> **TFT_eSPI must be configured for the CYD.** The Arduino IDE compiles libraries separately from the sketch, so display pins cannot be set inside the `.ino`. Copy [CYD_Setup/User_Setup.h](CYD_Setup/User_Setup.h) into the TFT_eSPI library folder (step 3 below). Without it the upload succeeds but the screen stays black; the sketch therefore stops the build with an error if the file is missing.

---

## Setup & Flashing

### 1. Arduino IDE

Tested with Arduino IDE 2.x and the ESP32 Arduino core 3.3.12 on an ESP32-2432S028R with Micro-USB and USB-C ports.

0. **Arduino IDE:** Download and install the Arduino IDE 2 from [arduino.cc](https://www.arduino.cc/).
1. **Board package:** Open the Boards Manager, search for `esp32` and install **esp32 by Espressif Systems** (not "Arduino ESP32 Boards").
2. **Libraries:** Open the Library Manager and install **[TFT_eSPI](https://github.com/Bodmer/TFT_eSPI)** by *Bodmer* and **[XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen)** by *Paul Stoffregen*.
3. **Display setup:** Copy [CYD_Setup/User_Setup.h](CYD_Setup/User_Setup.h) into the TFT_eSPI library folder and replace the existing file:
   - Windows: `Documents\Arduino\libraries\TFT_eSPI\User_Setup.h`
   - macOS / Linux: `~/Arduino/libraries/TFT_eSPI/User_Setup.h`

   Repeat this after every TFT_eSPI update, because updates overwrite the file.
4. **Open the sketch:** Download the repository as ZIP, **extract it**, and open [OBDDashboard/OBDDashboard.ino](OBDDashboard/OBDDashboard.ino). The sketch must stay inside its `OBDDashboard` folder.
5. **Board and port:** Connect the CYD with a USB **data** cable. On boards with two USB ports, the **Micro-USB** port is recommended. *(Side note: on the tested board, the USB-C port only worked with a USB-A to USB-C cable, not with a USB-C to USB-C cable.)* Select the board **ESP32 Dev Module** and the COM port that appears when you plug in the CYD.
6. **Tools menu settings:**
   - **Partition Scheme: `Huge APP (3MB No OTA/1MB SPIFFS)`** – required. The sketch (WiFi + BLE + fonts) is about 1.7 MB; the default partition only allows 1.25 MB ("Sketch too big").
   - Flash Frequency: **80MHz**
   - Upload Speed: **921600** (use **115200** if the upload fails)
7. **Upload.** If the output stays at `Connecting....`, hold the **BOOT** button on the CYD until the upload starts. The upload is done at `Hard resetting via RTS pin...`.

### Troubleshooting

| Problem | Solution |
|---|---|
| `Sketch too big` | Set **Partition Scheme** to `Huge APP (3MB No OTA/1MB SPIFFS)` (step 6). |
| `#error "TFT_eSPI is not set up for the CYD..."` | Copy `CYD_Setup/User_Setup.h` into the TFT_eSPI library folder (step 3). |
| No COM port appears | Use a USB **data** cable (many cables only charge). On boards with two USB ports, use the **Micro-USB** port, or a USB-A to USB-C cable for the USB-C port (USB-C to USB-C may not work). Install the USB-serial driver of your board (usually **CH340**, sometimes CP2102). |
| `Could not open COMx, the port is busy` / `Access denied` | Another program holds the port. Close the Serial Monitor, other Arduino IDE windows, slicers (e.g. OrcaSlicer, PrusaSlicer, Cura, Bambu Studio) and RGB software (e.g. **SignalRGB**). Check the system tray and Task Manager, many of these keep running in the background. |
| Upload works, but the screen stays black | `User_Setup.h` is missing or was overwritten by a library update (step 3). If you copied it after a previous build, close the IDE, delete the build cache (`%LOCALAPPDATA%\arduino` on Windows) and upload again. |
| Colors look like a photo negative | Toggle **Invert** in the Advanced Mode or press `i` in the Serial Monitor (see [Display Color Inversion](#features)). |

### 2. Configuration (adding your own adapter)

**Easiest way – on the device (no code changes):**
1. Plug in the adapter and switch on the ignition.
2. On the start screen, choose **BT** or **WiFi** and tap **Select Adapter >** (bottom left).
3. Wait for the scan and tap your adapter in the list. It is saved and shown on the start screen (`Adapter: …`).
4. Tap **START**. The selected adapter is tried first, then the built-in name lists.

Tap **Auto (known names)** in the same list to remove the selection again.

**In the sketch (for WiFi passwords, IPs/ports or a permanent default list):**
The firmware also tries lists of common adapter names, WiFi passwords, IPs and ports. Add your values to the lists at the top of [OBDDashboard.ino](OBDDashboard/OBDDashboard.ino) and upload the sketch again. Each entry is written in quotes and separated by a comma:

```cpp
// WiFi network name of the adapter (must match exactly, case does not matter)
static const char* WIFI_SSIDS[] = { "WIFI_OBDII", "V-LINK", ..., "OBDII", "MyAdapter" };

// WiFi passwords (tried after an open connection fails; most adapters are open)
static const char* WIFI_PASSWORDS[] = { "12345678", "MyPassword" };

// Adapter IPs and ports (see the adapter's manual or app)
static const char* OBD_HOSTS[] = { "192.168.0.1", "192.168.0.10", "192.168.1.10", "192.168.4.1" };
static const uint16_t OBD_PORTS[] = { 35000, 23, 23000, 8080 };

// Bluetooth (BLE) name: the device name only has to CONTAIN an entry, case does not matter
static const char* BT_DEVICE_NAMES[] = { "OBDII", "OBD2", "V-LINK", ..., "KONNWEI", "MyAdapter" };
```

**How to find your adapter's name** (only needed for the sketch lists; **Select Adapter** shows it on the device):
- **WiFi:** Plug in the adapter, switch on the ignition and look at the WiFi list on your phone.
- **Bluetooth:** Open the Arduino IDE **Serial Monitor** (115200 baud) with the CYD connected, select **BT** and tap **START**. All Bluetooth devices found are listed as `[BLE]   0: 'Name' (RSSI: …)`. A BLE scanner app on your phone (e.g. *nRF Connect*) works too.

> **Note:** Bluetooth needs no PIN or password. Only **Bluetooth Low Energy (BLE)** adapters are supported; many cheap "Bluetooth ELM327" adapters use classic Bluetooth and will not work. For BLE, the firmware automatically searches for known ELM327 service and characteristic UUIDs (e.g. `FFE0`, `FFF0`).

---

## How to Use

1. **In Car:**
   - Plug your ELM327 V1.5 adapter (BLE or WiFi) into your vehicle's OBD-II port and turn on the ignition.
   - Power up the ESP32 display.
   - On the **start screen**, select your connection mode (**BT**, **WiFi**, or **Demo**). Protocol detection runs fully automatically (KWP 5-Baud > KWP Fast > CAN > Legacy).
   - *(First time / adapter not found)* Tap **Select Adapter >** in the lower left corner, wait for the scan and tap your adapter. See [Configuration](#2-configuration-adding-your-own-adapter).
   - *(Optional)* Tap **Advanced >** in the lower right corner to open the **Advanced Mode**:
     - **Protocol Override:** Force a specific OBD protocol if desired (e.g. ISO 14230-4 KWP, ISO 15765-4 CAN, ISO 9141-2, SAE J1850) or keep "Auto (Recommended)".
     - **Clear Cache:** Reset the cached protocol when switching vehicles without losing your dashboard configuration.
   - Tap **START**.
   - The display connects to the adapter, locks in the protocol (or uses the cached protocol in < 1 second), and launches the Live Dashboard.
2. **Navigate Pages:** Tap the **‹** / **›** arrows on the left/right edges to switch between dashboard pages (with continuous wrap-around). Cards show `---` briefly until new data is fetched.
3. **Configure Dashboard:** Tap the **⚙ gear icon** in the status bar to open the configuration screen:
   - You'll see a **page preview** with L (left), R (right), and C (center) **slots**.
   - **Tap any slot** → a **sensor picker grid** opens showing all 21 sensors.
   - Select a sensor from the grid to assign it. Already-assigned sensors show their page number (e.g., `P2`).
   - Navigate between pages with the **[ < ]** / **[ > ]** buttons at the top (dynamically shows all configured pages + 1 empty page to add more, up to 21 pages).
   - **C mode** displays a single large card in widescreen format. It's mutually exclusive with L/R.
   - Use **CLEAR** in the picker to remove a sensor from a slot, or tap **CLEAR PAGE** at the bottom to delete the entire page in one tap.
   - If a page has no sensors left, it is automatically removed immediately so no blank pages ever remain in the middle.
   - Tap **DONE** to save and return to the dashboard.
   - Tap **DEFAULT** to restore the factory 3-page layout (RPM/Speed, Load/Throttle, Coolant/Intake).
4. **Toggle Views:** Tap the **LOG / LIVE** button in the upper-right corner to switch between telemetry cards and raw debug messages.
5. **Dark / Light Mode:** Tap the **☀ / ☾** icon in the status bar to toggle between dark and light themes. Your preference is saved.
6. **Bench Testing (No Car):** Select **Demo** on the start screen and tap **START**, or enter `d` into the Serial Monitor.

---

## Supported OBD-II PIDs

All PIDs used are **standard OBD-II**. Not every vehicle supports every PID – unsupported ones gracefully display "NO DATA".

| PID | Parameter | Unit | Formula |
|-----|-----------|------|---------|
| `010C` | Engine RPM | rpm | `(A*256+B)/4` |
| `010D` | Vehicle Speed | km/h | `A` |
| `0104` | Calculated Engine Load | % | `A*100/255` |
| `0111` | Throttle Position | % | `A*100/255` |
| `0105` | Engine Coolant Temperature | °C | `A-40` |
| `010F` | Intake Air Temperature | °C | `A-40` |
| `012F` | Fuel Tank Level | % | `A*100/255` |
| `0133` | Barometric Pressure | kPa | `A` |
| `0110` | MAF Air Flow Rate | g/s | `(A*256+B)/100` |
| `011F` | Run Time Since Start | sec | `A*256+B` |
| `0142` | Control Module Voltage | V | `(A*256+B)/1000` |
| `010A` | Fuel Pressure | kPa | `A*3` |
| `0146` | Ambient Air Temperature | °C | `A-40` |
| `015C` | Engine Oil Temperature | °C | `A-40` |
| `015E` | Engine Fuel Rate | L/h | `(A*256+B)/20` |
| `010B` | Intake Manifold Pressure (MAP) | kPa | `A` |
| `012C` | Commanded EGR | % | `A*100/255` |
| `0134` | O2 Air-Fuel Equiv. Ratio (λ) | ratio | `(A*256+B)*2/65536` |
| `0114` | O2 Sensor Bank 1 Voltage | mV | `A*5` |
| `0131` | Distance since DTC cleared | km | `A*256+B` |
| `0121` | Distance with MIL on | km | `A*256+B` |

---

## License

This project is licensed under the [MIT License](LICENSE). Feel free to adapt and expand it for your custom car dashboard builds!

The required third-party libraries are **not** included in this repository and are subject to their own licenses: [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) (FreeBSD/MIT, see its repository), [XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen) (MIT) and the [ESP32 Arduino Core](https://github.com/espressif/arduino-esp32) (LGPL-2.1 / Apache-2.0).

The 3D-printed enclosure shown in the video is not part of this repository. It was designed by **aamott** and is available on [Printables](https://www.printables.com/model/769863-esp32-cheap-yellow-display-cyd-enclosure-with-pen-) under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).
