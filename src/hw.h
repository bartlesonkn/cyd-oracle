// Display, input (touch on the CYD, knob + buttons on the SuperMini S3),
// RGB LED and touch calibration. hw_cyd.cpp / hw_s3.cpp implement it.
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

// Knob navigation (SuperMini S3). Screens are written for touch; each button
// they draw registers a "stop". The knob moves a highlight between stops and
// a press taps the centre of the highlighted one. No-ops on touch boards.
void navReset();   // a new screen (called by setLandscape/setPortrait and the dialog box)
void navStop(int x, int y, int w, int h, uint16_t border, const char *label);

// Panel colour inversion (SuperMini S3 setting; CYD is fixed at build time).
bool displayInverted();
void toggleInvert();
