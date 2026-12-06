// ============================================================================
//  ESP32 OBD-II Display  –  BT / WiFi / Demo
//
//  Copyright (c) 2026 whatamIdoingYT
//  SPDX-License-Identifier: MIT  (see LICENSE file in the repository root)
//
//  Provided "AS IS", WITHOUT WARRANTY OF ANY KIND. Use at your own risk.
//  Do not operate the device while driving. See README "Disclaimer & Safety".
// ============================================================================
//  Supports: BLE OBD-II adapter, WiFi OBD-II adapter, Demo mode
//  WiFi: Auto-scan of known SSIDs (see WIFI_SSIDS), TCP hosts/ports see OBD_HOSTS/OBD_PORTS
//  BLE:  Auto-scan of known device names (see BT_DEVICE_NAMES)
//  Configurable Dashboard: Up to 21 pages, 21 sensor types, L/R/Center mode
//  Touch: Page arrows, Config gear, Dark/Light toggle, Dashboard ↔ Debug Log
// ============================================================================

// ── Display configuration ───────────────────────────────────────────────────
//  The display pins are NOT set in this sketch. The Arduino IDE compiles the
//  TFT_eSPI library separately, so it only uses the library's own User_Setup.h.
//  Copy CYD_Setup/User_Setup.h from this repository into
//  Documents/Arduino/libraries/TFT_eSPI/ (replace the existing file). See README.

// ── Includes ─────────────────────────────────────────────────────────────────
#include <WiFi.h>
#include <WiFiClient.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>   // Library Manager: "XPT2046_Touchscreen" by Paul Stoffregen
#include <math.h>
#include <Preferences.h>

// Stop the build with a clear message if TFT_eSPI still uses its default setup
// (that would compile fine but leave the CYD screen black).
#if !defined(TFT_BL) || (TFT_BL != 21) || (TFT_DC != 2) || (TFT_CS != 15)
  #error "TFT_eSPI is not set up for the CYD: copy CYD_Setup/User_Setup.h into Documents/Arduino/libraries/TFT_eSPI/ (replace the existing file), see README."
#endif

// ── Touch pins for 2432S028R (CYD) – dedicated SPI bus! ─────────────────
#define TP_CLK   25
#define TP_MOSI  32
#define TP_MISO  39
#define TP_CS    33
#define TP_IRQ   36

SPIClass* touchSPI = nullptr;
XPT2046_Touchscreen* ts = nullptr;
bool touchReady = false;

// ── Connection Mode ──────────────────────────────────────────────────────────
enum ConnMode : uint8_t { CONN_BT, CONN_WIFI, CONN_DEMO };
ConnMode connMode = CONN_WIFI;   // default, user picks on start screen

// ── Protocol Override (Advanced Mode) ────────────────────────────────────────
// -1 = Auto (portfolio scan), 0–9 = forced ATSP index into allCandidates[]
int8_t forcedProtoIdx = -1;  // Default: Auto

// ── WiFi / OBD Settings ──────────────────────────────────────────────────────
// List of common WiFi SSIDs for ELM327 adapters (tried in order).
// The network name must match exactly (upper/lower case does not matter).
// To add your adapter: append its WiFi name, e.g.  "IOS-Vlink", "OBDII", "MyAdapter"
static const char* WIFI_SSIDS[] = {
  "WIFI_OBDII", "WiFi_OBDII", "V-LINK", "OBDLink", "WiFi-OBD",
  "ELM327-WiFi", "Car-WiFi", "OBD", "CLKDevices",
  "IOS-Vlink", "Android-Vlink", "OBDII"
};
static const int NUM_WIFI_SSIDS = sizeof(WIFI_SSIDS) / sizeof(WIFI_SSIDS[0]);

// WiFi passwords, tried in order after an open (password-free) connection fails.
// Most ELM327 WiFi adapters are open. If yours has a password, append it here.
// Keep at least one entry in this list.
static const char* WIFI_PASSWORDS[] = {
  "12345678"
};
static const int NUM_WIFI_PASSWORDS = sizeof(WIFI_PASSWORDS) / sizeof(WIFI_PASSWORDS[0]);

// Common OBD host IPs and ports
static const char* OBD_HOSTS[] = { "192.168.0.1", "192.168.0.10", "192.168.1.10", "192.168.4.1" };
static const int NUM_OBD_HOSTS = sizeof(OBD_HOSTS) / sizeof(OBD_HOSTS[0]);
static const uint16_t OBD_PORTS[] = { 35000, 23, 23000, 8080 };
static const int NUM_OBD_PORTS = sizeof(OBD_PORTS) / sizeof(OBD_PORTS[0]);

// Currently connected WiFi settings (filled during scan)
const char* connectedSSID = nullptr;
const char* connectedHost = nullptr;
uint16_t    connectedPort = 0;

// ── Bluetooth Settings (BLE) ────────────────────────────────────────────────
// List of common BLE names for ELM327 adapters (tried in order).
// A device matches if its name CONTAINS one of these entries (upper/lower case
// does not matter), e.g. "Vgate" also finds "Vgate iCar Pro". No PIN/password needed.
// To add your adapter: append (part of) its Bluetooth name, e.g.  "KONNWEI", "MyAdapter"
static const char* BT_DEVICE_NAMES[] = {
  "OBDII", "OBD2", "V-LINK", "OBDLink", "ELM327",
  "Vgate", "Car Scanner", "Android-OBD", "IOS-Vlink",
  "CLKDevices", "KONNWEI"
};
static const int NUM_BT_NAMES = sizeof(BT_DEVICE_NAMES) / sizeof(BT_DEVICE_NAMES[0]);
const char* connectedBTName = nullptr;

// Adapter picked on the device via "Select Adapter" (saved in NVS).
// Empty = auto (only the name lists above are used). Tried before the lists.
String savedBtName   = "";
String savedWifiSsid = "";

// ── BLE ELM327 Stream Wrapper ───────────────────────────────────────────────
// Common ELM327 BLE Service/Characteristic UUIDs
static BLEUUID BLE_SERVICE_UUIDS[] = {
  BLEUUID("FFF0"), BLEUUID("FFE0"),
  BLEUUID("E7810A71-73AE-499D-8C15-FAA9AEF0C3F2")
};
static const int NUM_BLE_SERVICES = sizeof(BLE_SERVICE_UUIDS) / sizeof(BLE_SERVICE_UUIDS[0]);

static BLEUUID BLE_CHAR_UUIDS[] = {
  BLEUUID("FFF1"), BLEUUID("FFF2"),
  BLEUUID("FFE1"),
  BLEUUID("BEF8D6C9-9C21-4C9E-B632-BD58C1009F9F")   // Vgate (service E7810A71-...)
};
static const int NUM_BLE_CHARS = sizeof(BLE_CHAR_UUIDS) / sizeof(BLE_CHAR_UUIDS[0]);

#define BLE_RX_BUF_SIZE 1024

class BLEELMStream : public Stream {
private:
  BLERemoteCharacteristic* _txChar = nullptr;
  BLERemoteCharacteristic* _rxChar = nullptr;
  uint8_t _rxBuf[BLE_RX_BUF_SIZE];
  volatile int _rxHead = 0;
  volatile int _rxTail = 0;
public:
  bool isConnected = false;

  void setCharacteristics(BLERemoteCharacteristic* tx, BLERemoteCharacteristic* rx) {
    _txChar = tx;
    _rxChar = rx;
  }

  // Called from BLE notification callback
  void onReceive(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
      int nextHead = (_rxHead + 1) % BLE_RX_BUF_SIZE;
      if (nextHead != _rxTail) {
        _rxBuf[_rxHead] = data[i];
        _rxHead = nextHead;
      }
    }
  }

  int available() override {
    return (_rxHead - _rxTail + BLE_RX_BUF_SIZE) % BLE_RX_BUF_SIZE;
  }

  int read() override {
    if (_rxHead == _rxTail) return -1;
    uint8_t c = _rxBuf[_rxTail];
    _rxTail = (_rxTail + 1) % BLE_RX_BUF_SIZE;
    return c;
  }

  int peek() override {
    if (_rxHead == _rxTail) return -1;
    return _rxBuf[_rxTail];
  }

  size_t write(uint8_t c) override {
    if (!_txChar) return 0;
    _txChar->writeValue(&c, 1);
    return 1;
  }

  size_t write(const uint8_t* buf, size_t size) override {
    if (!_txChar) return 0;
    size_t sent = 0;
    while (sent < size) {
      size_t chunk = min(size - sent, (size_t)20);  // BLE MTU limit
      _txChar->writeValue((uint8_t*)(buf + sent), chunk);
      sent += chunk;
      if (sent < size) delay(10);
    }
    return sent;
  }

  void flush() override {}

  // Discard all buffered data. Only the consumer index is modified, because
  // _rxHead is written concurrently by the BLE notification task.
  void clearBuffer() {
    _rxTail = _rxHead;
  }
};

BLEELMStream bleStream;
BLEClient* bleClient = nullptr;

// BLE notification callback
static void bleNotifyCallback(BLERemoteCharacteristic* pChar,
                               uint8_t* pData, size_t length, bool isNotify) {
  bleStream.onReceive(pData, length);
}

// Many ELM327 BLE clones only offer "write without response" on their TX characteristic
static bool bleCanWrite(BLERemoteCharacteristic* c) {
  return c->canWrite() || c->canWriteNoResponse();
}

// ── Fixed Colors (theme-independent) ─────────────────────────────────────────
#define COL_SUCCESS     0x07E0   // Green
#define COL_ERROR       0xF800   // Red
#define COL_WARNING     0xFFE0   // Yellow
#define COL_LOG_CMD     0x867F   // Purple for sent commands
#define COL_LOG_RESP    0x5E9F   // Light blue for responses
#define COL_LOG_ERR     0xFB2C   // Orange-red for errors
#define COL_LOG_INFO    0x8410   // Gray for info

// ── Theme System ─────────────────────────────────────────────────────────────
bool darkMode = true;
bool displayInverted = true;  // CYD (2432S028R) typically requires display inversion for correct colors
uint16_t colBg, colCard, colTextBright, colTextDim;
uint16_t colAccent, colDivider, colStatusBar;
uint16_t colBtnBg, colBtnActive;

void applyTheme() {
  if (darkMode) {
    colBg         = 0x0841;
    colCard       = 0x18E3;
    colTextBright = TFT_WHITE;
    colTextDim    = 0x7BEF;
    colAccent     = 0x07FF;
    colDivider    = 0x4A69;
    colStatusBar  = 0x18E3;
    colBtnBg      = 0x2124;
    colBtnActive  = 0x3186;
  } else {
    colBg         = 0xEF5D;
    colCard       = TFT_WHITE;
    colTextBright = 0x1082;
    colTextDim    = 0x8410;
    colAccent     = 0x0479;
    colDivider    = 0xC618;
    colStatusBar  = 0xDEDB;
    colBtnBg      = 0xC618;
    colBtnActive  = 0xAD55;
  }
}

// ── Display ──────────────────────────────────────────────────────────────────
TFT_eSPI tft = TFT_eSPI();
static const int SCR_W = 320;
static const int SCR_H = 240;

// ── Layout Constants ─────────────────────────────────────────────────────────
#define CARD_Y      36
#define CARD_H      178
#define CARD_W      128
#define CARD_L_X    28
#define CARD_R_X    164
#define CARD_C_X    28
#define CARD_C_W    264
#define ARROW_ZONE  28
#define DOT_Y       227

// ── Sensor Registry ─────────────────────────────────────────────────────────
#define MAX_SENSORS     21
// Real sensor values are always >= SENSOR_MIN_VALID (lowest: temperature A - 40 = -40 °C).
// All sentinel values below must stay below SENSOR_MIN_VALID so they can never
// collide with real (e.g. negative temperature) readings.
#define SENSOR_MIN_VALID    -40
#define SENSOR_NO_DATA      -999
#define SENSOR_PARSE_ERROR  -1000
#define SENSOR_INITIAL      -1001
#define PREV_FORCE_DRAW     -1002

enum ParseType : uint8_t {
  PARSE_A,            // value = A
  PARSE_A_PCT,        // value = A * 100 / 255
  PARSE_A_MINUS40,    // value = A - 40
  PARSE_A_TIMES3,     // value = A * 3
  PARSE_A_TIMES5,     // value = A * 5 (O2 narrow-band → millivolts)
  PARSE_RPM,          // value = (A*256+B) / 4
  PARSE_AB,           // value = A*256+B
  PARSE_AB_DIV2,      // value = (A*256+B) / 2 (Fuel Rate → deci-L/h)
  PARSE_AB_DIV10,     // value = (A*256+B) / 10 (MAF → deci-g/s)
  PARSE_AB_DIV100,    // value = (A*256+B) / 100 (Voltage → decivolts)
  PARSE_AB_LAMBDA,    // value = (A*256+B) * 100 / 32768 (O2 λ → centilambda)
};

struct SensorDef {
  const char* shortName;
  const char* unit;
  const char* pid;
  const char* respPrefix;
  ParseType parseType;
  uint8_t displayDiv;
  int16_t warnYellow;
  int16_t warnRed;
  bool isTemperature;
};

const SensorDef sensors[MAX_SENSORS] = {
  // ── Core (original 6) ──
  { "RPM",     "rpm",  "010C", "410C", PARSE_RPM,         1,  5500,  6500, false },
  { "SPEED",   "km/h", "010D", "410D", PARSE_A,           1,    -1,    -1, false },
  { "LOAD",    "%",    "0104", "4104", PARSE_A_PCT,        1,    80,    95, false },
  { "THRTTL",  "%",    "0111", "4111", PARSE_A_PCT,        1,    -1,    -1, false },
  { "COOLNT",  "C",    "0105", "4105", PARSE_A_MINUS40,    1,    95,   105, true  },
  { "INTAKE",  "C",    "010F", "410F", PARSE_A_MINUS40,    1,    50,    70, true  },
  // ── Extended (original extras) ──
  { "FUEL%",   "%",    "012F", "412F", PARSE_A_PCT,        1,    -1,    -1, false },
  { "BARO",    "kPa",  "0133", "4133", PARSE_A,            1,    -1,    -1, false },
  { "MAF",     "g/s",  "0110", "4110", PARSE_AB_DIV10,    10,    -1,    -1, false },
  { "RUNTME",  "sec",  "011F", "411F", PARSE_AB,           1,    -1,    -1, false },
  { "CTLVLT",  "V",    "0142", "4142", PARSE_AB_DIV100,   10,    -1,    -1, false },
  { "FUELPR",  "kPa",  "010A", "410A", PARSE_A_TIMES3,     1,    -1,    -1, false },
  // ── Very useful & widely supported ──
  { "AMBNT",   "C",    "0146", "4146", PARSE_A_MINUS40,    1,    -1,    -1, true  },
  { "OILTMP",  "C",    "015C", "415C", PARSE_A_MINUS40,    1,   120,   140, true  },
  { "FUELRT",  "L/h",  "015E", "415E", PARSE_AB_DIV2,     10,    -1,    -1, false },
  // ── Diagnostics / Tuning ──
  { "MAP",     "kPa",  "010B", "410B", PARSE_A,             1,    -1,    -1, false },
  { "EGR",     "%",    "012C", "412C", PARSE_A_PCT,         1,    -1,    -1, false },
  { "O2 LMB",  "",     "0134", "4134", PARSE_AB_LAMBDA,   100,    -1,    -1, false },
  { "O2 B1",   "mV",   "0114", "4114", PARSE_A_TIMES5,      1,    -1,    -1, false },
  { "DTC KM",  "km",   "0131", "4131", PARSE_AB,            1,    -1,    -1, false },
  { "MIL KM",  "km",   "0121", "4121", PARSE_AB,            1,    -1,    -1, false },
};

int sensorValues[MAX_SENSORS];
int prevSensorValues[MAX_SENSORS];

// ── Dashboard Configuration ─────────────────────────────────────────────────
#define MAX_PAGES    21
#define CFG_VERSION  3

struct PageConfig {
  int8_t sensorL;
  int8_t sensorR;
  int8_t sensorC;
};

PageConfig dashConfig[MAX_PAGES];
int numActivePages = 3;

// ── Objects & State ──────────────────────────────────────────────────────────
WiFiClient obdClient;
Preferences prefs;
Stream* elmStream = nullptr;   // abstracted ELM327 stream (WiFi or BT)

enum AppState { STATE_START_SCREEN, STATE_ADVANCED_PANEL, STATE_ADAPTER_SCAN, STATE_WIFI_CONNECTING,
                STATE_BT_CONNECTING, STATE_OBD_CONNECTING, STATE_CONNECTED, STATE_RUNNING };
AppState appState = STATE_START_SCREEN;

enum ViewMode { VIEW_DASHBOARD, VIEW_DEBUG, VIEW_CONFIG };
ViewMode currentView = VIEW_DASHBOARD;
bool viewJustChanged = false;

unsigned long stateEnteredAt  = 0;
unsigned long lastOBDQuery    = 0;
const unsigned long OBD_INTERVAL = 400;

int  currentPage = 0;

bool elmInitDone    = false;
bool testMode       = false;
String activeProtocolDesc = "";

int  wifiDots       = 0;
unsigned long lastDotTime = 0;

unsigned long lastTouchTime = 0;
const unsigned long TOUCH_DEBOUNCE = 400;

// Config screen state
enum ConfigState { CFG_PAGE_VIEW, CFG_SENSOR_PICK };
ConfigState configState = CFG_PAGE_VIEW;
int configPage    = 0;
int pickingSlot   = -1;   // 0=L, 1=R, 2=C

// Non-blocking OBD query state machine
enum OBDQueryState { OBDQ_IDLE, OBDQ_SEND, OBDQ_WAIT, OBDQ_PROCESS, OBDQ_DELAY, OBDQ_DRAIN };
OBDQueryState obdqState = OBDQ_IDLE;
String obdqBuf = "";
unsigned long obdqStartMs = 0;
int obdqQueue[2] = {-1, -1};   // Sensor indices to query
int obdqLen = 0;               // How many in queue
int obdqIdx = 0;               // Current queue position

// ── Start Screen Layout ──────────────────────────────────────────────────────
#define CONN_TOGGLE_Y    78
#define CONN_TOGGLE_H    28
#define CONN_TOGGLE_W    82
#define CONN_TOGGLE_GAP   8

#define START_BTN_Y      128
#define START_BTN_W      150
#define START_BTN_H       36

// ── Advanced Panel Layout ────────────────────────────────────────────────────
#define ADV_LINK_Y       226         // "Advanced >" Link Y-Position
#define ADV_LINK_X       230         // "Advanced >" Link X-Position (right side)
#define ADV_HEADER_H      24         // Header height
#define ADV_LIST_Y         46         // Protocol list start Y
#define ADV_LIST_ITEM_H    24         // Height per radio item
#define ADV_LIST_VISIBLE    6         // Visible items (6 x 24 = 144px)
#define ADV_CLEAR_BTN_Y   198        // "Clear NVS Cache" button Y
#define ADV_CLEAR_BTN_W   180        // Button width
#define ADV_CLEAR_BTN_H    28        // Button height

// ── Debug-Log Ring-Buffer ────────────────────────────────────────────────────
#define LOG_MAX_LINES  14
#define LOG_MAX_CHARS  48

struct LogEntry {
  char text[LOG_MAX_CHARS + 1];
  uint16_t color;
};

LogEntry logBuffer[LOG_MAX_LINES];
int logCount = 0;
int logHead  = 0;

void addLog(const char* text, uint16_t color) {
  char clean[LOG_MAX_CHARS + 1];
  int j = 0;
  for (int i = 0; text[i] != '\0' && j < LOG_MAX_CHARS; i++) {
    char c = text[i];
    if (c == '\r' || c == '\n') {
      if (j > 0 && clean[j - 1] != ' ') clean[j++] = ' ';
    } else {
      clean[j++] = c;
    }
  }
  clean[j] = '\0';
  strncpy(logBuffer[logHead].text, clean, LOG_MAX_CHARS);
  logBuffer[logHead].text[LOG_MAX_CHARS] = '\0';
  logBuffer[logHead].color = color;
  logHead = (logHead + 1) % LOG_MAX_LINES;
  if (logCount < LOG_MAX_LINES) logCount++;
}

void addLogStr(const String& text, uint16_t color) {
  addLog(text.c_str(), color);
}

// ── Forward Declarations ─────────────────────────────────────────────────────
void enterState(AppState newState);
void drawConfigPageView();
int getConfigMaxPages();
void drawSensorPicker();
void compactPages();
void saveConfig();
void saveTheme();
void saveDisplayInvert();
void saveForcedProto();
void drawAdvancedPanel();
void handleAdvancedTouch(int tx, int ty);
void runAdapterScan();
void drawAdapterScreen();
void handleAdapterTouch(int tx, int ty);
int parseSensorResponse(int sensorIdx, const String& cleanResp);
void buildQueryQueue();
void updateDashboardValues();
void refreshDebugLog();

// ── Helper Functions ─────────────────────────────────────────────────────────

void drawCard(int x, int y, int w, int h, uint16_t color) {
  tft.fillRoundRect(x, y, w, h, 8, color);
}

void invalidateAllPrev() {
  for (int i = 0; i < MAX_SENSORS; i++) {
    prevSensorValues[i] = PREV_FORCE_DRAW;
  }
}

// ── Value Color ──────────────────────────────────────────────────────────────

uint16_t getSensorValueColor(int sensorIdx, int value) {
  if (value < SENSOR_MIN_VALID) return colTextDim;
  const SensorDef& s = sensors[sensorIdx];
  if (s.warnRed >= 0 && value > s.warnRed) return COL_ERROR;
  if (s.warnYellow >= 0 && value > s.warnYellow) return COL_WARNING;
  return colTextBright;
}

// ── Value Formatting (with zero-padded decimals) ─────────────────────────────

String formatSensorValue(int value, int displayDiv) {
  if (displayDiv <= 1) return String(value);

  bool negative = (value < 0);
  int absVal = abs(value);
  int whole = absVal / displayDiv;
  int frac  = absVal % displayDiv;

  // Calculate number of decimal digits
  int numDec = 0;
  int d = displayDiv;
  while (d > 1) { numDec++; d /= 10; }

  char buf[16];
  if (negative) {
    snprintf(buf, sizeof(buf), "-%d.%0*d", whole, numDec, frac);
  } else {
    snprintf(buf, sizeof(buf), "%d.%0*d", whole, numDec, frac);
  }
  return String(buf);
}

// ── LOG/LIVE Toggle Button ───────────────────────────────────────────────────
#define BTN_X  258
#define BTN_Y  1
#define BTN_W  58
#define BTN_H  20

void drawToggleButton() {
  bool isDebug = (currentView == VIEW_DEBUG);
  uint16_t bg = isDebug ? colAccent : colBtnBg;
  uint16_t fg = isDebug ? TFT_BLACK : colTextDim;
  tft.fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 4, bg);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(fg, bg);
  tft.drawString(isDebug ? "LIVE" : "LOG", BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2, 2);
  tft.setTextDatum(TL_DATUM);
}

bool isTouchInButton(int tx, int ty) {
  // Limited to the status bar area (above the cards) so it does not overlap the right page arrow
  return (tx >= BTN_X - 5 && tx <= BTN_X + BTN_W + 5 && ty >= 0 && ty < CARD_Y);
}

// ── Theme Toggle ─────────────────────────────────────────────────────────────
#define THEME_X  222
#define THEME_Y  2
#define THEME_W  28
#define THEME_H  18

void drawThemeToggle() {
  int cx = THEME_X + THEME_W / 2;
  int cy = THEME_Y + THEME_H / 2;
  tft.fillRect(THEME_X, THEME_Y, THEME_W, THEME_H, colStatusBar);
  if (darkMode) {
    tft.fillCircle(cx, cy, 4, 0xFFE0);
    for (int i = 0; i < 8; i++) {
      float a = i * 0.785398f;
      int x1 = cx + (int)(6.0f * cosf(a));
      int y1 = cy + (int)(6.0f * sinf(a));
      int x2 = cx + (int)(8.0f * cosf(a));
      int y2 = cy + (int)(8.0f * sinf(a));
      tft.drawLine(x1, y1, x2, y2, 0xFFE0);
    }
  } else {
    tft.fillCircle(cx, cy, 5, colTextBright);
    tft.fillCircle(cx + 3, cy - 2, 4, colStatusBar);
  }
}

bool isTouchInThemeToggle(int tx, int ty) {
  return (tx >= THEME_X - 5 && tx <= THEME_X + THEME_W + 5 && ty >= 0 && ty <= 30);
}

// ── Gear Icon ────────────────────────────────────────────────────────────────
#define GEAR_CX  195
#define GEAR_CY  11

void drawGearIcon() {
  uint16_t col = colTextDim;
  tft.fillCircle(GEAR_CX, GEAR_CY, 4, col);
  for (int i = 0; i < 6; i++) {
    float angle = i * 1.0472f;
    int tx = GEAR_CX + (int)(6.0f * cosf(angle));
    int ty = GEAR_CY + (int)(6.0f * sinf(angle));
    tft.fillRect(tx - 1, ty - 1, 3, 3, col);
  }
  tft.fillCircle(GEAR_CX, GEAR_CY, 1, colStatusBar);
}

bool isTouchInGearIcon(int tx, int ty) {
  return (tx >= GEAR_CX - 15 && tx <= GEAR_CX + 15 && ty >= 0 && ty <= 26);
}

// ── Navigation Arrows ────────────────────────────────────────────────────────

void drawArrows() {
  int cy = CARD_Y + CARD_H / 2;
  tft.fillRect(0, CARD_Y, ARROW_ZONE, CARD_H, colBg);
  if (numActivePages > 1) {
    uint16_t col = colTextDim;
    int cx = 12;
    tft.drawLine(cx + 5, cy - 12, cx - 3, cy, col);
    tft.drawLine(cx - 3, cy, cx + 5, cy + 12, col);
    tft.drawLine(cx + 6, cy - 12, cx - 2, cy, col);
    tft.drawLine(cx - 2, cy, cx + 6, cy + 12, col);
    tft.drawLine(cx + 7, cy - 12, cx - 1, cy, col);
    tft.drawLine(cx - 1, cy, cx + 7, cy + 12, col);
  }
  tft.fillRect(SCR_W - ARROW_ZONE, CARD_Y, ARROW_ZONE, CARD_H, colBg);
  if (numActivePages > 1) {
    uint16_t col = colTextDim;
    int cx = SCR_W - 12;
    tft.drawLine(cx - 5, cy - 12, cx + 3, cy, col);
    tft.drawLine(cx + 3, cy, cx - 5, cy + 12, col);
    tft.drawLine(cx - 6, cy - 12, cx + 2, cy, col);
    tft.drawLine(cx + 2, cy, cx - 6, cy + 12, col);
    tft.drawLine(cx - 7, cy - 12, cx + 1, cy, col);
    tft.drawLine(cx + 1, cy, cx - 7, cy + 12, col);
  }
}

bool isTouchInLeftArrow(int tx, int ty) {
  return (tx >= 0 && tx <= ARROW_ZONE + 5 && ty >= CARD_Y && ty <= CARD_Y + CARD_H);
}
bool isTouchInRightArrow(int tx, int ty) {
  return (tx >= SCR_W - ARROW_ZONE - 5 && tx <= SCR_W && ty >= CARD_Y && ty <= CARD_Y + CARD_H);
}

// ── Page Indicator (Dots for <=6 pages, Pill Badge for 7+ pages) ─────────────

void drawPageDots() {
  if (numActivePages <= 0) return;

  // Clear pagination area
  tft.fillRect(SCR_W / 2 - 80, DOT_Y - 10, 160, 20, colBg);

  if (numActivePages <= 6) {
    // Elegant dots for 1-6 pages
    int dotSpacing = 16;
    int totalW = (numActivePages - 1) * dotSpacing;
    int startX = SCR_W / 2 - totalW / 2;
    for (int i = 0; i < numActivePages; i++) {
      int x = startX + i * dotSpacing;
      if (i == currentPage) tft.fillCircle(x, DOT_Y, 4, colAccent);
      else tft.drawCircle(x, DOT_Y, 3, colTextDim);
    }
  } else {
    // Automotive-style pill badge for 7+ pages (e.g. "3 / 14")
    char pBuf[16];
    snprintf(pBuf, sizeof(pBuf), "%d / %d", currentPage + 1, numActivePages);
    int badgeW = 64;
    int badgeH = 18;
    int badgeX = SCR_W / 2 - badgeW / 2;
    int badgeY = DOT_Y - badgeH / 2;
    tft.fillRoundRect(badgeX, badgeY, badgeW, badgeH, 4, colCard);
    tft.drawRoundRect(badgeX, badgeY, badgeW, badgeH, 4, colDivider);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(colTextBright, colCard);
    tft.drawString(pBuf, SCR_W / 2, DOT_Y, 2);
    tft.setTextDatum(TL_DATUM);
  }
}

// ── Loading Indicator (currently unused) ─────────────────────────────────────

void drawLoadingIndicator() {
  int cx = SCR_W / 2;
  int cy = CARD_Y + CARD_H / 2;
  int radius = 18;
  int numDots = 8;
  for (int i = 0; i < numDots; i++) {
    float angle = i * 6.2832f / numDots - 1.5708f;
    int x = cx + (int)(radius * cosf(angle));
    int y = cy + (int)(radius * sinf(angle));
    uint16_t col;
    if (i < 2) col = colAccent;
    else if (i < 4) col = colTextDim;
    else col = colDivider;
    int r = (i == 0) ? 3 : 2;
    tft.fillCircle(x, y, r, col);
  }
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(colTextDim, colBg);
  tft.drawString("Loading...", cx, cy + radius + 12, 2);
  tft.setTextDatum(TL_DATUM);
}

// ── Status Bar ───────────────────────────────────────────────────────────────

void drawStatusBar() {
  tft.fillRect(0, 0, SCR_W, 22, colStatusBar);
  // Connection type indicator
  const char* connLabel;
  uint16_t connCol;
  if (testMode) { connLabel = "DEMO"; connCol = 0xFBE0; }
  else if (connMode == CONN_BT)   { connLabel = "BT";   connCol = 0x051F; }
  else                             { connLabel = "WiFi"; connCol = COL_SUCCESS; }
  tft.setTextColor(connCol, colStatusBar);
  tft.drawString(connLabel, 8, 4, 2);
  int dotX = 8 + tft.textWidth(connLabel, 2) + 8;
  tft.fillCircle(dotX, 11, 4, connCol);
  tft.setTextColor(colTextDim, colStatusBar);
  tft.drawString("OBD-II Live", dotX + 12, 4, 2);
  drawGearIcon();
  drawThemeToggle();
  drawToggleButton();
  tft.drawFastHLine(0, 23, SCR_W, colDivider);
}

// ── Draw Cards (dynamic from config) ─────────────────────────────────────────

void drawCards() {
  if (currentPage >= numActivePages) return;
  PageConfig& pg = dashConfig[currentPage];
  bool hasL = (pg.sensorL >= 0);
  bool hasR = (pg.sensorR >= 0);
  bool hasC = (pg.sensorC >= 0);
  bool centerMode = hasC || (hasL && !hasR) || (!hasL && hasR);
  bool dualMode   = hasL && hasR && !hasC;
  bool emptyMode  = !hasL && !hasR && !hasC;

  if (emptyMode) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(colTextDim, colBg);
    tft.drawString("No sensors configured", SCR_W / 2, CARD_Y + CARD_H / 2 - 10, 2);
    tft.drawString("Tap gear icon to setup", SCR_W / 2, CARD_Y + CARD_H / 2 + 10, 2);
    tft.setTextDatum(TL_DATUM);
    return;
  }

  if (centerMode) {
    int sIdx = hasC ? pg.sensorC : (hasL ? pg.sensorL : pg.sensorR);
    drawCard(CARD_C_X, CARD_Y, CARD_C_W, CARD_H, colCard);
    int centerX = CARD_C_X + CARD_C_W / 2;
    tft.setTextColor(colAccent, colCard);
    tft.setTextDatum(TC_DATUM);
    tft.drawString(sensors[sIdx].shortName, centerX, CARD_Y + 16, 2);
    int unitY = CARD_Y + 150;
    tft.setTextColor(colTextDim, colCard);
    if (sensors[sIdx].isTemperature) {
      tft.drawString("C", centerX + 5, unitY, 2);
      tft.drawCircle(centerX - 3, unitY + 3, 2, colTextDim);
    } else {
      tft.drawString(sensors[sIdx].unit, centerX, unitY, 2);
    }
  }
  if (dualMode) {
    for (int slot = 0; slot < 2; slot++) {
      int sIdx = (slot == 0) ? pg.sensorL : pg.sensorR;
      int cx   = (slot == 0) ? CARD_L_X : CARD_R_X;
      int centerX = cx + CARD_W / 2;
      drawCard(cx, CARD_Y, CARD_W, CARD_H, colCard);
      tft.setTextColor(colAccent, colCard);
      tft.setTextDatum(TC_DATUM);
      tft.drawString(sensors[sIdx].shortName, centerX, CARD_Y + 16, 2);
      int unitY = CARD_Y + 150;
      tft.setTextColor(colTextDim, colCard);
      if (sensors[sIdx].isTemperature) {
        tft.drawString("C", centerX + 5, unitY, 2);
        tft.drawCircle(centerX - 3, unitY + 3, 2, colTextDim);
      } else {
        tft.drawString(sensors[sIdx].unit, centerX, unitY, 2);
      }
    }
  }
  tft.setTextDatum(TL_DATUM);
}

// ── ELM327 Communication (Stream-abstracted for BT & WiFi) ─────────────────

String elmRead(unsigned long timeoutMs = 2000) {
  String buf = "";
  if (!elmStream) return buf;
  unsigned long start = millis();
  while ((millis() - start) < timeoutMs) {
    while (elmStream->available()) {
      char c = elmStream->read();
      if (c == '>') return buf;
      buf += c;
    }
    delay(10);
  }
  return buf;
}

String elmCmd(const char* cmd, unsigned long timeoutMs = 2000) {
  if (!elmStream) return "";
  while (elmStream->available()) elmStream->read();
  String fullCmd = String(cmd) + "\r";
  elmStream->print(fullCmd);
  String cmdLog = "> ";
  cmdLog += cmd;
  addLogStr(cmdLog, COL_LOG_CMD);
  String resp = elmRead(timeoutMs);
  delay(40); // Let ELM327 clone settle after sending >
  String respTrimmed = resp;
  respTrimmed.trim();
  if (respTrimmed.length() > 0) {
    String respLog = "< ";
    respLog += respTrimmed;
    addLogStr(respLog, COL_LOG_RESP);
  } else {
    addLog("< (timeout/empty)", COL_LOG_ERR);
  }
  return resp;
}

bool isPositiveOBDResponse(const String& raw) {
  String clean = "";
  for (int i = 0; i < (int)raw.length(); i++) {
    char c = raw.charAt(i);
    if (c != ' ' && c != '\r' && c != '\n') clean += (char)toupper(c);
  }
  // Immediately reject negative responses or bus errors
  if (clean.indexOf("UNABLE") >= 0 ||
      clean.indexOf("ERROR") >= 0 ||
      clean.indexOf("NODATA") >= 0 ||
      clean.indexOf("STOPPED") >= 0) {
    return false;
  }
  // A valid Mode 01 PID 00 reply always contains "4100" followed by 4 data bytes.
  // (Checking for just "41" anywhere would also match unrelated data.)
  return clean.indexOf("4100") >= 0;
}

bool testCandidate(const char* protoCmd, const char* extraCmd, const char* label, uint16_t timeoutMs, uint8_t retries) {
  char tryMsg[48];
  snprintf(tryMsg, sizeof(tryMsg), "Try: %s", label);
  addLog(tryMsg, COL_LOG_INFO);
  Serial.printf("[ELM] Testing %s (%s)...\n", protoCmd, label);

  elmCmd(protoCmd, 1500);
  delay(150);
  if (extraCmd && strlen(extraCmd) > 0) {
    elmCmd(extraCmd, 1000);
    delay(100);
  }

  for (int attempt = 0; attempt < retries; attempt++) {
    if (attempt > 0) {
      Serial.printf("[ELM]   Retry %d for %s...\n", attempt + 1, protoCmd);
      delay(400);
    }
    String r = elmCmd("0100", timeoutMs);
    if (isPositiveOBDResponse(r)) {
      char okMsg[48];
      snprintf(okMsg, sizeof(okMsg), "%s OK!", label);
      addLog(okMsg, COL_SUCCESS);
      activeProtocolDesc = label;
      Serial.printf("[ELM] Protocol verified: %s!\n", label);
      return true;
    }
  }
  return false;
}

// ── Protocol Candidates (All 9 ELM327 v1.5 Protocols + Auto Fallback) ───────
struct ProtoCandidate {
  const char* cmd;
  const char* extraCmd;
  const char* label;
  uint16_t timeout;
  uint8_t retries;
};

// Candidates ordered by priority:
// Prioritizes ISO 14230-4 KWP 5-Baud first, followed by Fast Init, CAN 500k/250k, ISO 9141-2, J1850 PWM/VPW, and Auto.
static const ProtoCandidate allCandidates[] = {
  { "ATSP4", "ATKW0", "ISO 14230-4 KWP (5-Baud)", 12000, 2 }, // ISO 14230-4 KWP (5 baud init, 10.4 Kbaud)
  { "ATSP5", "ATKW0", "ISO 14230-4 KWP (Fast)",    6000, 2 }, // ISO 14230-4 KWP (fast init, 10.4 Kbaud)
  { "ATSP6", "",      "ISO 15765-4 CAN (11b 500k)", 3000, 2 }, // ISO 15765-4 CAN (11bit ID, 500 Kbaud)
  { "ATSP7", "",      "ISO 15765-4 CAN (29b 500k)", 3000, 2 }, // ISO 15765-4 CAN (29bit ID, 500 Kbaud)
  { "ATSP8", "",      "ISO 15765-4 CAN (11b 250k)", 3000, 2 }, // ISO 15765-4 CAN (11bit ID, 250 Kbaud)
  { "ATSP9", "",      "ISO 15765-4 CAN (29b 250k)", 3000, 2 }, // ISO 15765-4 CAN (29bit ID, 250 Kbaud)
  { "ATSP3", "",      "ISO 9141-2 (5-Baud)",       12000, 2 }, // ISO 9141-2 (5 baud init, 10.4 Kbaud)
  { "ATSP1", "",      "SAE J1850 PWM (41.6k)",      5000, 2 }, // SAE J1850 PWM (41.6 Kbaud)
  { "ATSP2", "",      "SAE J1850 VPW (10.4k)",      5000, 2 }, // SAE J1850 VPW (10.4 Kbaud)
  { "ATSP0", "",      "Auto SP0 (Fallback)",       10000, 1 }  // Auto search fallback
};
static const int totalCandidates = sizeof(allCandidates) / sizeof(allCandidates[0]);

bool initELM() {
  Serial.println("[ELM] Initializing ELM327...");
  addLog("ELM327 Init...", COL_LOG_INFO);
  activeProtocolDesc = "";

  // 1. Reset ELM327 and allow clone MCU time to restart
  if (elmStream) {
    elmStream->print("ATZ\r");
  }
  delay(1200);
  if (elmStream) {
    while (elmStream->available()) elmStream->read(); // Drain reset banner
  }

  // Query adapter version (e.g. ELM327 v1.5 vs v2.1)
  String elmVer = elmCmd("ATI", 1000);
  elmVer.trim();
  if (elmVer.length() > 0) {
    Serial.printf("[ELM] Adapter version: %s\n", elmVer.c_str());
    char verLog[32];
    snprintf(verLog, sizeof(verLog), "ID: %s", elmVer.c_str());
    addLog(verLog, COL_LOG_INFO);
  }

  // 2. Configure basic ELM registers
  elmCmd("ATE0", 1000);   // Echo off
  elmCmd("ATL0", 1000);   // Linefeeds off
  elmCmd("ATH0", 1000);   // Headers off
  elmCmd("ATAT1", 1000);  // Adaptive timing mode 1 (dynamically learns ECU speed)
  // NOTE: Never set ATST62 here! That artificially limits KWP 10.4k timeout to 392ms and causes failure.

  bool protocolFound = false;
  String workingProto = "";

  // 3. Fast-path: Check for saved protocol from previous successful connection
  prefs.begin("obddash", true);
  String savedProto = prefs.getString("obdproto", "");
  prefs.end();

  // If a protocol is forced in Advanced Mode, only use the saved protocol when it
  // is the same one – otherwise the user's forced choice would be silently ignored.
  bool forcedActive = (forcedProtoIdx >= 0 && forcedProtoIdx < totalCandidates);
  bool savedIsForced = forcedActive && (savedProto == allCandidates[forcedProtoIdx].cmd);

  if (savedProto.length() >= 5 && (!forcedActive || savedIsForced)) {
    char logB[32];
    snprintf(logB, sizeof(logB), "Try saved: %s", savedProto.c_str());
    addLog(logB, COL_LOG_INFO);
    Serial.printf("[ELM] Testing saved protocol: %s\n", savedProto.c_str());

    const ProtoCandidate* savedCand = nullptr;
    for (int i = 0; i < totalCandidates; i++) {
      if (savedProto == allCandidates[i].cmd) {
        savedCand = &allCandidates[i];
        break;
      }
    }

    uint16_t sTimeout = savedCand ? savedCand->timeout : 4000;
    const char* sExtra = savedCand ? savedCand->extraCmd : "";
    const char* sLabel = savedCand ? savedCand->label : savedProto.c_str();
    uint8_t sRetries = savedCand ? savedCand->retries : 2;

    if (testCandidate(savedProto.c_str(), sExtra, sLabel, sTimeout, sRetries)) {
      protocolFound = true;
      workingProto = savedProto;
      addLog("Saved proto OK!", COL_SUCCESS);
    }
  }

  // 4. Protocol Portfolio Scan
  if (!protocolFound) {
    // Advanced Mode: Forced protocol override
    // (skipped if it was already tested above as the saved protocol)
    if (forcedActive && !savedIsForced) {
      char logB[40];
      snprintf(logB, sizeof(logB), "Forced: %s", allCandidates[forcedProtoIdx].label);
      addLog(logB, COL_LOG_INFO);
      if (testCandidate(allCandidates[forcedProtoIdx].cmd,
                        allCandidates[forcedProtoIdx].extraCmd,
                        allCandidates[forcedProtoIdx].label,
                        allCandidates[forcedProtoIdx].timeout,
                        allCandidates[forcedProtoIdx].retries)) {
        protocolFound = true;
        workingProto = allCandidates[forcedProtoIdx].cmd;
      }
    }

    // Full portfolio scan (auto or fallback from forced failure)
    if (!protocolFound) {
      addLog("Scanning protocols...", COL_LOG_INFO);
      for (int i = 0; i < totalCandidates && !protocolFound; i++) {
        if (testCandidate(allCandidates[i].cmd, allCandidates[i].extraCmd, allCandidates[i].label, allCandidates[i].timeout, allCandidates[i].retries)) {
          protocolFound = true;
          workingProto = allCandidates[i].cmd;
        }
      }
    }
  }

  // 5. Finalize protocol
  if (protocolFound) {
    // Save to NVS
    prefs.begin("obddash", false);
    prefs.putString("obdproto", workingProto);
    prefs.end();
    Serial.printf("[NVS] Saved working protocol '%s'\n", workingProto.c_str());

    // Query active protocol description from ELM
    String dp = elmCmd("ATDP", 1500);
    dp.trim();
    if (dp.length() > 0 && dp.indexOf("ERROR") < 0) {
      activeProtocolDesc = dp;
      char b[48];
      snprintf(b, sizeof(b), "Bus: %s", dp.c_str());
      addLog(b, COL_SUCCESS);
    }

    // Now turn off spaces for maximum speed during data polling
    elmCmd("ATS0", 1000);
    return true;
  }

  // 6. Complete failure
  addLog("No ECU response!", COL_LOG_ERR);
  addLog("Check: Ignition ON?", COL_LOG_ERR);
  Serial.println("[ELM] All protocols failed! Check vehicle ignition / OBD connection.");
  return false;
}

// ── OBD Parsing ─────────────────────────────────────────────────────────────

int parseHexByte(const String& s, int pos) {
  if (pos + 1 >= (int)s.length()) return -1;
  // Reject non-hex characters (e.g. truncated/garbled responses) instead of
  // letting strtol silently return 0 or a partial value
  if (!isxdigit((unsigned char)s.charAt(pos)) || !isxdigit((unsigned char)s.charAt(pos + 1))) return -1;
  char buf[3] = { s.charAt(pos), s.charAt(pos + 1), 0 };
  return (int)strtol(buf, NULL, 16);
}

// Currently unused helper (raw PID query, returns whitespace-stripped response)
String queryPID(const char* pid) {
  String raw = elmCmd(pid, 5000);
  String clean = "";
  for (int i = 0; i < (int)raw.length(); i++) {
    char c = raw.charAt(i);
    if (c != ' ' && c != '\r' && c != '\n') clean += c;
  }
  Serial.printf("[OBD] PID %s -> clean='%s'\n", pid, clean.c_str());
  return clean;
}

// ── Sensor Response Parser (shared by blocking and non-blocking paths) ───────

int parseSensorResponse(int sensorIdx, const String& r) {
  if (sensorIdx < 0 || sensorIdx >= MAX_SENSORS) return SENSOR_PARSE_ERROR;
  const SensorDef& s = sensors[sensorIdx];
  int idx = r.indexOf(s.respPrefix);
  if (idx < 0) return SENSOR_PARSE_ERROR;
  int pos = idx + 4;

  switch (s.parseType) {
    case PARSE_A: {
      int a = parseHexByte(r, pos);
      return (a >= 0) ? a : SENSOR_PARSE_ERROR;
    }
    case PARSE_A_PCT: {
      int a = parseHexByte(r, pos);
      return (a >= 0) ? (a * 100 / 255) : SENSOR_PARSE_ERROR;
    }
    case PARSE_A_MINUS40: {
      int a = parseHexByte(r, pos);
      return (a >= 0) ? (a - 40) : SENSOR_PARSE_ERROR;
    }
    case PARSE_A_TIMES3: {
      int a = parseHexByte(r, pos);
      return (a >= 0) ? (a * 3) : SENSOR_PARSE_ERROR;
    }
    case PARSE_A_TIMES5: {
      int a = parseHexByte(r, pos);
      return (a >= 0) ? (a * 5) : SENSOR_PARSE_ERROR;
    }
    case PARSE_RPM: {
      int a = parseHexByte(r, pos);
      int b = parseHexByte(r, pos + 2);
      return (a >= 0 && b >= 0) ? ((a * 256 + b) / 4) : SENSOR_PARSE_ERROR;
    }
    case PARSE_AB: {
      int a = parseHexByte(r, pos);
      int b = parseHexByte(r, pos + 2);
      return (a >= 0 && b >= 0) ? (a * 256 + b) : SENSOR_PARSE_ERROR;
    }
    case PARSE_AB_DIV2: {
      int a = parseHexByte(r, pos);
      int b = parseHexByte(r, pos + 2);
      return (a >= 0 && b >= 0) ? ((a * 256 + b) / 2) : SENSOR_PARSE_ERROR;
    }
    case PARSE_AB_DIV10: {
      int a = parseHexByte(r, pos);
      int b = parseHexByte(r, pos + 2);
      return (a >= 0 && b >= 0) ? ((a * 256 + b) / 10) : SENSOR_PARSE_ERROR;
    }
    case PARSE_AB_DIV100: {
      int a = parseHexByte(r, pos);
      int b = parseHexByte(r, pos + 2);
      return (a >= 0 && b >= 0) ? ((a * 256 + b) / 100) : SENSOR_PARSE_ERROR;
    }
    case PARSE_AB_LAMBDA: {
      int a = parseHexByte(r, pos);
      int b = parseHexByte(r, pos + 2);
      return (a >= 0 && b >= 0) ? ((a * 256 + b) * 100 / 32768) : SENSOR_PARSE_ERROR;
    }
    default: return SENSOR_PARSE_ERROR;
  }
}

// ── Blocking Sensor Reader (currently unused; runtime uses the non-blocking path) ─

int readSensorBlocking(int sensorIdx) {
  if (sensorIdx < 0 || sensorIdx >= MAX_SENSORS) return SENSOR_PARSE_ERROR;
  String raw = elmCmd(sensors[sensorIdx].pid, 5000);
  String clean = "";
  for (int i = 0; i < (int)raw.length(); i++) {
    char c = raw.charAt(i);
    if (c != ' ' && c != '\r' && c != '\n') clean += c;
  }
  return parseSensorResponse(sensorIdx, clean);
}

// ── Non-Blocking OBD Query Helpers ───────────────────────────────────────────

void buildQueryQueue() {
  obdqLen = 0;
  obdqIdx = 0;
  if (currentPage >= numActivePages) return;
  PageConfig& pg = dashConfig[currentPage];
  if (pg.sensorC >= 0) {
    obdqQueue[obdqLen++] = pg.sensorC;
  } else {
    if (pg.sensorL >= 0) obdqQueue[obdqLen++] = pg.sensorL;
    if (pg.sensorR >= 0) obdqQueue[obdqLen++] = pg.sensorR;
  }
}

void processOBDNonBlocking() {
  unsigned long now = millis();

  switch (obdqState) {
    case OBDQ_IDLE: {
      if (now - lastOBDQuery >= OBD_INTERVAL) {
        lastOBDQuery = now;
        buildQueryQueue();
        if (obdqLen > 0) {
          obdqState = OBDQ_SEND;
        }
      }
      break;
    }

    case OBDQ_SEND: {
      int sIdx = obdqQueue[obdqIdx];
      if (!elmStream) { obdqState = OBDQ_IDLE; break; }
      // Flush any residual data
      while (elmStream->available()) elmStream->read();
      // Send PID command
      String fullCmd = String(sensors[sIdx].pid) + "\r";
      elmStream->print(fullCmd);
      // Log
      char logBuf[24];
      snprintf(logBuf, sizeof(logBuf), "> %s", sensors[sIdx].pid);
      addLog(logBuf, COL_LOG_CMD);

      obdqBuf = "";
      obdqStartMs = now;
      obdqState = OBDQ_WAIT;
      break;
    }

    case OBDQ_WAIT: {
      if (!elmStream) { obdqState = OBDQ_IDLE; break; }
      // Non-blocking read: consume available bytes, return immediately
      while (elmStream->available()) {
        char c = elmStream->read();
        if (c == '>') {
          obdqState = OBDQ_PROCESS;
          return;  // Process on next loop iteration
        }
        obdqBuf += c;
      }
      // Timeout check (3 seconds per PID once protocol is locked)
      if (now - obdqStartMs > 3000) {
        addLog("< (timeout)", COL_LOG_ERR);
        obdqState = OBDQ_PROCESS;
      }
      break;
    }

    case OBDQ_PROCESS: {
      int sIdx = obdqQueue[obdqIdx];

      // Log response
      String trimmed = obdqBuf;
      trimmed.trim();
      if (trimmed.length() > 0) {
        String logResp = "< " + trimmed;
        addLogStr(logResp, COL_LOG_RESP);
      }

      // Clean and parse
      String clean = "";
      for (int i = 0; i < (int)obdqBuf.length(); i++) {
        char c = obdqBuf.charAt(i);
        if (c != ' ' && c != '\r' && c != '\n') clean += c;
      }
      clean.toUpperCase();
      Serial.printf("[OBD] PID %s -> clean='%s'\n", sensors[sIdx].pid, clean.c_str());

      int val = parseSensorResponse(sIdx, clean);
      if (val != SENSOR_PARSE_ERROR) {
        sensorValues[sIdx] = val;
      } else if (sensorValues[sIdx] == SENSOR_INITIAL) {
        sensorValues[sIdx] = SENSOR_NO_DATA;
      }

      // Advance queue
      obdqIdx++;
      if (obdqIdx < obdqLen) {
        obdqStartMs = millis();
        obdqState = OBDQ_DELAY;  // Wait before next sensor
      } else {
        obdqState = OBDQ_IDLE;  // All done
        // Update display
        if (currentView == VIEW_DASHBOARD) updateDashboardValues();
        else if (currentView == VIEW_DEBUG) refreshDebugLog();
      }
      obdqBuf = "";
      break;
    }

    case OBDQ_DELAY: {
      if (now - obdqStartMs >= 60) {
        obdqState = OBDQ_SEND;
      }
      break;
    }

    case OBDQ_DRAIN: {
      // A page switch interrupted a running query. Wait for the ELM327 prompt
      // of that query (discarding its response) before sending a new command –
      // otherwise the ELM327 aborts the new command with "STOPPED".
      if (!elmStream) { obdqState = OBDQ_IDLE; break; }
      while (elmStream->available()) {
        if (elmStream->read() == '>') {
          obdqState = OBDQ_IDLE;
          return;
        }
      }
      // Same timeout as OBDQ_WAIT (obdqStartMs is still from the interrupted query)
      if (now - obdqStartMs > 3000) {
        obdqState = OBDQ_IDLE;
      }
      break;
    }
  }
}

// ── Test Mode Value Generation (all 21 sensors) ─────────────────────────────

void generateTestValues() {
  unsigned long now = millis();
  float t1 = (float)(now % 10000) / 10000.0f;
  float t2 = (float)(now % 15000) / 15000.0f;
  float t3 = (float)(now % 12000) / 12000.0f;

  sensorValues[0]  = 600  + (int)(1950.0f * (1.0f + sinf(t1 * 6.2832f)));
  sensorValues[1]  = (int)(60.0f * (1.0f + sinf(t2 * 6.2832f)));
  sensorValues[2]  = 15   + (int)(35.0f * (1.0f + sinf(t1 * 6.2832f * 0.7f)));
  sensorValues[3]  = (int)(50.0f * (1.0f + sinf(t2 * 6.2832f * 1.3f)));
  sensorValues[4]  = 70   + (int)(17.5f * (1.0f + sinf(t1 * 6.2832f * 0.3f)));
  sensorValues[5]  = 20   + (int)(17.5f * (1.0f + sinf(t2 * 6.2832f * 0.5f)));
  sensorValues[6]  = 30   + (int)(30.0f * (1.0f + sinf(t3 * 6.2832f * 0.15f)));
  sensorValues[7]  = 95   + (int)(8.0f * sinf(t3 * 6.2832f * 0.2f));
  sensorValues[8]  = 30   + (int)(70.0f * (1.0f + sinf(t1 * 6.2832f * 0.6f)));
  sensorValues[9]  = (int)(now / 1000);
  sensorValues[10] = 135  + (int)(8.0f * sinf(t2 * 6.2832f * 0.1f));
  sensorValues[11] = 200  + (int)(100.0f * sinf(t3 * 6.2832f * 0.3f));
  // Very useful
  sensorValues[12] = 15   + (int)(15.0f * sinf(t3 * 6.2832f * 0.25f));
  sensorValues[13] = 80   + (int)(20.0f * (1.0f + sinf(t1 * 6.2832f * 0.2f)));
  sensorValues[14] = 20   + (int)(30.0f * (1.0f + sinf(t2 * 6.2832f * 0.4f)));
  // Diagnostics / Tuning
  sensorValues[15] = 90   + (int)(15.0f * sinf(t3 * 6.2832f * 0.3f));
  sensorValues[16] = (int)(25.0f * (1.0f + sinf(t1 * 6.2832f * 0.5f)));
  sensorValues[17] = 95   + (int)(10.0f * sinf(t2 * 6.2832f * 0.15f));
  sensorValues[18] = 400  + (int)(250.0f * sinf(t3 * 6.2832f * 0.35f));
  sensorValues[19] = 500  + (int)(100.0f * t1);
  sensorValues[20] = 0;
}

// ── UI: Start Screen (Connection Mode Selector) ─────────────────────────────
void drawStartScreen() {
  tft.fillScreen(colBg);
  int cx = SCR_W / 2;

  // ── Top accent bar (tachometer-style green → yellow → red gradient) ──
  int barY = 3;
  int barH = 5;
  int barMargin = 45;
  int barW = SCR_W - 2 * barMargin;
  for (int x = 0; x < barW; x++) {
    float p = (float)x / (float)barW;
    uint16_t col;
    if (p < 0.50f)      col = darkMode ? 0x02A0 : 0x0480;   // green
    else if (p < 0.75f) col = darkMode ? 0x4A00 : 0x8400;   // amber
    else                 col = darkMode ? 0x5000 : 0xA000;   // red
    tft.drawFastVLine(barMargin + x, barY, barH, col);
  }
  // Rounded end caps
  tft.fillCircle(barMargin, barY + barH / 2, barH / 2, darkMode ? 0x02A0 : 0x0480);
  tft.fillCircle(barMargin + barW - 1, barY + barH / 2, barH / 2, darkMode ? 0x5000 : 0xA000);

  // ── HUD corner brackets (diagnostic scanner feel) ──
  uint16_t bCol = colTextDim;
  int bLen = 14;
  int bInset = 8;
  // Top-left
  tft.drawFastHLine(bInset, 10, bLen, bCol);
  tft.drawFastVLine(bInset, 10, bLen - 4, bCol);
  // Top-right
  tft.drawFastHLine(SCR_W - bInset - bLen, 10, bLen, bCol);
  tft.drawFastVLine(SCR_W - bInset - 1, 10, bLen - 4, bCol);
  // Mid-left
  tft.drawFastHLine(bInset, 58, bLen, bCol);
  tft.drawFastVLine(bInset, 58 - bLen + 4, bLen - 4, bCol);
  // Mid-right
  tft.drawFastHLine(SCR_W - bInset - bLen, 58, bLen, bCol);
  tft.drawFastVLine(SCR_W - bInset - 1, 58 - bLen + 4, bLen - 4, bCol);

  // ── Title: "OBD-II" (large) ──
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(colTextBright, colBg);
  tft.drawString("OBD-II", cx, 14, 4);

  // ── Subtitle: "DISPLAY" (accent-colored) ──
  tft.setTextColor(colAccent, colBg);
  tft.drawString("DISPLAY", cx, 38, 2);

  // ── Decorative separator line ──
  int sepY = 54;
  tft.drawFastHLine(50, sepY, SCR_W - 100, colDivider);
  tft.fillCircle(cx, sepY, 3, colAccent);
  tft.fillCircle(cx - 30, sepY, 1, colAccent);
  tft.fillCircle(cx + 30, sepY, 1, colAccent);

  // ── 1. Connection Mode Selection ──
  tft.setTextColor(colTextDim, colBg);
  tft.drawString("Connection Mode", cx, 62, 2);

  const char* connLabels[3] = { "BT", "WiFi", "Demo" };
  int totalConnW = 3 * CONN_TOGGLE_W + 2 * CONN_TOGGLE_GAP;
  int startConnX = (SCR_W - totalConnW) / 2;

  for (int i = 0; i < 3; i++) {
    int x = startConnX + i * (CONN_TOGGLE_W + CONN_TOGGLE_GAP);
    bool selected = ((int)connMode == i);
    uint16_t bg = selected ? colAccent : colCard;
    uint16_t fg = selected ? TFT_BLACK : colTextDim;
    uint16_t border = selected ? colAccent : colDivider;

    tft.fillRoundRect(x, CONN_TOGGLE_Y, CONN_TOGGLE_W, CONN_TOGGLE_H, 6, bg);
    tft.drawRoundRect(x, CONN_TOGGLE_Y, CONN_TOGGLE_W, CONN_TOGGLE_H, 6, border);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(fg, bg);
    tft.drawString(connLabels[i], x + CONN_TOGGLE_W / 2, CONN_TOGGLE_Y + CONN_TOGGLE_H / 2, 2);
  }

  // ── 2. Auto Protocol Info ──
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(colTextDim, colBg);
  tft.drawString("Auto Protocol Detection", cx, 114, 2);

  // ── 3. START Button ──
  int sx = (SCR_W - START_BTN_W) / 2;
  tft.fillRoundRect(sx, START_BTN_Y, START_BTN_W, START_BTN_H, 8, COL_SUCCESS);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_BLACK, COL_SUCCESS);
  tft.drawString("START", sx + START_BTN_W / 2, START_BTN_Y + START_BTN_H / 2, 4);

  // ── 4. Footer Hint ──
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(colTextDim, colBg);
  if (forcedProtoIdx >= 0 && forcedProtoIdx < totalCandidates) {
    char hint[48];
    snprintf(hint, sizeof(hint), "Forced: %s", allCandidates[forcedProtoIdx].label);
    tft.drawString(hint, cx, 178, 1);
  } else {
    tft.drawString("Auto Protocol (KWP > CAN > Legacy)", cx, 178, 1);
  }

  // ── 5. Advanced Mode Link ──
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(colTextDim, colBg);
  tft.drawString("Advanced >", SCR_W - 12, ADV_LINK_Y, 1);

  // ── 6. Adapter selection (BT / WiFi only) ──
  if (connMode != CONN_DEMO) {
    const String& saved = (connMode == CONN_BT) ? savedBtName : savedWifiSsid;
    char info[48];
    if (saved.length() > 0) snprintf(info, sizeof(info), "Adapter: %.28s", saved.c_str());
    else                    snprintf(info, sizeof(info), "Adapter: Auto (known names)");
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(saved.length() > 0 ? colAccent : colTextDim, colBg);
    tft.drawString(info, cx, 194, 1);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(colAccent, colBg);
    tft.drawString("Select Adapter >", 12, ADV_LINK_Y, 1);
  }

  tft.setTextDatum(TL_DATUM);
}

bool isTouchInConnToggle(int tx, int ty, int idx) {
  int totalW = 3 * CONN_TOGGLE_W + 2 * CONN_TOGGLE_GAP;
  int startX = (SCR_W - totalW) / 2;
  int x = startX + idx * (CONN_TOGGLE_W + CONN_TOGGLE_GAP);
  return (tx >= x - 5 && tx <= x + CONN_TOGGLE_W + 5 &&
          ty >= CONN_TOGGLE_Y - 6 && ty <= CONN_TOGGLE_Y + CONN_TOGGLE_H + 6);
}

bool isTouchInAdvancedLink(int tx, int ty) {
  return (tx >= ADV_LINK_X - 10 && tx <= SCR_W &&
          ty >= ADV_LINK_Y - 8 && ty <= SCR_H);
}

bool isTouchInAdapterLink(int tx, int ty) {
  return (connMode != CONN_DEMO && tx <= 120 && ty >= ADV_LINK_Y - 8 && ty <= SCR_H);
}

bool isTouchInStartButton(int tx, int ty) {
  int sx = (SCR_W - START_BTN_W) / 2;
  return (tx >= sx - 6 && tx <= sx + START_BTN_W + 6 &&
          ty >= START_BTN_Y - 6 && ty <= START_BTN_Y + START_BTN_H + 6);
}

// ── Advanced Panel: Protocol Override Screen ────────────────────────────────

int advScrollOffset = 0;  // Scroll offset for protocol list

void drawAdvancedPanel() {
  tft.fillScreen(colBg);
  int cx = SCR_W / 2;

  // ── Header ──
  tft.fillRect(0, 0, SCR_W, ADV_HEADER_H, colCard);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(colAccent, colCard);
  tft.drawString("< Back", 8, ADV_HEADER_H / 2, 2);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(colTextBright, colCard);
  tft.drawString("Advanced Mode", SCR_W - 8, ADV_HEADER_H / 2, 2);
  tft.drawFastHLine(0, ADV_HEADER_H, SCR_W, colDivider);

  // ── Section Label ──
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(colAccent, colBg);
  tft.drawString("Protocol Override", 12, ADV_HEADER_H + 4, 2);

  // ── Radio Button List ──
  // Total items: "Auto" + totalCandidates (10) = 11
  int totalItems = 1 + totalCandidates;  // Index 0 = Auto, 1..10 = allCandidates[0..9]
  int maxScroll = totalItems - ADV_LIST_VISIBLE;
  if (maxScroll < 0) maxScroll = 0;
  if (advScrollOffset > maxScroll) advScrollOffset = maxScroll;
  if (advScrollOffset < 0) advScrollOffset = 0;

  for (int v = 0; v < ADV_LIST_VISIBLE && (v + advScrollOffset) < totalItems; v++) {
    int itemIdx = v + advScrollOffset;
    int y = ADV_LIST_Y + v * ADV_LIST_ITEM_H;
    bool selected;
    const char* label;

    if (itemIdx == 0) {
      // "Auto (Recommended)" option
      selected = (forcedProtoIdx == -1);
      label = "Auto (Recommended)";
    } else {
      // Protocol from allCandidates[itemIdx - 1]
      int protoIdx = itemIdx - 1;
      selected = (forcedProtoIdx == protoIdx);
      label = allCandidates[protoIdx].label;
    }

    // Radio button circle
    int radioX = 18;
    int radioY = y + ADV_LIST_ITEM_H / 2;
    if (selected) {
      tft.fillCircle(radioX, radioY, 6, colAccent);
      tft.fillCircle(radioX, radioY, 3, colBg);
      tft.fillCircle(radioX, radioY, 2, colAccent);
    } else {
      tft.drawCircle(radioX, radioY, 6, colTextDim);
    }

    // Label text
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(selected ? colTextBright : colTextDim, colBg);
    tft.drawString(label, 32, radioY, 2);

    // Subtle separator
    if (v < ADV_LIST_VISIBLE - 1 && (v + advScrollOffset + 1) < totalItems) {
      tft.drawFastHLine(32, y + ADV_LIST_ITEM_H - 1, SCR_W - 74, colDivider);
    }
  }

  // ── Scroll Indicators / Buttons ──
  int scrollBtnX = SCR_W - 36;
  int scrollBtnW = 30;
  if (advScrollOffset > 0) {
    // Up arrow button
    int upY = ADV_LIST_Y + 2;
    tft.fillRoundRect(scrollBtnX, upY, scrollBtnW, 24, 4, colCard);
    tft.drawRoundRect(scrollBtnX, upY, scrollBtnW, 24, 4, colDivider);
    tft.fillTriangle(scrollBtnX + 15, upY + 6,
                     scrollBtnX + 7,  upY + 18,
                     scrollBtnX + 23, upY + 18, colAccent);
  }
  if (advScrollOffset < maxScroll) {
    // Down arrow button
    int downY = ADV_LIST_Y + ADV_LIST_VISIBLE * ADV_LIST_ITEM_H - 26;
    tft.fillRoundRect(scrollBtnX, downY, scrollBtnW, 24, 4, colCard);
    tft.drawRoundRect(scrollBtnX, downY, scrollBtnW, 24, 4, colDivider);
    tft.fillTriangle(scrollBtnX + 15, downY + 18,
                     scrollBtnX + 7,  downY + 6,
                     scrollBtnX + 23, downY + 6, colAccent);
  }

  // ── Bottom Action Buttons ──
  int btnW = 140;
  int btn1X = 15;
  int btn2X = 165;

  // Button 1: Clear NVS Cache
  tft.fillRoundRect(btn1X, ADV_CLEAR_BTN_Y, btnW, ADV_CLEAR_BTN_H, 6, colCard);
  tft.drawRoundRect(btn1X, ADV_CLEAR_BTN_Y, btnW, ADV_CLEAR_BTN_H, 6, colDivider);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colTextDim, colCard);
  tft.drawString("Clear Cache", btn1X + btnW / 2, ADV_CLEAR_BTN_Y + ADV_CLEAR_BTN_H / 2, 2);

  // Button 2: Invert Colors Toggle
  tft.fillRoundRect(btn2X, ADV_CLEAR_BTN_Y, btnW, ADV_CLEAR_BTN_H, 6, colCard);
  tft.drawRoundRect(btn2X, ADV_CLEAR_BTN_Y, btnW, ADV_CLEAR_BTN_H, 6, colDivider);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(displayInverted ? colAccent : colTextDim, colCard);
  tft.drawString(displayInverted ? "Invert: ON" : "Invert: OFF", btn2X + btnW / 2, ADV_CLEAR_BTN_Y + ADV_CLEAR_BTN_H / 2, 2);

  tft.setTextDatum(TL_DATUM);
}

void handleAdvancedTouch(int tx, int ty) {
  // ── Back Button ──
  if (tx < 80 && ty < ADV_HEADER_H + 6) {
    Serial.println("[UI] Advanced: Back");
    enterState(STATE_START_SCREEN);
    return;
  }

  // ── Bottom Action Buttons Touch ──
  int btnW = 140;
  int btn1X = 15;
  int btn2X = 165;

  // Clear NVS Cache Button
  if (tx >= btn1X - 5 && tx <= btn1X + btnW + 5 &&
      ty >= ADV_CLEAR_BTN_Y - 6 && ty <= ADV_CLEAR_BTN_Y + ADV_CLEAR_BTN_H + 6) {
    Serial.println("[UI] Advanced: Clear NVS Cache");
    prefs.begin("obddash", false);
    prefs.remove("obdproto");
    prefs.end();
    // Visual feedback: flash button green
    tft.fillRoundRect(btn1X, ADV_CLEAR_BTN_Y, btnW, ADV_CLEAR_BTN_H, 6, COL_SUCCESS);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_BLACK, COL_SUCCESS);
    tft.drawString("Cleared!", btn1X + btnW / 2, ADV_CLEAR_BTN_Y + ADV_CLEAR_BTN_H / 2, 2);
    tft.setTextDatum(TL_DATUM);
    delay(800);
    drawAdvancedPanel();  // Redraw normal state
    return;
  }

  // Invert Colors Toggle Button
  if (tx >= btn2X - 5 && tx <= btn2X + btnW + 5 &&
      ty >= ADV_CLEAR_BTN_Y - 6 && ty <= ADV_CLEAR_BTN_Y + ADV_CLEAR_BTN_H + 6) {
    displayInverted = !displayInverted;
    tft.invertDisplay(displayInverted);
    saveDisplayInvert();
    Serial.printf("[UI] Advanced: Display inversion toggled -> %s\n", displayInverted ? "ON" : "OFF");
    drawAdvancedPanel();
    return;
  }

  // ── Radio Button List / Scroll Touch ──
  int listBottom = ADV_LIST_Y + ADV_LIST_VISIBLE * ADV_LIST_ITEM_H;
  if (ty >= ADV_LIST_Y && ty < listBottom) {
    int totalItems = 1 + totalCandidates;
    int maxScroll = totalItems - ADV_LIST_VISIBLE;
    if (maxScroll < 0) maxScroll = 0;

    // Scroll buttons on right side (tx >= SCR_W - 45)
    if (tx >= SCR_W - 45) {
      int midY = ADV_LIST_Y + (ADV_LIST_VISIBLE * ADV_LIST_ITEM_H) / 2;
      if (ty < midY && advScrollOffset > 0) {
        advScrollOffset--;
        drawAdvancedPanel();
        return;
      } else if (ty >= midY && advScrollOffset < maxScroll) {
        advScrollOffset++;
        drawAdvancedPanel();
        return;
      }
    }

    // Item selection
    int visIdx = (ty - ADV_LIST_Y) / ADV_LIST_ITEM_H;
    int itemIdx = visIdx + advScrollOffset;
    if (itemIdx >= 0 && itemIdx < totalItems) {
      if (itemIdx == 0) {
        forcedProtoIdx = -1;  // Auto
      } else {
        forcedProtoIdx = itemIdx - 1;  // Specific protocol
      }
      saveForcedProto();
      Serial.printf("[UI] Advanced: forcedProtoIdx=%d\n", (int)forcedProtoIdx);
      drawAdvancedPanel();
      return;
    }
  }
}

// ── Adapter Selection: scan, list, tap to save ─────────────────────────────

#define SCAN_MAX_ITEMS 20
String scanNames[SCAN_MAX_ITEMS];
int    scanRssi[SCAN_MAX_ITEMS];
int    scanCount = 0;
int    adapterScroll = 0;

static const String& adapterSaved() {
  return (connMode == CONN_BT) ? savedBtName : savedWifiSsid;
}

// Saved adapter is shown as its own list entry if it was not found in this scan
static bool adapterSavedMissing() {
  const String& saved = adapterSaved();
  if (saved.length() == 0) return false;
  for (int i = 0; i < scanCount; i++) {
    if (scanNames[i].equalsIgnoreCase(saved)) return false;
  }
  return true;
}

// Items: 0 = "Auto", [saved but not found], then scan results (strongest first)
static int adapterItemCount() {
  return 1 + (adapterSavedMissing() ? 1 : 0) + scanCount;
}

// Returns the adapter name of a list item ("" = Auto). rssiOut = 0 if unknown.
static String adapterItemName(int idx, int* rssiOut) {
  *rssiOut = 0;
  if (idx <= 0) return "";
  idx--;
  if (adapterSavedMissing()) {
    if (idx == 0) return adapterSaved();
    idx--;
  }
  if (idx >= 0 && idx < scanCount) {
    *rssiOut = scanRssi[idx];
    return scanNames[idx];
  }
  return "";
}

static void addScanResult(const String& name, int rssi) {
  if (name.length() == 0) return;
  for (int i = 0; i < scanCount; i++) {
    if (scanNames[i].equalsIgnoreCase(name)) {
      if (rssi > scanRssi[i]) scanRssi[i] = rssi;
      return;
    }
  }
  if (scanCount < SCAN_MAX_ITEMS) {
    scanNames[scanCount] = name;
    scanRssi[scanCount] = rssi;
    scanCount++;
    return;
  }
  // List full: replace the weakest entry if this one is stronger
  int weakest = 0;
  for (int i = 1; i < scanCount; i++) {
    if (scanRssi[i] < scanRssi[weakest]) weakest = i;
  }
  if (rssi > scanRssi[weakest]) {
    scanNames[weakest] = name;
    scanRssi[weakest] = rssi;
  }
}

static void sortScanResults() {
  // Strongest signal first (insertion sort, max. 20 items)
  for (int i = 1; i < scanCount; i++) {
    String n = scanNames[i];
    int r = scanRssi[i];
    int j = i - 1;
    while (j >= 0 && scanRssi[j] < r) {
      scanNames[j + 1] = scanNames[j];
      scanRssi[j + 1] = scanRssi[j];
      j--;
    }
    scanNames[j + 1] = n;
    scanRssi[j + 1] = r;
  }
}

static void drawAdapterHeader() {
  tft.fillScreen(colBg);
  tft.fillRect(0, 0, SCR_W, ADV_HEADER_H, colCard);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(colAccent, colCard);
  tft.drawString("< Back", 8, ADV_HEADER_H / 2, 2);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(colTextBright, colCard);
  tft.drawString(connMode == CONN_BT ? "Select BT Adapter" : "Select WiFi Adapter",
                 SCR_W - 8, ADV_HEADER_H / 2, 2);
  tft.drawFastHLine(0, ADV_HEADER_H, SCR_W, colDivider);
}

void saveAdapterChoice(const String& name) {
  bool bt = (connMode == CONN_BT);
  const char* key = bt ? "bt_name" : "wifi_ssid";
  if (bt) savedBtName = name;
  else    savedWifiSsid = name;
  prefs.begin("obddash", false);
  if (name.length() > 0) prefs.putString(key, name);
  else                   prefs.remove(key);
  prefs.end();
  Serial.printf("[NVS] Saved %s adapter: '%s'\n", bt ? "BT" : "WiFi",
                name.length() > 0 ? name.c_str() : "(auto)");
}

// Blocking scan (BLE ~5 s, WiFi ~3 s), then shows the result list
void runAdapterScan() {
  bool bt = (connMode == CONN_BT);
  drawAdapterHeader();
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colAccent, colBg);
  tft.drawString(bt ? "Scanning Bluetooth (5s) ..." : "Scanning WiFi ...", SCR_W / 2, 110, 2);
  tft.setTextColor(colTextDim, colBg);
  tft.drawString("Adapter plugged in, ignition on?", SCR_W / 2, 135, 2);
  tft.setTextDatum(TL_DATUM);

  scanCount = 0;
  adapterScroll = 0;

  if (bt) {
    Serial.println("[Scan] BLE scan for adapter selection...");
    BLEDevice::init("ESP32_OBD");
    BLEScan* pScan = BLEDevice::getScan();
    pScan->setActiveScan(true);
    pScan->setInterval(100);
    pScan->setWindow(99);
    BLEScanResults* results = pScan->start(5, false);
    int n = results->getCount();
    for (int i = 0; i < n; i++) {
      BLEAdvertisedDevice d = results->getDevice(i);
      String name = d.getName().c_str();
      Serial.printf("[Scan]   '%s' (RSSI: %d)\n", name.c_str(), d.getRSSI());
      addScanResult(name, d.getRSSI());
    }
    pScan->clearResults();
    pScan->stop();
  } else {
    Serial.println("[Scan] WiFi scan for adapter selection...");
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true);
    delay(100);
    int n = WiFi.scanNetworks();
    for (int i = 0; i < n; i++) {
      Serial.printf("[Scan]   '%s' (RSSI: %d)\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i));
      addScanResult(WiFi.SSID(i), WiFi.RSSI(i));
    }
    WiFi.scanDelete();
    WiFi.mode(WIFI_OFF);   // radio off again; START switches it back on
  }

  sortScanResults();
  Serial.printf("[Scan] %d named devices found\n", scanCount);
  drawAdapterScreen();
}

void drawAdapterScreen() {
  drawAdapterHeader();
  const String& saved = adapterSaved();

  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(colAccent, colBg);
  tft.drawString(scanCount > 0 ? "Tap your adapter:" : "Nothing found - adapter on?",
                 12, ADV_HEADER_H + 4, 2);

  int totalItems = adapterItemCount();
  int maxScroll = totalItems - ADV_LIST_VISIBLE;
  if (maxScroll < 0) maxScroll = 0;
  if (adapterScroll > maxScroll) adapterScroll = maxScroll;
  if (adapterScroll < 0) adapterScroll = 0;

  for (int v = 0; v < ADV_LIST_VISIBLE && (v + adapterScroll) < totalItems; v++) {
    int itemIdx = v + adapterScroll;
    int y = ADV_LIST_Y + v * ADV_LIST_ITEM_H;
    int rssi = 0;
    String name = adapterItemName(itemIdx, &rssi);
    bool selected = (itemIdx == 0) ? (saved.length() == 0) : name.equalsIgnoreCase(saved);

    char label[48];
    if (itemIdx == 0)  snprintf(label, sizeof(label), "Auto (known names)");
    else if (rssi < 0) snprintf(label, sizeof(label), "%.22s  %ddBm", name.c_str(), rssi);
    else               snprintf(label, sizeof(label), "%.22s  (saved)", name.c_str());

    int radioX = 18;
    int radioY = y + ADV_LIST_ITEM_H / 2;
    if (selected) {
      tft.fillCircle(radioX, radioY, 6, colAccent);
      tft.fillCircle(radioX, radioY, 3, colBg);
      tft.fillCircle(radioX, radioY, 2, colAccent);
    } else {
      tft.drawCircle(radioX, radioY, 6, colTextDim);
    }
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(selected ? colTextBright : colTextDim, colBg);
    tft.drawString(label, 32, radioY, 2);

    if (v < ADV_LIST_VISIBLE - 1 && (v + adapterScroll + 1) < totalItems) {
      tft.drawFastHLine(32, y + ADV_LIST_ITEM_H - 1, SCR_W - 74, colDivider);
    }
  }

  // Scroll buttons
  int scrollBtnX = SCR_W - 36;
  int scrollBtnW = 30;
  if (adapterScroll > 0) {
    int upY = ADV_LIST_Y + 2;
    tft.fillRoundRect(scrollBtnX, upY, scrollBtnW, 24, 4, colCard);
    tft.drawRoundRect(scrollBtnX, upY, scrollBtnW, 24, 4, colDivider);
    tft.fillTriangle(scrollBtnX + 15, upY + 6, scrollBtnX + 7, upY + 18,
                     scrollBtnX + 23, upY + 18, colAccent);
  }
  if (adapterScroll < maxScroll) {
    int downY = ADV_LIST_Y + ADV_LIST_VISIBLE * ADV_LIST_ITEM_H - 26;
    tft.fillRoundRect(scrollBtnX, downY, scrollBtnW, 24, 4, colCard);
    tft.drawRoundRect(scrollBtnX, downY, scrollBtnW, 24, 4, colDivider);
    tft.fillTriangle(scrollBtnX + 15, downY + 18, scrollBtnX + 7, downY + 6,
                     scrollBtnX + 23, downY + 6, colAccent);
  }

  // "Scan again" button
  int btnW = 140;
  int btnX = (SCR_W - btnW) / 2;
  tft.fillRoundRect(btnX, ADV_CLEAR_BTN_Y, btnW, ADV_CLEAR_BTN_H, 6, colCard);
  tft.drawRoundRect(btnX, ADV_CLEAR_BTN_Y, btnW, ADV_CLEAR_BTN_H, 6, colDivider);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colAccent, colCard);
  tft.drawString("Scan again", btnX + btnW / 2, ADV_CLEAR_BTN_Y + ADV_CLEAR_BTN_H / 2, 2);
  tft.setTextDatum(TL_DATUM);
}

void handleAdapterTouch(int tx, int ty) {
  // Back
  if (tx < 80 && ty < ADV_HEADER_H + 6) {
    Serial.println("[UI] Adapter: Back");
    enterState(STATE_START_SCREEN);
    return;
  }

  // Scan again
  int btnW = 140;
  int btnX = (SCR_W - btnW) / 2;
  if (tx >= btnX - 5 && tx <= btnX + btnW + 5 &&
      ty >= ADV_CLEAR_BTN_Y - 6 && ty <= ADV_CLEAR_BTN_Y + ADV_CLEAR_BTN_H + 6) {
    Serial.println("[UI] Adapter: Scan again");
    runAdapterScan();
    return;
  }

  // List
  int listBottom = ADV_LIST_Y + ADV_LIST_VISIBLE * ADV_LIST_ITEM_H;
  if (ty >= ADV_LIST_Y && ty < listBottom) {
    int totalItems = adapterItemCount();
    int maxScroll = totalItems - ADV_LIST_VISIBLE;
    if (maxScroll < 0) maxScroll = 0;

    if (tx >= SCR_W - 45) {
      int midY = ADV_LIST_Y + (ADV_LIST_VISIBLE * ADV_LIST_ITEM_H) / 2;
      if (ty < midY && adapterScroll > 0) {
        adapterScroll--;
        drawAdapterScreen();
        return;
      } else if (ty >= midY && adapterScroll < maxScroll) {
        adapterScroll++;
        drawAdapterScreen();
        return;
      }
    }

    int itemIdx = (ty - ADV_LIST_Y) / ADV_LIST_ITEM_H + adapterScroll;
    if (itemIdx >= 0 && itemIdx < totalItems) {
      int rssi = 0;
      String name = adapterItemName(itemIdx, &rssi);
      saveAdapterChoice(name);
      drawAdapterScreen();   // show the new selection briefly
      delay(400);
      enterState(STATE_START_SCREEN);
    }
  }
}

void enterDemoMode() {
  testMode = true;
  connMode = CONN_DEMO;
  Serial.println("[DEMO] Demo mode activated!");
  addLog("=== DEMO MODE ===", 0xFBE0);
  addLog("Simulated data", COL_LOG_INFO);
  addLog("> ATZ", COL_LOG_CMD);
  addLog("< OBD v1.5", COL_LOG_RESP);
  addLog("> ATE0", COL_LOG_CMD);
  addLog("< OK", COL_LOG_RESP);
  addLog("> ATSP0", COL_LOG_CMD);
  addLog("< OK", COL_LOG_RESP);
  addLog("> 0100", COL_LOG_CMD);
  addLog("< 4100BE3FA813", COL_LOG_RESP);
  addLog("Protocol OK!", COL_SUCCESS);
  enterState(STATE_RUNNING);
}

void startConnection() {
  switch (connMode) {
    case CONN_DEMO:
      enterDemoMode();
      break;
    case CONN_WIFI: {
      WiFi.mode(WIFI_STA);
      WiFi.disconnect(true);
      delay(100);
      Serial.println("[WiFi] Scanning for known OBD-II SSIDs...");
      addLog("WiFi scanning...", COL_LOG_INFO);
      enterState(STATE_WIFI_CONNECTING);
      break;
    }
    case CONN_BT:
      Serial.println("[BT] Starting Bluetooth...");
      addLog("BT starting...", COL_LOG_INFO);
      enterState(STATE_BT_CONNECTING);
      break;
  }
}

// ── Splash screens for WiFi/BT connecting ────────────────────────────────────

void drawWifiSplashScreen() {
  tft.fillScreen(colBg);
  tft.setTextColor(colTextBright, colBg);
  tft.setTextDatum(TC_DATUM);
  tft.drawString("OBD-II Display", SCR_W / 2, 50, 4);
  tft.setTextColor(colTextDim, colBg);
  tft.drawString("OBD-II Adapter  |  WiFi", SCR_W / 2, 90, 2);
  tft.drawFastHLine(60, 120, 200, colDivider);
  tft.setTextColor(colAccent, colBg);
  tft.drawString("Connecting to OBD WiFi ...", SCR_W / 2, 145, 2);
  tft.setTextDatum(TL_DATUM);
}

void drawBtSplashScreen() {
  tft.fillScreen(colBg);
  tft.setTextColor(colTextBright, colBg);
  tft.setTextDatum(TC_DATUM);
  tft.drawString("OBD-II Display", SCR_W / 2, 50, 4);
  tft.setTextColor(colTextDim, colBg);
  tft.drawString("OBD-II Adapter  |  Bluetooth", SCR_W / 2, 90, 2);
  tft.drawFastHLine(60, 120, 200, colDivider);
  tft.setTextColor(colAccent, colBg);
  tft.drawString("Connecting to OBD Bluetooth ...", SCR_W / 2, 145, 2);
  tft.setTextDatum(TL_DATUM);
}

void drawConnectedScreen() {
  tft.fillScreen(colBg);
  int cx = SCR_W / 2;
  int cy = 55;
  tft.drawLine(cx - 25, cy, cx - 8, cy + 20, COL_SUCCESS);
  tft.drawLine(cx - 24, cy, cx - 7, cy + 20, COL_SUCCESS);
  tft.drawLine(cx - 8, cy + 20, cx + 25, cy - 15, COL_SUCCESS);
  tft.drawLine(cx - 7, cy + 20, cx + 26, cy - 15, COL_SUCCESS);
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(COL_SUCCESS, colBg);
  tft.drawString("Connected!", SCR_W / 2, 88, 4);
  tft.setTextColor(colTextDim, colBg);
  if (connMode == CONN_BT && connectedBTName) {
    char info[48];
    snprintf(info, sizeof(info), "BT: %s", connectedBTName);
    tft.drawString(info, SCR_W / 2, 126, 2);
  } else if (connMode == CONN_WIFI && connectedSSID) {
    char info1[48], info2[48];
    snprintf(info1, sizeof(info1), "WiFi: %s", connectedSSID);
    tft.drawString(info1, SCR_W / 2, 122, 2);
    if (connectedHost && connectedPort > 0) {
      snprintf(info2, sizeof(info2), "OBD: %s:%d", connectedHost, connectedPort);
      tft.drawString(info2, SCR_W / 2, 142, 2);
    }
  } else {
    const char* modeStr = (connMode == CONN_BT) ? "BT ready" : "WiFi ready";
    tft.drawString(modeStr, SCR_W / 2, 126, 2);
  }
  if (activeProtocolDesc.length() > 0) {
    tft.setTextColor(colAccent, colBg);
    char pInfo[48];
    snprintf(pInfo, sizeof(pInfo), "Proto: %s", activeProtocolDesc.c_str());
    tft.drawString(pInfo, SCR_W / 2, 166, 2);
  }
  tft.setTextDatum(TL_DATUM);
}

// ── UI: Dashboard ───────────────────────────────────────────────────────────

void drawDashboardFrame() {
  tft.fillScreen(colBg);
  drawStatusBar();
  drawCards();
  drawArrows();
  drawPageDots();
}

void drawCardValue(int cardX, int cardW, int value, uint16_t valueColor,
                   int displayDiv, bool isCenter) {
  int cx = cardX + cardW / 2;
  int cy = CARD_Y + 85;
  tft.fillRect(cardX + 4, CARD_Y + 34, cardW - 8, 105, colCard);
  tft.setTextDatum(MC_DATUM);

  if (value == SENSOR_NO_DATA) {
    tft.setTextColor(colTextDim, colCard);
    tft.drawString("NO DATA", cx, cy, 2);
  } else if (value < SENSOR_MIN_VALID) {
    tft.setTextColor(colTextDim, colCard);
    tft.drawString("---", cx, cy, 6);
  } else {
    String s = formatSensorValue(value, displayDiv);
    int len = s.length();
    int font;
    if (isCenter) {
      if (len <= 3) font = 7; else if (len <= 5) font = 6; else font = 4;
    } else {
      if (len <= 3) font = 7; else if (len <= 4) font = 6; else font = 4;
    }
    tft.setTextColor(valueColor, colCard);
    tft.drawString(s, cx, cy, font);
  }
  tft.setTextDatum(TL_DATUM);
}

void updateDashboardValues() {
  if (currentPage >= numActivePages) return;
  PageConfig& pg = dashConfig[currentPage];
  bool hasL = (pg.sensorL >= 0);
  bool hasR = (pg.sensorR >= 0);
  bool hasC = (pg.sensorC >= 0);
  bool centerMode = hasC || (hasL && !hasR) || (!hasL && hasR);
  bool dualMode   = hasL && hasR && !hasC;

  if (centerMode) {
    int sIdx = hasC ? pg.sensorC : (hasL ? pg.sensorL : pg.sensorR);
    int val = sensorValues[sIdx];
    if (val != prevSensorValues[sIdx]) {
      drawCardValue(CARD_C_X, CARD_C_W, val, getSensorValueColor(sIdx, val),
                    sensors[sIdx].displayDiv, true);
      prevSensorValues[sIdx] = val;
    }
  } else if (dualMode) {
    int valL = sensorValues[pg.sensorL];
    if (valL != prevSensorValues[pg.sensorL]) {
      drawCardValue(CARD_L_X, CARD_W, valL, getSensorValueColor(pg.sensorL, valL),
                    sensors[pg.sensorL].displayDiv, false);
      prevSensorValues[pg.sensorL] = valL;
    }
    int valR = sensorValues[pg.sensorR];
    if (valR != prevSensorValues[pg.sensorR]) {
      drawCardValue(CARD_R_X, CARD_W, valR, getSensorValueColor(pg.sensorR, valR),
                    sensors[pg.sensorR].displayDiv, false);
      prevSensorValues[pg.sensorR] = valR;
    }
  }
}

// ── Page Switch (non-blocking: draws cards immediately, data arrives async) ──

void switchToPage(int newPage) {
  if (newPage == currentPage) return;
  if (newPage < 0 || newPage >= numActivePages) return;

  currentPage = newPage;

  // Cancel any in-progress OBD query
  obdqBuf = "";
  if (!testMode && (obdqState == OBDQ_WAIT || obdqState == OBDQ_DRAIN)) {
    // ELM327 is still processing a command: let it finish first (see OBDQ_DRAIN)
    obdqState = OBDQ_DRAIN;
  } else {
    obdqState = OBDQ_IDLE;
    // Flush residual data from previous query
    if (!testMode && elmStream && elmStream->available()) {
      while (elmStream->available()) elmStream->read();
    }
  }

  // Reset sensor values for new page → cards will show "---" initially
  PageConfig& pg = dashConfig[currentPage];
  if (pg.sensorC >= 0) sensorValues[pg.sensorC] = SENSOR_INITIAL;
  if (pg.sensorL >= 0) sensorValues[pg.sensorL] = SENSOR_INITIAL;
  if (pg.sensorR >= 0) sensorValues[pg.sensorR] = SENSOR_INITIAL;
  invalidateAllPrev();

  // Redraw cards immediately (with "---" placeholders)
  tft.fillRect(0, CARD_Y, SCR_W, CARD_H + 20, colBg);
  drawCards();
  drawArrows();
  drawPageDots();
  updateDashboardValues();

  // Force immediate query on next loop iteration
  lastOBDQuery = 0;

  // In test mode, data is available immediately
  if (testMode) {
    generateTestValues();
    updateDashboardValues();
  }
}

// ── UI: Debug Log View ──────────────────────────────────────────────────────

int prevLogHead = -1;

void drawDebugFrame() {
  tft.fillScreen(colBg);
  tft.fillRect(0, 0, SCR_W, 22, colStatusBar);
  tft.setTextColor(colAccent, colStatusBar);
  tft.drawString("DBG", 8, 4, 2);
  tft.fillCircle(42, 11, 4, colAccent);
  tft.setTextColor(colTextDim, colStatusBar);
  tft.drawString("Raw OBD-II Data", 56, 4, 2);
  drawGearIcon();
  drawThemeToggle();
  drawToggleButton();
  tft.drawFastHLine(0, 23, SCR_W, colDivider);
  prevLogHead = -1;
  refreshDebugLog();
}

void refreshDebugLog() {
  if (logHead == prevLogHead) return;
  prevLogHead = logHead;
  int yStart = 28;
  int lineH  = 15;
  tft.fillRect(0, yStart, SCR_W, LOG_MAX_LINES * lineH, colBg);
  tft.setTextDatum(TL_DATUM);
  int total = min(logCount, LOG_MAX_LINES);
  int startIdx = (logCount < LOG_MAX_LINES) ? 0 : logHead;
  for (int i = 0; i < total; i++) {
    int idx = (startIdx + i) % LOG_MAX_LINES;
    int y = yStart + i * lineH;
    tft.setTextColor(colTextDim, colBg);
    tft.drawString(String(logCount - total + i + 1), 2, y, 1);
    tft.setTextColor(logBuffer[idx].color, colBg);
    tft.drawString(logBuffer[idx].text, 22, y, 1);
  }
}

// ── Configuration Management ────────────────────────────────────────────────

bool isPageEmpty(int page) {
  if (page < 0 || page >= MAX_PAGES) return true;
  return (dashConfig[page].sensorL < 0 &&
          dashConfig[page].sensorR < 0 &&
          dashConfig[page].sensorC < 0);
}

int getConfigMaxPages() {
  int highest = -1;
  for (int p = 0; p < MAX_PAGES; p++) {
    if (!isPageEmpty(p)) highest = p;
  }
  // Allow all filled pages plus 1 empty page to add a new sensor, up to MAX_PAGES
  int maxP = highest + 2;
  if (maxP < 1) maxP = 1;
  if (maxP > MAX_PAGES) maxP = MAX_PAGES;
  return maxP;
}

void removeSensorFromAll(int sensorIdx) {
  for (int p = 0; p < MAX_PAGES; p++) {
    if (dashConfig[p].sensorL == sensorIdx) dashConfig[p].sensorL = -1;
    if (dashConfig[p].sensorR == sensorIdx) dashConfig[p].sensorR = -1;
    if (dashConfig[p].sensorC == sensorIdx) dashConfig[p].sensorC = -1;
  }
}

void assignSensorToSlot(int sensorIdx, int page, int slot) {
  // Remove sensor from all other assignments
  removeSensorFromAll(sensorIdx);
  if (slot == 2) {
    // Center: exclusive with L and R
    dashConfig[page].sensorL = -1;
    dashConfig[page].sensorR = -1;
    dashConfig[page].sensorC = sensorIdx;
  } else {
    // L or R: clear C
    dashConfig[page].sensorC = -1;
    if (slot == 0) dashConfig[page].sensorL = sensorIdx;
    else           dashConfig[page].sensorR = sensorIdx;
  }
  // Auto-compact if moving this sensor left any other page empty
  compactPages();
  // Keep configPage on the page where the sensor is now located
  for (int p = 0; p < MAX_PAGES; p++) {
    if (dashConfig[p].sensorL == sensorIdx ||
        dashConfig[p].sensorR == sensorIdx ||
        dashConfig[p].sensorC == sensorIdx) {
      configPage = p;
      break;
    }
  }
}

void clearSlot(int page, int slot) {
  if (slot == 0) dashConfig[page].sensorL = -1;
  else if (slot == 1) dashConfig[page].sensorR = -1;
  else dashConfig[page].sensorC = -1;
  if (isPageEmpty(page)) {
    compactPages();
    int maxP = getConfigMaxPages();
    if (configPage >= maxP) configPage = maxP - 1;
    if (configPage < 0) configPage = 0;
  }
}

void compactPages() {
  PageConfig temp[MAX_PAGES];
  int writeIdx = 0;
  for (int i = 0; i < MAX_PAGES; i++) {
    if (!isPageEmpty(i)) temp[writeIdx++] = dashConfig[i];
  }
  for (int i = writeIdx; i < MAX_PAGES; i++) temp[i] = { -1, -1, -1 };
  memcpy(dashConfig, temp, sizeof(dashConfig));
  numActivePages = (writeIdx > 0) ? writeIdx : 1;
  if (currentPage >= numActivePages) currentPage = numActivePages - 1;
  if (currentPage < 0) currentPage = 0;
}

void setDefaultConfig() {
  for (int i = 0; i < MAX_PAGES; i++) dashConfig[i] = { -1, -1, -1 };
  dashConfig[0].sensorL = 0;  dashConfig[0].sensorR = 1;  // RPM / SPEED
  dashConfig[1].sensorL = 2;  dashConfig[1].sensorR = 3;  // LOAD / THRTTL
  dashConfig[2].sensorL = 4;  dashConfig[2].sensorR = 5;  // COOLNT / INTAKE
  numActivePages = 3;
  currentPage = 0;
}

void sanitizeConfig() {
  bool assigned[MAX_SENSORS] = { false };
  for (int p = 0; p < MAX_PAGES; p++) {
    if (dashConfig[p].sensorC >= 0 && dashConfig[p].sensorC < MAX_SENSORS) {
      if (assigned[dashConfig[p].sensorC]) dashConfig[p].sensorC = -1;
      else { assigned[dashConfig[p].sensorC] = true; dashConfig[p].sensorL = -1; dashConfig[p].sensorR = -1; }
    } else dashConfig[p].sensorC = -1;
    if (dashConfig[p].sensorL >= 0 && dashConfig[p].sensorL < MAX_SENSORS) {
      if (assigned[dashConfig[p].sensorL]) dashConfig[p].sensorL = -1;
      else assigned[dashConfig[p].sensorL] = true;
    } else dashConfig[p].sensorL = -1;
    if (dashConfig[p].sensorR >= 0 && dashConfig[p].sensorR < MAX_SENSORS) {
      if (assigned[dashConfig[p].sensorR]) dashConfig[p].sensorR = -1;
      else assigned[dashConfig[p].sensorR] = true;
    } else dashConfig[p].sensorR = -1;
  }
}

// ── NVS Persistence ─────────────────────────────────────────────────────────

void saveConfig() {
  prefs.begin("obddash", false);
  prefs.putUChar("cfgver", CFG_VERSION);
  prefs.putBytes("pages", dashConfig, sizeof(dashConfig));
  prefs.end();
  Serial.println("[NVS] Config saved");
}

void loadConfig() {
  prefs.begin("obddash", true);
  uint8_t version = prefs.getUChar("cfgver", 0);
  // Theme is saved independently of the dashboard config (saveTheme() does not
  // write "cfgver"), so it must be loaded regardless of the config version.
  darkMode = prefs.getBool("dark", true);
  forcedProtoIdx = prefs.getChar("forcedproto", -1);
  if (forcedProtoIdx < -1 || forcedProtoIdx >= totalCandidates) {
    forcedProtoIdx = -1;
  }
  displayInverted = prefs.getBool("disp_inv", true);
  if (prefs.isKey("bt_name"))   savedBtName   = prefs.getString("bt_name", "");
  if (prefs.isKey("wifi_ssid")) savedWifiSsid = prefs.getString("wifi_ssid", "");
  if (version == CFG_VERSION || version == 2) {
    size_t len = prefs.getBytes("pages", dashConfig, sizeof(dashConfig));
    if (len > 0 && (len % sizeof(PageConfig)) == 0 && len <= sizeof(dashConfig)) {
      int loadedPages = len / sizeof(PageConfig);
      for (int i = loadedPages; i < MAX_PAGES; i++) {
        dashConfig[i] = { -1, -1, -1 };
      }
      Serial.printf("[NVS] Config loaded (%d pages from NVS)\n", loadedPages);
      sanitizeConfig();
      compactPages();
    } else {
      Serial.println("[NVS] Config size mismatch, defaults");
      setDefaultConfig();
    }
  } else {
    Serial.println("[NVS] No saved config, defaults");
    setDefaultConfig();
  }
  prefs.end();
}

void saveForcedProto() {
  prefs.begin("obddash", false);
  prefs.putChar("forcedproto", forcedProtoIdx);
  prefs.end();
  Serial.printf("[NVS] Saved forcedProtoIdx: %d\n", (int)forcedProtoIdx);
}

void saveTheme() {
  prefs.begin("obddash", false);
  prefs.putBool("dark", darkMode);
  prefs.end();
}

void saveDisplayInvert() {
  prefs.begin("obddash", false);
  prefs.putBool("disp_inv", displayInverted);
  prefs.end();
  Serial.printf("[NVS] Display inversion saved: %s\n", displayInverted ? "ON" : "OFF");
}

// ── Configuration Screen: Slot+Picker UI ────────────────────────────────────

// Page View layout
#define CFG_CARD_Y      56
#define CFG_CARD_H      98
#define CFG_C_SLOT_Y    162
#define CFG_C_SLOT_H    32
#define CFG_BTM_Y       204

// Sensor Picker grid layout
#define PICK_COLS       4
#define PICK_ROWS       6
#define PICK_CELL_W     73
#define PICK_CELL_H     30
#define PICK_GAP        4
#define PICK_MARGIN     6
#define PICK_START_Y    32

void drawSlotCard(int x, int y, int w, int h, int sensorIdx, const char* label) {
  if (sensorIdx >= 0 && sensorIdx < MAX_SENSORS) {
    // Assigned: show sensor info with accent border
    tft.fillRoundRect(x, y, w, h, 6, colCard);
    tft.drawRoundRect(x, y, w, h, 6, colAccent);
    int cx = x + w / 2;
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(colAccent, colCard);
    tft.drawString(sensors[sensorIdx].shortName, cx, y + h / 2 - 12, 2);
    tft.setTextColor(colTextDim, colCard);
    tft.drawString(label, cx, y + h / 2 + 8, 1);
    tft.drawString("Tap to change", cx, y + h / 2 + 22, 1);
  } else {
    // Empty: show placeholder
    tft.fillRoundRect(x, y, w, h, 6, colBg);
    tft.drawRoundRect(x, y, w, h, 6, colDivider);
    int cx = x + w / 2;
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(colDivider, colBg);
    tft.drawString("+", cx, y + h / 2 - 10, 4);
    tft.setTextColor(colTextDim, colBg);
    tft.drawString(label, cx, y + h / 2 + 12, 1);
  }
  tft.setTextDatum(TL_DATUM);
}

void drawConfigPageView() {
  tft.fillScreen(colBg);

  // Status bar
  tft.fillRect(0, 0, SCR_W, 22, colStatusBar);
  tft.setTextColor(colAccent, colStatusBar);
  tft.drawString("CONFIG", 8, 4, 2);

  // DONE button (right aligned: x=260..312)
  tft.fillRoundRect(260, 2, 52, 18, 4, COL_SUCCESS);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_BLACK, COL_SUCCESS);
  tft.drawString("DONE", 286, 11, 2);
  tft.setTextDatum(TL_DATUM);
  tft.drawFastHLine(0, 23, SCR_W, colDivider);

  // Page selector row (y = 24..50)
  tft.fillRect(0, 24, SCR_W, 27, colBg);

  int configMaxPages = getConfigMaxPages();
  if (configPage >= configMaxPages) configPage = configMaxPages - 1;
  if (configPage < 0) configPage = 0;

  int btnW = 44, btnH = 22;
  int btnY = 26;
  int btnL_X = 70;
  int btnR_X = 206;
  int cy = btnY + btnH / 2;

  // Previous Page Button [<] (placed next to Page text, away from screen edges)
  bool canPrev = (configPage > 0);
  tft.fillRoundRect(btnL_X, btnY, btnW, btnH, 4, canPrev ? colCard : colBg);
  tft.drawRoundRect(btnL_X, btnY, btnW, btnH, 4, colDivider);
  int cxL = btnL_X + btnW / 2;
  tft.fillTriangle(cxL - 5, cy, cxL + 4, cy - 6, cxL + 4, cy + 6, canPrev ? colAccent : colDivider);

  // Page Indicator Text (centered between [<] and [>])
  char buf[20];
  snprintf(buf, sizeof(buf), "Page %d / %d", configPage + 1, configMaxPages);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colTextBright, colBg);
  tft.drawString(buf, SCR_W / 2, cy, 2);

  // Next Page Button [>] (placed next to Page text, safely clear of DONE and Right Card)
  bool canNext = (configPage < configMaxPages - 1);
  tft.fillRoundRect(btnR_X, btnY, btnW, btnH, 4, canNext ? colCard : colBg);
  tft.drawRoundRect(btnR_X, btnY, btnW, btnH, 4, colDivider);
  int cxR = btnR_X + btnW / 2;
  tft.fillTriangle(cxR + 5, cy, cxR - 4, cy - 6, cxR - 4, cy + 6, canNext ? colAccent : colDivider);

  tft.setTextDatum(TL_DATUM);
  tft.drawFastHLine(0, 51, SCR_W, colDivider);

  // Slot cards
  PageConfig& pg = dashConfig[configPage];
  bool cActive = (pg.sensorC >= 0);

  if (cActive) {
    // Center mode: show L/R as dimmed, C as main
    tft.fillRoundRect(CARD_L_X, CFG_CARD_Y, CARD_W, CFG_CARD_H, 6, colBg);
    tft.drawRoundRect(CARD_L_X, CFG_CARD_Y, CARD_W, CFG_CARD_H, 6, colDivider);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(colTextDim, colBg);
    tft.drawString("L", CARD_L_X + CARD_W / 2, CFG_CARD_Y + CFG_CARD_H / 2 - 6, 2);
    tft.drawString("(C active)", CARD_L_X + CARD_W / 2, CFG_CARD_Y + CFG_CARD_H / 2 + 10, 1);

    tft.fillRoundRect(CARD_R_X, CFG_CARD_Y, CARD_W, CFG_CARD_H, 6, colBg);
    tft.drawRoundRect(CARD_R_X, CFG_CARD_Y, CARD_W, CFG_CARD_H, 6, colDivider);
    tft.setTextColor(colTextDim, colBg);
    tft.drawString("R", CARD_R_X + CARD_W / 2, CFG_CARD_Y + CFG_CARD_H / 2 - 6, 2);
    tft.drawString("(C active)", CARD_R_X + CARD_W / 2, CFG_CARD_Y + CFG_CARD_H / 2 + 10, 1);
    tft.setTextDatum(TL_DATUM);
  } else {
    drawSlotCard(CARD_L_X, CFG_CARD_Y, CARD_W, CFG_CARD_H, pg.sensorL, "LEFT (L)");
    drawSlotCard(CARD_R_X, CFG_CARD_Y, CARD_W, CFG_CARD_H, pg.sensorR, "RIGHT (R)");
  }

  // Center slot
  drawSlotCard(CARD_C_X, CFG_C_SLOT_Y, CARD_C_W, CFG_C_SLOT_H, pg.sensorC, "CENTER (C) - Widescreen");

  // Bottom bar
  tft.drawFastHLine(0, CFG_BTM_Y, SCR_W, colDivider);

  // DEFAULT button
  tft.fillRoundRect(240, CFG_BTM_Y + 8, 72, 20, 4, colBtnBg);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colTextDim, colBtnBg);
  tft.drawString("DEFAULT", 276, CFG_BTM_Y + 18, 2);

  // CLEAR PAGE button (only if current page has sensors assigned)
  if (!isPageEmpty(configPage)) {
    tft.fillRoundRect(138, CFG_BTM_Y + 8, 92, 20, 4, 0x8000);
    tft.drawRoundRect(138, CFG_BTM_Y + 8, 92, 20, 4, COL_ERROR);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE, 0x8000);
    tft.drawString("CLEAR PAGE", 184, CFG_BTM_Y + 18, 1);
  }

  // Help text
  tft.setTextColor(colTextDim, colBg);
  tft.setTextDatum(ML_DATUM);
  tft.drawString("Tap a slot to assign", 8, CFG_BTM_Y + 18, 1);
  tft.setTextDatum(TL_DATUM);
}

void drawSensorPicker() {
  tft.fillScreen(colBg);

  // Header (y = 0..28)
  tft.fillRect(0, 0, SCR_W, 28, colStatusBar);
  const char* slotName = (pickingSlot == 0) ? "LEFT" : (pickingSlot == 1) ? "RIGHT" : "CENTER";
  char title[24];
  snprintf(title, sizeof(title), "Pick for %s", slotName);
  tft.setTextColor(colAccent, colStatusBar);
  tft.drawString(title, 8, 6, 2);

  // BACK button (x: 252..312)
  tft.fillRoundRect(252, 3, 60, 22, 4, colBtnBg);
  tft.drawRoundRect(252, 3, 60, 22, 4, colDivider);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colTextBright, colBtnBg);
  tft.drawString("BACK", 282, 14, 2);

  // CLEAR button (x: 172..246, prominent red with bright border)
  tft.fillRoundRect(172, 3, 74, 22, 4, 0x8000);
  tft.drawRoundRect(172, 3, 74, 22, 4, COL_ERROR);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, 0x8000);
  tft.drawString("CLEAR", 209, 14, 2);
  tft.setTextDatum(TL_DATUM);

  tft.drawFastHLine(0, 30, SCR_W, colDivider);

  // Draw sensor grid
  for (int i = 0; i < MAX_SENSORS; i++) {
    int col = i % PICK_COLS;
    int row = i / PICK_COLS;
    int x = PICK_MARGIN + col * (PICK_CELL_W + PICK_GAP);
    int y = PICK_START_Y + row * (PICK_CELL_H + PICK_GAP);

    // Check assignment status
    int assignedPage = -1;
    for (int p = 0; p < MAX_PAGES; p++) {
      if (dashConfig[p].sensorL == i || dashConfig[p].sensorR == i || dashConfig[p].sensorC == i) {
        assignedPage = p;
        break;
      }
    }

    bool isCurrentSlot = false;
    if (pickingSlot == 0 && dashConfig[configPage].sensorL == i) isCurrentSlot = true;
    if (pickingSlot == 1 && dashConfig[configPage].sensorR == i) isCurrentSlot = true;
    if (pickingSlot == 2 && dashConfig[configPage].sensorC == i) isCurrentSlot = true;

    uint16_t cellBg, cellFg, cellBorder;
    if (isCurrentSlot) {
      cellBg = colAccent; cellFg = TFT_BLACK; cellBorder = colAccent;
    } else if (assignedPage >= 0) {
      cellBg = colCard; cellFg = colTextDim; cellBorder = colDivider;
    } else {
      cellBg = colCard; cellFg = colTextBright; cellBorder = colTextDim;
    }

    tft.fillRoundRect(x, y, PICK_CELL_W, PICK_CELL_H, 4, cellBg);
    tft.drawRoundRect(x, y, PICK_CELL_W, PICK_CELL_H, 4, cellBorder);

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(cellFg, cellBg);
    tft.drawString(sensors[i].shortName, x + PICK_CELL_W / 2, y + PICK_CELL_H / 2, 2);

    // Show "PX" if assigned elsewhere
    if (assignedPage >= 0 && !isCurrentSlot) {
      char pBuf[6];
      snprintf(pBuf, sizeof(pBuf), "P%d", assignedPage + 1);
      tft.setTextDatum(BR_DATUM);
      tft.setTextColor(colTextDim, cellBg);
      tft.drawString(pBuf, x + PICK_CELL_W - 3, y + PICK_CELL_H - 2, 1);
    }
  }

  tft.setTextDatum(TL_DATUM);
}

void exitConfig() {
  compactPages();
  saveConfig();
  for (int i = 0; i < MAX_SENSORS; i++) {
    sensorValues[i] = SENSOR_INITIAL;
    prevSensorValues[i] = PREV_FORCE_DRAW;
  }
  currentView = VIEW_DASHBOARD;
  viewJustChanged = true;
  Serial.printf("[UI] Config saved, %d active pages\n", numActivePages);
}

void handlePageViewTouch(int tx, int ty) {
  // DONE button (top right: x >= 258, y <= 24)
  if (tx >= 258 && ty <= 24) {
    Serial.println("[CFG] DONE");
    exitConfig();
    return;
  }

  int configMaxPages = getConfigMaxPages();

  // Previous Page [<] button (centered at x=92, y=37; generous hit-box y: 22..54)
  if (tx >= 60 && tx <= 124 && ty >= 22 && ty <= 54) {
    if (configPage > 0) {
      configPage--;
      Serial.printf("[CFG] Page prev -> %d\n", configPage);
      drawConfigPageView();
    }
    return;
  }

  // Next Page [>] button (centered at x=228, y=37; generous hit-box y: 22..54, strictly separated from DONE and Card R)
  if (tx >= 196 && tx <= 254 && ty >= 22 && ty <= 54) {
    if (configPage < configMaxPages - 1) {
      configPage++;
      Serial.printf("[CFG] Page next -> %d\n", configPage);
      drawConfigPageView();
    }
    return;
  }

  // L slot card tap (requires ty >= 62 to prevent misclicks from page navigation)
  if (tx >= CARD_L_X && tx <= CARD_L_X + CARD_W &&
      ty >= 62 && ty <= CFG_CARD_Y + CFG_CARD_H) {
    pickingSlot = 0;
    configState = CFG_SENSOR_PICK;
    drawSensorPicker();
    return;
  }

  // R slot card tap (requires ty >= 62 to prevent misclicks from page navigation)
  if (tx >= CARD_R_X && tx <= CARD_R_X + CARD_W &&
      ty >= 62 && ty <= CFG_CARD_Y + CFG_CARD_H) {
    pickingSlot = 1;
    configState = CFG_SENSOR_PICK;
    drawSensorPicker();
    return;
  }

  // C slot card tap
  if (tx >= CARD_C_X && tx <= CARD_C_X + CARD_C_W &&
      ty >= CFG_C_SLOT_Y && ty <= CFG_C_SLOT_Y + CFG_C_SLOT_H) {
    pickingSlot = 2;
    configState = CFG_SENSOR_PICK;
    drawSensorPicker();
    return;
  }

  // CLEAR PAGE button (removes current page, shifts subsequent pages, only active if page has sensors)
  if (!isPageEmpty(configPage) && tx >= 130 && tx <= 235 && ty >= CFG_BTM_Y + 4) {
    Serial.printf("[CFG] Clear entire page %d\n", configPage);
    dashConfig[configPage].sensorL = -1;
    dashConfig[configPage].sensorR = -1;
    dashConfig[configPage].sensorC = -1;
    compactPages();
    int maxP = getConfigMaxPages();
    if (configPage >= maxP) configPage = maxP - 1;
    if (configPage < 0) configPage = 0;
    drawConfigPageView();
    return;
  }

  // DEFAULT button
  if (tx >= 238 && ty >= CFG_BTM_Y + 4) {
    Serial.println("[CFG] DEFAULT");
    // Only resets the dashboard layout. Protocol settings are managed in
    // Advanced Mode ("Clear Cache" / Protocol Override).
    setDefaultConfig();
    configPage = 0;
    drawConfigPageView();
    return;
  }
}

void handlePickerTouch(int tx, int ty) {
  // Header buttons (ty <= 30) - completely isolated from sensor cells!
  if (ty <= 30) {
    // BACK button (x >= 250)
    if (tx >= 250) {
      configState = CFG_PAGE_VIEW;
      drawConfigPageView();
      return;
    }

    // CLEAR button (x: 165..248)
    if (tx >= 165 && tx <= 248) {
      Serial.printf("[CFG] CLEAR slot %d on page %d\n", pickingSlot, configPage);
      clearSlot(configPage, pickingSlot);
      configState = CFG_PAGE_VIEW;
      drawConfigPageView();
      return;
    }
    return; // Ignore title clicks
  }

  // Sensor grid cells
  if (ty >= PICK_START_Y) {
    int col = (tx - PICK_MARGIN) / (PICK_CELL_W + PICK_GAP);
    int row = (ty - PICK_START_Y) / (PICK_CELL_H + PICK_GAP);
    if (col < 0 || col >= PICK_COLS || row < 0 || row >= PICK_ROWS) return;

    int sensorIdx = row * PICK_COLS + col;
    if (sensorIdx >= MAX_SENSORS) return;

    Serial.printf("[CFG] Picked sensor %d (%s) for slot %d on page %d\n",
                  sensorIdx, sensors[sensorIdx].shortName, pickingSlot, configPage);
    assignSensorToSlot(sensorIdx, configPage, pickingSlot);
    configState = CFG_PAGE_VIEW;
    drawConfigPageView();
  }
}

void handleConfigTouch(int tx, int ty) {
  if (configState == CFG_PAGE_VIEW) {
    handlePageViewTouch(tx, ty);
  } else {
    handlePickerTouch(tx, ty);
  }
}

void drawConfigScreen() {
  configState = CFG_PAGE_VIEW;
  drawConfigPageView();
}

// ── Error Display ───────────────────────────────────────────────────────────

void showError(const char* msg) {
  tft.fillRect(0, SCR_H - 30, SCR_W, 30, COL_ERROR);
  tft.setTextColor(TFT_WHITE, COL_ERROR);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(msg, SCR_W / 2, SCR_H - 15, 2);
  tft.setTextDatum(TL_DATUM);
  addLogStr(String("ERR: ") + msg, COL_LOG_ERR);
}

// ── State Management ────────────────────────────────────────────────────────

void enterState(AppState newState) {
  appState = newState;
  stateEnteredAt = millis();
  switch (newState) {
    case STATE_START_SCREEN:
      drawStartScreen();
      break;
    case STATE_ADVANCED_PANEL:
      drawAdvancedPanel();
      break;
    case STATE_ADAPTER_SCAN:
      runAdapterScan();
      break;
    case STATE_WIFI_CONNECTING:
      drawWifiSplashScreen();
      wifiDots = 0;
      break;
    case STATE_BT_CONNECTING:
      drawBtSplashScreen();
      break;
    case STATE_OBD_CONNECTING:
      break;
    case STATE_CONNECTED:
      drawConnectedScreen();
      break;
    case STATE_RUNNING:
      for (int i = 0; i < MAX_SENSORS; i++) {
        sensorValues[i] = SENSOR_INITIAL;
        prevSensorValues[i] = PREV_FORCE_DRAW;
      }
      currentPage = 0;
      currentView = VIEW_DASHBOARD;
      drawDashboardFrame();
      break;
  }
}

// ── Setup ────────────────────────────────────────────────────────────────────

void setup() {
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  Serial.begin(115200);
  Serial.println("\n=== OBD-II Display ===");

  loadConfig();
  Serial.printf("[Display] Inversion: %s (press 'i' in Serial to toggle)\n", displayInverted ? "ON" : "OFF");
  applyTheme();

  tft.init();
  tft.invertDisplay(displayInverted);
  tft.setRotation(1);
  tft.fillScreen(colBg);

  Serial.println("[Touch] Initializing XPT2046...");
  touchSPI = new SPIClass(HSPI);
  touchSPI->begin(TP_CLK, TP_MISO, TP_MOSI, TP_CS);
  ts = new XPT2046_Touchscreen(TP_CS, TP_IRQ);
  if (ts->begin(*touchSPI)) {
    ts->setRotation(1);
    touchReady = true;
    Serial.println("[Touch] XPT2046 OK!");
  } else {
    Serial.println("[Touch] XPT2046 ERROR - Touch disabled");
    Serial.println("[Touch] Use Serial 'd' for demo mode");
  }

  addLog("System started", COL_LOG_INFO);
  Serial.printf("[NVS] %d active pages loaded\n", numActivePages);

  // Show start screen – user picks BT/WiFi/Demo then taps START
  enterState(STATE_START_SCREEN);
}

// ── Loop ─────────────────────────────────────────────────────────────────────

void loop() {
  unsigned long now = millis();
  unsigned long elapsed = now - stateEnteredAt;

  if (Serial.available()) {
    char c = Serial.read();
    if ((c == 'd' || c == 'D') && appState != STATE_RUNNING && !testMode) {
      Serial.println("[Serial] Demo mode via Serial!");
      connMode = CONN_DEMO;
      enterDemoMode();
      return;
    }
    if (c == 'i' || c == 'I') {
      displayInverted = !displayInverted;
      tft.invertDisplay(displayInverted);
      saveDisplayInvert();
      Serial.printf("[Serial] Display inversion toggled: %s (saved to NVS)\n", displayInverted ? "ON" : "OFF");
      if (appState == STATE_START_SCREEN) drawStartScreen();
      else if (appState == STATE_ADVANCED_PANEL) drawAdvancedPanel();
      else if (appState == STATE_ADAPTER_SCAN) drawAdapterScreen();
      else if (appState == STATE_RUNNING) {
        // Only redraw dashboard/config/debug when they are actually on screen
        // (not during the WiFi/BLE/OBD connecting screens)
        if (currentView == VIEW_DASHBOARD) { invalidateAllPrev(); drawDashboardFrame(); updateDashboardValues(); }
        else if (currentView == VIEW_CONFIG) drawConfigScreen();
        else refreshDebugLog();
      }
    }
  }

  // ── Touch handling ──
  if (touchReady && ts->touched()) {
    TS_Point p = ts->getPoint();
    int tx = map(p.x, 200, 3800, 0, SCR_W);
    int ty = map(p.y, 200, 3800, 0, SCR_H);
    tx = constrain(tx, 0, SCR_W - 1);
    ty = constrain(ty, 0, SCR_H - 1);

    if (now - lastTouchTime >= TOUCH_DEBOUNCE) {
      lastTouchTime = now;
      Serial.printf("[Touch] mapped x=%d y=%d\n", tx, ty);

      // Start screen touch handling
      if (appState == STATE_START_SCREEN) {
        for (int i = 0; i < 3; i++) {
          if (isTouchInConnToggle(tx, ty, i)) {
            connMode = (ConnMode)i;
            Serial.printf("[UI] ConnMode: %d\n", i);
            drawStartScreen();  // redraw with new selection
            break;
          }
        }
        if (isTouchInStartButton(tx, ty)) {
          Serial.println("[UI] START pressed");
          startConnection();
          return;
        }
        if (isTouchInAdvancedLink(tx, ty)) {
          Serial.println("[UI] Advanced Mode");
          enterState(STATE_ADVANCED_PANEL);
          return;
        }
        if (isTouchInAdapterLink(tx, ty)) {
          Serial.println("[UI] Select Adapter");
          enterState(STATE_ADAPTER_SCAN);
          return;
        }
      }

      if (appState == STATE_ADVANCED_PANEL) {
        handleAdvancedTouch(tx, ty);
        return;
      }

      if (appState == STATE_ADAPTER_SCAN) {
        handleAdapterTouch(tx, ty);
        return;
      }

      if (appState == STATE_RUNNING) {
        if (currentView == VIEW_CONFIG) {
          handleConfigTouch(tx, ty);
        } else {
          // Gear icon → config
          if (isTouchInGearIcon(tx, ty)) {
            configPage = 0;
            configState = CFG_PAGE_VIEW;
            currentView = VIEW_CONFIG;
            Serial.println("[UI] View: CONFIG");
            drawConfigScreen();
          }
          // LOG/LIVE toggle
          else if (isTouchInButton(tx, ty)) {
            currentView = (currentView == VIEW_DASHBOARD) ? VIEW_DEBUG : VIEW_DASHBOARD;
            viewJustChanged = true;
            Serial.printf("[UI] View: %s\n", currentView == VIEW_DEBUG ? "DEBUG" : "DASHBOARD");
          }
          // Theme toggle
          else if (isTouchInThemeToggle(tx, ty)) {
            darkMode = !darkMode;
            applyTheme();
            saveTheme();
            Serial.printf("[UI] Theme: %s\n", darkMode ? "DARK" : "LIGHT");
            if (currentView == VIEW_DASHBOARD) {
              invalidateAllPrev();
              drawDashboardFrame();
              updateDashboardValues();
            } else {
              drawDebugFrame();
            }
          }
          // Page arrows (dashboard only with wrap-around)
          else if (currentView == VIEW_DASHBOARD && numActivePages > 1) {
            if (isTouchInLeftArrow(tx, ty)) {
              int nextP = (currentPage > 0) ? (currentPage - 1) : (numActivePages - 1);
              Serial.printf("[UI] Page: %d -> %d\n", currentPage, nextP);
              switchToPage(nextP);
            }
            else if (isTouchInRightArrow(tx, ty)) {
              int nextP = (currentPage < numActivePages - 1) ? (currentPage + 1) : 0;
              Serial.printf("[UI] Page: %d -> %d\n", currentPage, nextP);
              switchToPage(nextP);
            }
          }
        }
      }
    }
  }

  // ── View changed → redraw ──
  if (appState == STATE_RUNNING && viewJustChanged) {
    viewJustChanged = false;
    if (currentView == VIEW_DASHBOARD) {
      invalidateAllPrev();
      drawDashboardFrame();
      updateDashboardValues();
    } else if (currentView == VIEW_DEBUG) {
      drawDebugFrame();
    }
  }

  // ── State machine ──
  switch (appState) {
    case STATE_START_SCREEN:
    case STATE_ADVANCED_PANEL:
    case STATE_ADAPTER_SCAN:
      // Handled by touch above, nothing to do here
      break;

    case STATE_WIFI_CONNECTING: {
      // WiFi auto-scan: scan for known OBD-II SSIDs
      static bool wifiScanDone = false;
      static bool wifiConnecting = false;
      static const char* wifiTarget = nullptr;   // SSID we connect to
      static int wifiPwIdx = -1;   // -1 = open (no password), 0.. = index into WIFI_PASSWORDS
      static unsigned long wifiConnStartMs = 0;
      static wifi_auth_mode_t wifiFoundAuth = WIFI_AUTH_OPEN;

      if (!wifiScanDone && !wifiConnecting) {
        Serial.println("[WiFi] Starting network scan...");
        int n = WiFi.scanNetworks();
        Serial.printf("[WiFi] Found %d networks\n", n);
        addLog("Networks found:", COL_LOG_INFO);

        for (int i = 0; i < n; i++) {
          Serial.printf("[WiFi]   %d: '%s' (RSSI: %d, %s)\n",
            i, WiFi.SSID(i).c_str(), WiFi.RSSI(i),
            WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "encrypted");
          char logBuf[48];
          snprintf(logBuf, sizeof(logBuf), "  %s (%ddBm%s)", WiFi.SSID(i).c_str(), WiFi.RSSI(i),
            WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? " open" : "");
          addLog(logBuf, COL_LOG_RESP);
        }

        // Find matching SSID: 1) adapter picked via "Select Adapter", 2) known names
        wifiTarget = nullptr;
        for (int s = -1; s < NUM_WIFI_SSIDS && !wifiTarget; s++) {
          const char* candidate = (s < 0) ? savedWifiSsid.c_str() : WIFI_SSIDS[s];
          if (candidate[0] == '\0') continue;
          for (int i = 0; i < n; i++) {
            if (WiFi.SSID(i).equalsIgnoreCase(candidate)) {
              wifiTarget = candidate;
              wifiFoundAuth = WiFi.encryptionType(i);
              Serial.printf("[WiFi] Matched: '%s' (%s)%s\n", candidate,
                wifiFoundAuth == WIFI_AUTH_OPEN ? "open" : "encrypted",
                s < 0 ? " [selected adapter]" : "");
              char logBuf[48];
              snprintf(logBuf, sizeof(logBuf), "Found: %s (%s)", candidate,
                wifiFoundAuth == WIFI_AUTH_OPEN ? "open" : "enc");
              addLog(logBuf, COL_SUCCESS);
              break;
            }
          }
        }

        WiFi.scanDelete();

        if (!wifiTarget) {
          Serial.println("[WiFi] No known OBD-II SSID found!");
          addLog("No OBD WiFi found!", COL_LOG_ERR);
          tft.fillRect(0, 135, SCR_W, 80, colBg);
          tft.setTextDatum(TC_DATUM);
          tft.setTextColor(COL_ERROR, colBg);
          tft.drawString("No OBD-II WiFi found!", SCR_W / 2, 140, 2);
          tft.setTextColor(colTextDim, colBg);
          tft.drawString("Adapter on? Otherwise pick it via", SCR_W / 2, 160, 2);
          tft.drawString("'Select Adapter' on the start screen", SCR_W / 2, 177, 2);
          tft.drawString("Restarting in 5s...", SCR_W / 2, 197, 2);
          tft.setTextDatum(TL_DATUM);
          delay(5000);
          wifiScanDone = false;
          wifiConnecting = false;
          ESP.restart();
          return;
        }

        // Connect — CRITICAL: for open networks use WiFi.begin(ssid) WITHOUT password!
        // WiFi.begin(ssid, "") tries WPA with empty password and FAILS on open networks!
        wifiScanDone = true;
        wifiConnecting = true;
        wifiPwIdx = -1;

        Serial.printf("[WiFi] Connecting to '%s' (open, no password)...\n", wifiTarget);
        addLog("Trying open connect...", COL_LOG_INFO);
        WiFi.begin(wifiTarget);  // NO password parameter for open networks!
        wifiConnStartMs = now;

        tft.fillRect(0, 135, SCR_W, 50, colBg);
        tft.setTextDatum(TC_DATUM);
        tft.setTextColor(colAccent, colBg);
        char msg[48];
        snprintf(msg, sizeof(msg), "Connecting: %s", wifiTarget);
        tft.drawString(msg, SCR_W / 2, 145, 2);
        tft.setTextDatum(TL_DATUM);
      }

      if (wifiConnecting) {
        if (WiFi.status() == WL_CONNECTED) {
          connectedSSID = wifiTarget;
          Serial.printf("[WiFi] Connected to '%s'! IP: %s\n",
            connectedSSID, WiFi.localIP().toString().c_str());
          char logBuf[48];
          snprintf(logBuf, sizeof(logBuf), "WiFi OK: %s", connectedSSID);
          addLog(logBuf, COL_SUCCESS);

          tft.setTextDatum(TC_DATUM);
          tft.fillRect(0, 135, SCR_W, 60, colBg);
          tft.setTextColor(COL_SUCCESS, colBg);
          snprintf(logBuf, sizeof(logBuf), "Connected: %s", connectedSSID);
          tft.drawString(logBuf, SCR_W / 2, 140, 2);
          tft.setTextColor(colTextDim, colBg);
          tft.drawString(WiFi.localIP().toString().c_str(), SCR_W / 2, 165, 2);
          tft.setTextDatum(TL_DATUM);

          wifiScanDone = false;
          wifiConnecting = false;
          delay(500);
          enterState(STATE_OBD_CONNECTING);
        }
        else if (now - wifiConnStartMs > 10000) {
          WiFi.disconnect(true);
          delay(200);
          wifiPwIdx++;
          if (wifiPwIdx < NUM_WIFI_PASSWORDS) {
            // Previous attempt failed, try the next password from WIFI_PASSWORDS
            Serial.printf("[WiFi] Trying password %d/%d for '%s'...\n",
              wifiPwIdx + 1, NUM_WIFI_PASSWORDS, wifiTarget);
            char pwLog[48];
            snprintf(pwLog, sizeof(pwLog), "Trying password %d/%d...", wifiPwIdx + 1, NUM_WIFI_PASSWORDS);
            addLog(pwLog, COL_LOG_INFO);
            WiFi.begin(wifiTarget, WIFI_PASSWORDS[wifiPwIdx]);
            wifiConnStartMs = now;
          } else {
            Serial.printf("[WiFi] All attempts failed for '%s'\n", wifiTarget);
            addLog("WiFi connect failed!", COL_LOG_ERR);
            tft.fillRect(0, 135, SCR_W, 60, colBg);
            tft.setTextDatum(TC_DATUM);
            tft.setTextColor(COL_ERROR, colBg);
            tft.drawString("WiFi connect failed!", SCR_W / 2, 145, 2);
            tft.setTextColor(colTextDim, colBg);
            tft.drawString("Restarting in 5s...", SCR_W / 2, 170, 2);
            tft.setTextDatum(TL_DATUM);
            wifiScanDone = false;
            wifiConnecting = false;
            delay(5000);
            ESP.restart();
          }
        }
        else if (now - lastDotTime > 500) {
          lastDotTime = now;
          wifiDots = (wifiDots + 1) % 4;
          char dots[60];
          snprintf(dots, sizeof(dots), "Connecting: %s ", wifiTarget);
          for (int i = 0; i < wifiDots; i++) strcat(dots, ".");
          tft.fillRect(0, 135, SCR_W, 20, colBg);
          tft.setTextDatum(TC_DATUM);
          tft.setTextColor(colAccent, colBg);
          tft.drawString(dots, SCR_W / 2, 145, 2);
          tft.setTextDatum(TL_DATUM);
        }
      }
      break;
    }

    case STATE_BT_CONNECTING: {
      // BLE scan and connect to ELM327 adapter
      static bool bleStarted = false;
      if (!bleStarted) {
        bleStarted = true;
        Serial.println("[BLE] Initializing BLE...");
        addLog("BLE initializing...", COL_LOG_INFO);

        BLEDevice::init("ESP32_OBD");

        tft.setTextDatum(TC_DATUM);
        tft.fillRect(0, 165, SCR_W, 30, colBg);
        tft.setTextColor(colTextDim, colBg);
        tft.drawString("Scanning BLE devices...", SCR_W / 2, 170, 2);
        tft.setTextDatum(TL_DATUM);

        // BLE Scan
        BLEScan* pScan = BLEDevice::getScan();
        pScan->setActiveScan(true);
        pScan->setInterval(100);
        pScan->setWindow(99);
        Serial.println("[BLE] Scanning for 10 seconds...");
        addLog("BLE scanning 10s...", COL_LOG_INFO);
        BLEScanResults* scanResults = pScan->start(10, false);

        int count = scanResults->getCount();
        Serial.printf("[BLE] Found %d devices\n", count);

        // Find matching device: 1) adapter picked via "Select Adapter" (exact name)
        BLEAdvertisedDevice* targetDevice = nullptr;
        if (savedBtName.length() > 0) {
          for (int i = 0; i < count && !targetDevice; i++) {
            BLEAdvertisedDevice device = scanResults->getDevice(i);
            String devName = device.getName().c_str();
            if (devName.equalsIgnoreCase(savedBtName)) {
              targetDevice = new BLEAdvertisedDevice(device);
              connectedBTName = savedBtName.c_str();
              Serial.printf("[BLE] Matched selected adapter: '%s'\n", connectedBTName);
              char logBuf[48];
              snprintf(logBuf, sizeof(logBuf), "Found: %s", connectedBTName);
              addLog(logBuf, COL_SUCCESS);
            }
          }
        }

        // 2) Known names (log all devices, match by substring)
        for (int i = 0; i < count; i++) {
          BLEAdvertisedDevice device = scanResults->getDevice(i);
          String devName = device.getName().c_str();
          Serial.printf("[BLE]   %d: '%s' (RSSI: %d)\n", i, devName.c_str(), device.getRSSI());
          if (devName.length() > 0) {
            char logBuf[48];
            snprintf(logBuf, sizeof(logBuf), "  %s (%ddBm)", devName.c_str(), device.getRSSI());
            addLog(logBuf, COL_LOG_RESP);
          }

          String devNameLower = devName;
          devNameLower.toLowerCase();
          for (int bn = 0; bn < NUM_BT_NAMES && !targetDevice; bn++) {
            String wanted = BT_DEVICE_NAMES[bn];
            wanted.toLowerCase();
            if (devName.length() > 0 && wanted.length() > 0 && devNameLower.indexOf(wanted) >= 0) {
              targetDevice = new BLEAdvertisedDevice(device);
              connectedBTName = BT_DEVICE_NAMES[bn];
              Serial.printf("[BLE] Matched: '%s'\n", connectedBTName);
              char logBuf2[48];
              snprintf(logBuf2, sizeof(logBuf2), "Found: %s", connectedBTName);
              addLog(logBuf2, COL_SUCCESS);
            }
          }
        }

        pScan->clearResults();
        pScan->stop();

        if (!targetDevice) {
          Serial.println("[BLE] No matching adapter found!");
          addLog("No BLE adapter found!", COL_LOG_ERR);
          tft.fillRect(0, 135, SCR_W, 80, colBg);
          tft.setTextDatum(TC_DATUM);
          tft.setTextColor(COL_ERROR, colBg);
          tft.drawString("No BLE adapter found!", SCR_W / 2, 140, 2);
          tft.setTextColor(colTextDim, colBg);
          tft.drawString("Adapter on? Otherwise pick it via", SCR_W / 2, 160, 2);
          tft.drawString("'Select Adapter' on the start screen", SCR_W / 2, 177, 2);
          tft.drawString("Restarting in 5s...", SCR_W / 2, 197, 2);
          tft.setTextDatum(TL_DATUM);
          BLEDevice::deinit(false);
          bleStarted = false;
          delay(5000);
          ESP.restart();
          return;
        }

        // Update display
        tft.fillRect(0, 135, SCR_W, 25, colBg);
        tft.setTextDatum(TC_DATUM);
        tft.setTextColor(colAccent, colBg);
        char msg[48];
        snprintf(msg, sizeof(msg), "Connecting: %s", connectedBTName);
        tft.drawString(msg, SCR_W / 2, 145, 2);
        tft.setTextDatum(TL_DATUM);

        // Connect
        Serial.printf("[BLE] Connecting to '%s'...\n", connectedBTName);
        addLog("BLE connecting...", COL_LOG_INFO);
        bleClient = BLEDevice::createClient();
        bool connected = bleClient->connect(targetDevice);
        delete targetDevice;

        if (!connected) {
          Serial.println("[BLE] Connection failed!");
          addLog("BLE connect failed!", COL_LOG_ERR);
          showError("BLE connection failed!");
          BLEDevice::deinit(false);
          bleStarted = false;
          delay(3000);
          ESP.restart();
          return;
        }

        Serial.println("[BLE] Connected! Discovering services...");
        addLog("BLE connected!", COL_SUCCESS);
        addLog("Finding services...", COL_LOG_INFO);

        // Discover ELM327 characteristics
        BLERemoteCharacteristic* txChar = nullptr;
        BLERemoteCharacteristic* rxChar = nullptr;

        // Try known service UUIDs
        for (int s = 0; s < NUM_BLE_SERVICES && !txChar; s++) {
          BLERemoteService* pService = nullptr;
          try {
            pService = bleClient->getService(BLE_SERVICE_UUIDS[s]);
          } catch (...) { continue; }
          if (!pService) continue;

          Serial.printf("[BLE] Found service: %s\n", BLE_SERVICE_UUIDS[s].toString().c_str());
          char logBuf[48];
          snprintf(logBuf, sizeof(logBuf), "Svc: %s", BLE_SERVICE_UUIDS[s].toString().c_str());
          addLog(logBuf, COL_LOG_INFO);

          for (int c = 0; c < NUM_BLE_CHARS; c++) {
            BLERemoteCharacteristic* pChar = nullptr;
            try {
              pChar = pService->getCharacteristic(BLE_CHAR_UUIDS[c]);
            } catch (...) { continue; }
            if (!pChar) continue;

            Serial.printf("[BLE]   Char: %s (W:%d N:%d)\n",
              BLE_CHAR_UUIDS[c].toString().c_str(),
              bleCanWrite(pChar), pChar->canNotify());

            if (bleCanWrite(pChar) && !txChar) txChar = pChar;
            if (pChar->canNotify() && !rxChar) rxChar = pChar;
            if (bleCanWrite(pChar) && pChar->canNotify()) {
              txChar = pChar;
              rxChar = pChar;
            }
          }
        }

        // Fallback: enumerate all services
        if (!txChar) {
          Serial.println("[BLE] Enumerating all services...");
          addLog("Enumerating all...", COL_LOG_INFO);
          auto* services = bleClient->getServices();
          for (auto& pair : *services) {
            BLERemoteService* svc = pair.second;
            Serial.printf("[BLE] Svc: %s\n", svc->getUUID().toString().c_str());
            // Skip standard GAP (0x1800), GATT (0x1801) and Device Information (0x180A)
            // services: their writable characteristics (e.g. Device Name) are not the ELM327 UART
            BLEUUID svcUuid = svc->getUUID();
            if (svcUuid.equals(BLEUUID((uint16_t)0x1800)) ||
                svcUuid.equals(BLEUUID((uint16_t)0x1801)) ||
                svcUuid.equals(BLEUUID((uint16_t)0x180A))) {
              Serial.println("[BLE]   (standard service, skipped)");
              continue;
            }
            auto* chars = svc->getCharacteristics();
            for (auto& cpair : *chars) {
              BLERemoteCharacteristic* chr = cpair.second;
              Serial.printf("[BLE]   Chr: %s (W:%d N:%d R:%d)\n",
                chr->getUUID().toString().c_str(),
                bleCanWrite(chr), chr->canNotify(), chr->canRead());
              if (bleCanWrite(chr) && !txChar) txChar = chr;
              if (chr->canNotify() && !rxChar) rxChar = chr;
              if (bleCanWrite(chr) && chr->canNotify()) {
                txChar = chr; rxChar = chr;
              }
            }
          }
        }

        if (!txChar) {
          Serial.println("[BLE] No writable characteristic!");
          addLog("No ELM327 service!", COL_LOG_ERR);
          showError("BLE: No ELM327 service");
          bleClient->disconnect();
          BLEDevice::deinit(false);
          bleStarted = false;
          delay(3000);
          ESP.restart();
          return;
        }

        // Setup notifications
        if (rxChar && rxChar->canNotify()) {
          rxChar->registerForNotify(bleNotifyCallback);
          Serial.println("[BLE] Notifications registered");
          addLog("BLE notify OK", COL_LOG_INFO);
        }
        if (!rxChar) {
          rxChar = txChar;
          if (txChar->canNotify()) {
            txChar->registerForNotify(bleNotifyCallback);
          }
        }

        // Setup stream
        bleStream.setCharacteristics(txChar, rxChar);
        bleStream.isConnected = true;
        bleStream.clearBuffer();
        elmStream = &bleStream;

        Serial.println("[BLE] Stream ready!");
        addLog("BLE stream ready", COL_SUCCESS);

        delay(500);
        if (initELM()) {
          elmInitDone = true;
          bleStarted = false;
          enterState(STATE_CONNECTED);
        } else {
          showError("No ECU Protocol Found");
          tft.fillRect(0, 130, SCR_W, 80, colBg);
          tft.setTextDatum(TC_DATUM);
          tft.setTextColor(COL_ERROR, colBg);
          tft.drawString("No ECU Response!", SCR_W / 2, 135, 2);
          tft.setTextColor(colTextBright, colBg);
          tft.drawString("Is ignition ON?", SCR_W / 2, 155, 2);
          tft.setTextColor(colTextDim, colBg);
          tft.drawString("Restarting in 8s...", SCR_W / 2, 180, 2);
          tft.setTextDatum(TL_DATUM);
          bleClient->disconnect();
          BLEDevice::deinit(false);
          bleStarted = false;
          delay(8000);
          ESP.restart();
        }
      }
      break;
    }

    case STATE_OBD_CONNECTING: {
      Serial.println("[TCP] Trying OBD-II connections...");
      addLog("TCP scanning...", COL_LOG_INFO);
      bool tcpConnected = false;

      for (int h = 0; h < NUM_OBD_HOSTS && !tcpConnected; h++) {
        for (int p = 0; p < NUM_OBD_PORTS && !tcpConnected; p++) {
          Serial.printf("[TCP] Trying %s:%d ...\n", OBD_HOSTS[h], OBD_PORTS[p]);
          char logBuf[48];
          snprintf(logBuf, sizeof(logBuf), "TCP %s:%d", OBD_HOSTS[h], OBD_PORTS[p]);
          addLog(logBuf, COL_LOG_INFO);

          tft.fillRect(0, 165, SCR_W, 30, colBg);
          tft.setTextDatum(TC_DATUM);
          tft.setTextColor(colAccent, colBg);
          tft.drawString(logBuf, SCR_W / 2, 170, 2);
          tft.setTextDatum(TL_DATUM);

          if (obdClient.connect(OBD_HOSTS[h], OBD_PORTS[p])) {
            tcpConnected = true;
            connectedHost = OBD_HOSTS[h];
            connectedPort = OBD_PORTS[p];
            Serial.printf("[TCP] Connected to %s:%d!\n", connectedHost, connectedPort);
            snprintf(logBuf, sizeof(logBuf), "TCP OK: %s:%d", connectedHost, connectedPort);
            addLog(logBuf, COL_SUCCESS);
          }
        }
      }

      if (tcpConnected) {
        elmStream = &obdClient;
        if (initELM()) {
          elmInitDone = true;
          enterState(STATE_CONNECTED);
        } else {
          showError("No ECU Protocol Found");
          tft.fillRect(0, 130, SCR_W, 80, colBg);
          tft.setTextDatum(TC_DATUM);
          tft.setTextColor(COL_ERROR, colBg);
          tft.drawString("No ECU Response!", SCR_W / 2, 135, 2);
          tft.setTextColor(colTextBright, colBg);
          tft.drawString("Is ignition ON?", SCR_W / 2, 155, 2);
          tft.setTextColor(colTextDim, colBg);
          tft.drawString("Restarting in 8s...", SCR_W / 2, 180, 2);
          tft.setTextDatum(TL_DATUM);
          obdClient.stop();
          delay(8000);
          ESP.restart();
        }
      } else {
        Serial.println("[TCP] All connections failed!");
        addLog("TCP failed!", COL_LOG_ERR);
        showError("OBD connection failed");
        delay(3000);
        ESP.restart();
      }
      break;
    }

    case STATE_CONNECTED: {
      if (elapsed >= 3000) enterState(STATE_RUNNING);
      break;
    }

    case STATE_RUNNING: {
      if (currentView == VIEW_CONFIG) break;

      if (testMode) {
        if (now - lastOBDQuery >= OBD_INTERVAL) {
          lastOBDQuery = now;
          generateTestValues();
          if ((now / 2000) % 2 == 0 && (now % 2000) < OBD_INTERVAL) {
            PageConfig& pg = dashConfig[currentPage];
            int logSensor = (pg.sensorC >= 0) ? pg.sensorC :
                            (pg.sensorL >= 0) ? pg.sensorL : -1;
            if (logSensor >= 0) {
              char buf[40];
              snprintf(buf, sizeof(buf), "> %s", sensors[logSensor].pid);
              addLog(buf, COL_LOG_CMD);
              snprintf(buf, sizeof(buf), "< %s (sim)", sensors[logSensor].respPrefix);
              addLog(buf, COL_LOG_RESP);
            }
          }
          if (currentView == VIEW_DASHBOARD) updateDashboardValues();
          else refreshDebugLog();
        }
      } else {
        // Real OBD: NON-BLOCKING state machine
        bool connected = false;
        if (connMode == CONN_WIFI) {
          connected = obdClient.connected();
        } else if (connMode == CONN_BT) {
          // BLE connection check
          connected = (bleClient != nullptr && bleClient->isConnected());
        }
        if (!connected) {
          showError("Connection lost!");
          delay(2000);
          ESP.restart();
        }
        processOBDNonBlocking();
      }
      break;
    }
  }
}