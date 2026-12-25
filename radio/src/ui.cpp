#include "ui.h"

void text(const String &s, int x, int y, uint16_t c, int size, uint16_t bg) {
  tft.setTextFont(1);
  tft.setTextSize(size);
  tft.setTextColor(c, bg);
  tft.setTextDatum(TL_DATUM);
  tft.drawString(s, x, y);
}

void textMid(const String &s, int cx, int y, uint16_t c, int size, uint16_t bg) {
  text(s, cx - ((int)s.length() * 6 - 1) * size / 2, y, c, size, bg);
}

void button(int x, int y, int w, int h, const String &label, bool lit) {
  uint16_t face = lit ? C_AMBER : C_PANEL;
  tft.fillRoundRect(x, y, w, h, 4, face);
  tft.drawRoundRect(x, y, w, h, 4, lit ? C_AMBER : C_BROWN);
  int size = (int)label.length() * 12 <= w - 4 && h >= 20 ? 2 : 1;
  textMid(label, x + w / 2, y + (h - 7 * size) / 2, lit ? C_BG : C_CREAM, size, face);
}

void header(const String &title) {
  tft.fillScreen(C_BG);
  button(4, 4, 64, 28, "BACK");
  int size = title.length() <= 19 ? 2 : 1;
  text(title, 80, size == 2 ? 11 : 14, C_AMBER, size);
}

bool headerBack(int x, int y) { return x < 76 && y < 36; }

int listScreen(const String &title, const String *items, int n, int selected) {
  const int rows = 6, rh = 27, y0 = 38;
  const int pages = max(1, (n + rows - 1) / rows);
  int page = selected >= 0 ? selected / rows : 0;
  header(title);
  auto draw = [&]() {
    tft.fillRect(0, y0, 320, 240 - y0, C_BG);
    for (int r = 0; r < rows; r++) {
      int i = page * rows + r;
      if (i >= n) break;
      String s = items[i];
      if (s.length() > 25) s = s.substring(0, 24) + ".";
      bool sel = i == selected;
      uint16_t face = sel ? C_AMBER : C_PANEL;
      tft.fillRect(4, y0 + r * rh, 312, rh - 3, face);
      if (!sel) tft.drawRect(4, y0 + r * rh, 312, rh - 3, C_BROWN);
      text(s, 12, y0 + r * rh + 5, sel ? C_BG : C_CREAM, 2, face);
    }
    if (pages > 1) {
      button(4, 204, 90, 32, "UP");
      button(226, 204, 90, 32, "DOWN");
      textMid(String(page + 1) + " / " + pages, 160, 213, C_DIM, 2);
    }
  };
  draw();
  flushTouch();
  while (true) {
    int x, y;
    if (!pollTap(x, y)) { delay(5); continue; }
    if (headerBack(x, y)) return -1;
    if (y >= y0 && y < y0 + rows * rh) {
      int i = page * rows + (y - y0) / rh;
      if (i < n) {
        tft.drawRect(4, y0 + (i % rows) * rh, 312, rh - 3, C_AMBER);
        return i;
      }
    } else if (y >= 200 && pages > 1) {
      if (x < 100) page = (page + pages - 1) % pages;
      else if (x > 220) page = (page + 1) % pages;
      else continue;
      draw();
    }
  }
}

bool keyboard(const String &prompt, String &value, int maxLen, const char *okLabel) {
  static const char *const PAGES[3][3] = {
      {"qwertyuiop", "asdfghjkl'", "zxcvbnm.-_"},
      {"QWERTYUIOP", "ASDFGHJKL\"", "ZXCVBNM,!?"},
      {"1234567890", "@#$%&*()+=", "/\\:;<>[]~^"}};
  static const char *const EXTRA = "{}|`";      // fourth row on the symbol page, in place of SPACE
  const int kx = 5, ky = 82, kw = 31, kh = 32, by = ky + 3 * kh, bh = 30;
  int page = 0;
  header(prompt);
  auto drawValue = [&]() {
    String s = value + "_";
    if (s.length() > 25) s = s.substring(s.length() - 25);
    tft.fillRect(4, 40, 312, 34, C_BG);
    tft.drawRect(4, 40, 312, 34, C_BROWN);
    text(s, 10, 49, C_CREAM, 2);
  };
  auto drawKeys = [&]() {
    for (int r = 0; r < 3; r++)
      for (int c = 0; c < 10; c++) button(kx + c * kw, ky + r * kh, kw - 2, kh - 2, String(PAGES[page][r][c]));
    button(5, by, 52, bh, page == 1 ? "abc" : "ABC");
    button(59, by, 52, bh, page == 2 ? "abc" : "123");
    if (page == 2) for (int c = 0; c < 4; c++) button(113 + c * 19, by, 18, bh, String(EXTRA[c]));
    else button(113, by, 75, bh, "SPACE");
    button(190, by, 46, bh, "DEL");
    button(238, by, 77, bh, okLabel, true);
  };
  drawValue();
  drawKeys();
  flushTouch();
  while (true) {
    int x, y;
    if (!pollTap(x, y)) { delay(5); continue; }
    if (headerBack(x, y)) return false;
    char add = 0;
    if (y >= ky && y < by) {
      int c = (x - kx) / kw, r = (y - ky) / kh;
      if (x >= kx && c < 10) add = PAGES[page][r][c];
    } else if (y >= by && y < by + bh + 6) {
      if (x < 58) { page = page == 1 ? 0 : 1; drawKeys(); }
      else if (x < 112) { page = page == 2 ? 0 : 2; drawKeys(); }
      else if (x < 189) add = page == 2 ? EXTRA[constrain((x - 113) / 19, 0, 3)] : ' ';
      else if (x < 237) { if (value.length()) { value.remove(value.length() - 1); drawValue(); } }
      else return true;
    }
    if (add && (int)value.length() < maxLen) { value += add; drawValue(); }
  }
}
