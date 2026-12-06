// ============================================================================
//  TFT_eSPI configuration for the ESP32 "Cheap Yellow Display" (ESP32-2432S028R)
//
//  HOW TO USE (Arduino IDE):
//    1. Install the library "TFT_eSPI" by Bodmer via the Library Manager.
//    2. Copy THIS file into the TFT_eSPI library folder and replace the
//       existing User_Setup.h there:
//         Windows:     Documents\Arduino\libraries\TFT_eSPI\User_Setup.h
//         macOS/Linux: ~/Arduino/libraries/TFT_eSPI/User_Setup.h
//    3. Repeat step 2 after every TFT_eSPI update (updates overwrite the file).
//
//  Why: the Arduino IDE compiles libraries separately from the sketch, so pin
//  settings inside the .ino are ignored by TFT_eSPI. They must live here.
//
//  SPDX-License-Identifier: MIT  (see LICENSE file in the repository root)
// ============================================================================

#define USER_SETUP_INFO "CYD_2432S028R"

// ── Display driver ──────────────────────────────────────────────────────────
#define ILI9341_2_DRIVER     // Alternative ILI9341 driver, see https://github.com/Bodmer/TFT_eSPI/issues/1172
#define TFT_WIDTH  240
#define TFT_HEIGHT 320

// ── Backlight ───────────────────────────────────────────────────────────────
#define TFT_BL   21            // LED back-light control pin
#define TFT_BACKLIGHT_ON HIGH  // Level to turn ON back-light

// ── Display SPI pins ────────────────────────────────────────────────────────
#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS   15  // Chip select control pin
#define TFT_DC    2  // Data Command control pin
#define TFT_RST  -1  // Display RESET is connected to the ESP32 board RST

// ── Touch (XPT2046) chip select ─────────────────────────────────────────────
#define TOUCH_CS 33

// ── Fonts ───────────────────────────────────────────────────────────────────
#define LOAD_GLCD   // Font 1. Original Adafruit 8 pixel font
#define LOAD_FONT2  // Font 2. Small 16 pixel high font
#define LOAD_FONT4  // Font 4. Medium 26 pixel high font
#define LOAD_FONT6  // Font 6. Large 48 pixel font, only characters 1234567890:-.apm
#define LOAD_FONT7  // Font 7. 7 segment 48 pixel font, only characters 1234567890:-.
#define LOAD_FONT8  // Font 8. Large 75 pixel font, only characters 1234567890:-.
#define LOAD_GFXFF  // FreeFonts FF1 to FF48 and custom fonts
#define SMOOTH_FONT

// ── SPI settings ────────────────────────────────────────────────────────────
#define SPI_FREQUENCY        55000000
#define SPI_READ_FREQUENCY   20000000
#define SPI_TOUCH_FREQUENCY   2500000
#define USE_HSPI_PORT
