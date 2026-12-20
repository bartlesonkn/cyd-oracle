#pragma once
// Final wiring (same as the screen test).

// ST7789 2.4" 240x320 SPI TFT (own SPI bus, FSPI)
#define PIN_TFT_SCLK 12   // SCL
#define PIN_TFT_MOSI 11   // SDA
#define PIN_TFT_CS   10
#define PIN_TFT_DC    9
#define PIN_TFT_BL   16   // BLK, PWM brightness (back pad). RES is tied to 3.3V.

// EC11 encoder + K0 key on the display board (to GND, pull-ups enabled)
#define PIN_ENC_A     7
#define PIN_ENC_B     8
#define PIN_ENC_PUSH 43   // labelled TX on the Super Mini
#define PIN_KEY_K0   14   // square key (back pad)

// Micro SD (own SPI bus, HSPI). 3.3V-only module.
#define PIN_SD_SCK    2
#define PIN_SD_MOSI   1
#define PIN_SD_MISO  44
#define PIN_SD_CS    13

// PCM5102 I2S DAC (SCK, FMT, FLT, DEMP to GND; XSMT to 3.3V)
#define PIN_I2S_BCK   4
#define PIN_I2S_LRCK  5
#define PIN_I2S_DIN   6

// Battery: 10k/10k divider, the pin sees half the battery voltage
#define PIN_BATT      3
#define BATT_DIVIDER  2.0f
