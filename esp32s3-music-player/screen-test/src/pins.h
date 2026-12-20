#pragma once
// Wiring agreed for the music player (shared with the main firmware).

// GC9A01 240x240 round display (own SPI bus). RST and BL are tied to 3.3V,
// so the driver does a software reset and the backlight is always on.
#define PIN_TFT_SCLK 12
#define PIN_TFT_MOSI 11
#define PIN_TFT_CS   10
#define PIN_TFT_DC    9

// Buttons to GND, internal pull-ups (pressed = LOW)
#define PIN_BTN_A     7    // previous page
#define PIN_BTN_B     8    // next page
#define PIN_BTN_C    43    // action (short) / invert colours (long). Labelled TX on the board.

// Battery sense: 10k/10k divider, so the pin sees half the battery voltage
#define PIN_BATT      3
#define BATT_DIVIDER  2.0f

// Not used by the screen test, listed so nothing else drives them:
// SD (SPI2):     SCK 2, MOSI 1, MISO 44, CS 13
// PCM5102 (I2S): BCK 4, LRCK 5, DIN 6
