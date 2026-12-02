// The Oracle: a pixel-art face (eyes + mouth) on black, an 8-bit dialog box
// that types text while the mouth moves, and the 8-bit input widgets.
#pragma once
#include <Arduino.h>

enum Mood { MOOD_NORMAL, MOOD_MYSTIC, MOOD_HAPPY, MOOD_SURPRISED };

// Colours (RGB565)
#define COL_GOLD    0xFEA0
#define COL_VIOLET  0x881F
#define COL_DIMVIO  0x4010
#define COL_TEXT    0xFFFF
#define COL_DIMTEXT 0x8410

void oracleBegin();
void oracleScreen();                 // clear to the face + empty dialog box
void faceTick();                     // animate the face (call often)
void setMood(Mood m);
void faceLook(int dx, int dy);       // force a gaze direction (-1..1 each)

// Speak text in the dialog box, page by page. Tap = next page,
// long-press = skip to the end. '^' toggles gold highlight, '\n' = new line,
// '|' forces a new page.
void speak(const String &text);

// Type a short prompt (max ~2 lines) and offer up to 4 buttons in the dialog.
int ask(const String &prompt, const char *const *options, int n);

// Full-screen list menu (up to 6 entries). Returns chosen index.
int menuList(const char *title, const char *const *options, int n);

// Numeric keypad. Returns false if the user pressed the skip button.
bool keypadInput(const String &prompt, const String &hint, String &value,
                 bool allowNeg, bool allowDot, const char *skipLabel = nullptr);

// QWERTY keyboard. Returns false if skipped/cancelled.
bool keyboardInput(const String &prompt, String &value, int maxLen,
                   const char *skipLabel = nullptr);

// 8-bit text helpers (font 1 scaled up)
void text8(const String &s, int x, int y, uint16_t fg, int size = 2, uint16_t bg = 0);
void text8c(const String &s, int cx, int y, uint16_t fg, int size = 2, uint16_t bg = 0);
void button8(int x, int y, int w, int h, const char *label, bool pressed = false,
             uint16_t border = COL_VIOLET);
