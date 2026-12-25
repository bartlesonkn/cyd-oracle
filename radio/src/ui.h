// Shared look and the reusable input screens.
#pragma once
#include "hw.h"

#define C_BG     0x0000
#define C_CREAM  0xFF16   // dial face, main text
#define C_INK    0x3123   // print on the dial face
#define C_AMBER  0xFDA0
#define C_BROWN  0x8B06   // outlines, unlit parts
#define C_PANEL  0x0000   // button faces: dark shades look washed out on the real panel
#define C_DIM    0x9470
#define C_RED    0xE964
#define C_GREEN  0x5E8B

void text(const String &s, int x, int y, uint16_t c, int size = 1, uint16_t bg = C_BG);
void textMid(const String &s, int cx, int y, uint16_t c, int size = 1, uint16_t bg = C_BG);
void button(int x, int y, int w, int h, const String &label, bool lit = false);
inline bool inside(int x, int y, int bx, int by, int bw, int bh) {
  return x >= bx && x < bx + bw && y >= by && y < by + bh;
}
void header(const String &title);                       // title bar with a BACK button
bool headerBack(int x, int y);
// Scrolling pick list. Returns the index, or -1 for BACK.
int listScreen(const String &title, const String *items, int n, int selected = -1);
// On-screen keyboard. False if cancelled.
bool keyboard(const String &prompt, String &value, int maxLen, const char *okLabel = "OK");
