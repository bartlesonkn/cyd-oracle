// Display, touch, RGB LED and touch calibration for the CYD.
#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>

extern TFT_eSPI tft;

void hwBegin();
void setLandscape();
void setPortrait();
bool isPortrait();

// Raw "is the screen being pressed" with mapped screen coordinates.
bool touchDown(int &x, int &y);
// Edge-triggered tap: returns true once per press, on release, with the
// position where the finger first touched. holdMs reports press length.
bool pollTap(int &x, int &y, uint32_t *holdMs = nullptr);
// Wait for a tap (with no timeout).
void waitTap(int &x, int &y);
void flushTouch();

void runTouchCalibration();
// True if the screen is being pressed right now (call at boot to force calibration).
bool touchHeldAtBoot();
bool touchCalibrated();

// RGB LED, values 0-255 (handles the active-low wiring).
void ledColor(uint8_t r, uint8_t g, uint8_t b);
