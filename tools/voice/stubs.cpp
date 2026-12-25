// Screen, touch and WiFi functions that lines.cpp links against but never uses.
#include "Arduino.h"
#include "WiFi.h"
#include "TJpg_Decoder.h"
#include "../../src/hw.h"
#include "../../src/oracle.h"

TFT_eSPI tft;
WiFiClass WiFi;
TJpg_Decoder TJpgDec;
uint16_t simFB[320 * 320];
int simW, simH;
uint16_t uiAccent, uiDim, uiHighlight, uiText;
bool keepCase;
int TJpg_Decoder::drawJpg(int, int, const uint8_t *, uint32_t) { return 0; }
void TFT_eSPI::drawChar(int, int, unsigned char) {}
void setLandscape() {}
void setPortrait() {}
bool pollTap(int &, int &, uint32_t *) { return true; }
void waitTap(int &, int &) {}
void flushTouch() {}
void ledColor(uint8_t, uint8_t, uint8_t) {}
void navReset() {}
void navStop(int, int, int, int, uint16_t, const char *) {}
void oracleScreen() {}
void setMood(Mood) {}
void speak(const String &) {}
int ask(const String &, const char *const *, int, bool) { return 0; }
int menuList(const char *, const char *const *, int) { return 0; }
void text8(const String &, int, int, uint16_t, int, uint16_t) {}
void text8c(const String &, int, int, uint16_t, int, uint16_t) {}
void button8(int, int, int, int, const char *, bool, uint16_t) {}
