// TFT_eSPI setup for the ESP32-S3 SuperMini + 2.4" ST7789 (240x320, no MISO).
// Force-included by the supermini-s3 build (see platformio.ini).
#pragma once
#define USER_SETUP_INFO "ESP32-S3 SuperMini / ST7789 240x320"

#define ST7789_DRIVER
#define TFT_WIDTH  240
#define TFT_HEIGHT 320

#define TFT_MISO  -1
#define TFT_MOSI  11
#define TFT_SCLK  12
#define TFT_CS    10
#define TFT_DC     9
#define TFT_RST    8
#define TFT_BL     7
#define TFT_BACKLIGHT_ON HIGH

#ifndef TFT_RGB_ORDER
#define TFT_RGB_ORDER TFT_RGB   // red/blue swapped? use TFT_BGR
#endif

#ifndef SPI_FREQUENCY
#define SPI_FREQUENCY      40000000  // 27000000 if the picture is speckled
#endif
#define SPI_READ_FREQUENCY 16000000

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define SMOOTH_FONT
