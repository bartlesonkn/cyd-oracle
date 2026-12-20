#pragma once
// Wiring for the music player (shared with the main firmware). Original pinout,
// with the 2.4" ST7789 + EC11 encoder board in place of the round display and 3 buttons.
//
// Display board header: GND VCC SCL SDA RES DC CS BLK A B PUSH K0

// ST7789 SPI TFT (own SPI bus)
#define PIN_TFT_SCLK 12   // SCL
#define PIN_TFT_MOSI 11   // SDA
#define PIN_TFT_CS   10
#define PIN_TFT_DC    9
// RES is tied to 3.3V: software reset.
#define PIN_TFT_BL   16   // BLK, PWM brightness (back pad)

// Rotary encoder on the display board (to GND, pull-ups enabled)
#define PIN_ENC_A     7
#define PIN_ENC_B     8
#define PIN_ENC_PUSH 43   // labelled TX on the Super Mini
#define PIN_KEY_K0   14   // square key, wired to the back pad (to GND, pull-up enabled)

// Battery sense: 10k/10k divider, so the pin sees half the battery voltage
#define PIN_BATT      3
#define BATT_DIVIDER  2.0f

// Not used by the screen test:
// SD card (own SPI bus): SCK 2, MOSI 1, MISO 44, CS 13
// PCM5102 (I2S): BCK 4, LRCK 5, DIN 6
#define PIN_SD_CS    13
