#pragma once
// Wiring for the music player (shared with the main firmware).
//
// Display board header: GND VCC SCL SDA RES DC CS BLK A B PUSH K0
// The display shares its SPI bus with the SD card (SCK 12, MOSI 11, separate CS pins),
// which frees GPIO1 and GPIO2 for K0 and the backlight.

// SPI TFT (ST7789 or ST7735)
#define PIN_TFT_SCLK 12   // SCL
#define PIN_TFT_MOSI 11   // SDA
#define PIN_TFT_CS   10
#define PIN_TFT_DC    9
// RES is tied to 3.3V: the driver sends a software reset.
#define PIN_TFT_BL    2   // BLK, PWM brightness

// Rotary encoder and keys on the display board (to GND, pull-ups enabled)
#define PIN_ENC_A     7
#define PIN_ENC_B     8
#define PIN_ENC_PUSH 43   // labelled TX on the Super Mini
#define PIN_KEY_K0    1

// Battery sense: 10k/10k divider, so the pin sees half the battery voltage
#define PIN_BATT      3
#define BATT_DIVIDER  2.0f

// Not used by the screen test:
// SD card: SCK 12, MOSI 11 (shared with the display), MISO 44, CS 13
// PCM5102 (I2S): BCK 4, LRCK 5, DIN 6
#define PIN_SD_CS    13
