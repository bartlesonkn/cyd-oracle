#pragma once
#ifdef BOARD_SUPERMINI_S3
// ---------- ESP32-S3 SuperMini + 2.4" ST7789 + EC11 knob ----------
// Display pins live in include/supermini_s3_display.h; knob pins come from
// platformio.ini (ENC_A/ENC_B/ENC_SW/BTN_BACK).
#define HAS_TOUCH 0
#define RGB_LED_PIN 48   // WS2812
#define ROT_LANDSCAPE 1
#define ROT_PORTRAIT  0
#else
// ---------- Board wiring (ESP32-2432S028) ----------
#define HAS_TOUCH 1
#define TOUCH_CS   33
#define TOUCH_IRQ  36
#define TOUCH_MOSI 32
#define TOUCH_MISO 39
#define TOUCH_CLK  25

#define LED_R 4      // RGB LED, active LOW
#define LED_G 16
#define LED_B 17

// Screen rotations. Landscape for the Oracle, portrait for the tarot card.
// If your picture is upside down, use 3 / 2 instead.
#define ROT_LANDSCAPE 1
#define ROT_PORTRAIT  0
#endif

// ---------- Optional built-in WiFi ----------
// You can also pick a network on the device (SETUP > WIFI).
// Put credentials here only if you prefer compiling them in.
#define DEFAULT_WIFI_SSID ""
#define DEFAULT_WIFI_PASS ""

#define NTP_SERVER1 "pool.ntp.org"
#define NTP_SERVER2 "time.nist.gov"
