// Framebuffer-backed subset of the TFT_eSPI API (simulator only).
#pragma once
#include "Arduino.h"

#define TFT_BLACK 0x0000
#define TFT_WHITE 0xFFFF
#define TFT_YELLOW 0xFFE0
#define TL_DATUM 0
#define TC_DATUM 1
#define MC_DATUM 4

extern uint16_t simFB[320 * 320];
extern int simW, simH;

class TFT_eSPI {
  int rot = 0, font = 1, tsize = 1, datum = 0, cx = 0, cy = 0;
  uint16_t fg = 0xFFFF, bg = 0;
  int wx, wy, ww, wh, wp;
 public:
  void init() {}
  void invertDisplay(bool) {}
  void setRotation(int r) { rot = r; if (r & 1) { simW = 320; simH = 240; } else { simW = 240; simH = 320; } }
  int width() { return simW; }
  int height() { return simH; }
  void drawPixel(int x, int y, uint16_t c) { if (x >= 0 && y >= 0 && x < simW && y < simH) simFB[y * simW + x] = c; }
  void fillScreen(uint16_t c) { for (int i = 0; i < simW * simH; i++) simFB[i] = c; }
  void fillRect(int x, int y, int w, int h, uint16_t c) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) drawPixel(i, j, c); }
  void drawRect(int x, int y, int w, int h, uint16_t c) { drawFastHLine(x, y, w, c); drawFastHLine(x, y + h - 1, w, c); drawFastVLine(x, y, h, c); drawFastVLine(x + w - 1, y, h, c); }
  void drawFastHLine(int x, int y, int w, uint16_t c) { fillRect(x, y, w, 1, c); }
  void drawFastVLine(int x, int y, int h, uint16_t c) { fillRect(x, y, 1, h, c); }
  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    while (true) { drawPixel(x0, y0, c); if (x0 == x1 && y0 == y1) break; int e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; } }
  }
  void drawCircle(int x0, int y0, int r, uint16_t c) {
    int f = 1 - r, ddx = 1, ddy = -2 * r, x = 0, y = r;
    drawPixel(x0, y0 + r, c); drawPixel(x0, y0 - r, c); drawPixel(x0 + r, y0, c); drawPixel(x0 - r, y0, c);
    while (x < y) { if (f >= 0) { y--; ddy += 2; f += ddy; } x++; ddx += 2; f += ddx;
      drawPixel(x0 + x, y0 + y, c); drawPixel(x0 - x, y0 + y, c); drawPixel(x0 + x, y0 - y, c); drawPixel(x0 - x, y0 - y, c);
      drawPixel(x0 + y, y0 + x, c); drawPixel(x0 - y, y0 + x, c); drawPixel(x0 + y, y0 - x, c); drawPixel(x0 - y, y0 - x, c); }
  }
  void fillCircle(int x0, int y0, int r, uint16_t c) { for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) if (x * x + y * y <= r * r + r) drawPixel(x0 + x, y0 + y, c); }
  void fillEllipse(int x0, int y0, int rx, int ry, uint16_t c) { if (rx < 1 || ry < 1) return; for (int y = -ry; y <= ry; y++) for (int x = -rx; x <= rx; x++) if ((float)x * x / (rx * rx) + (float)y * y / (ry * ry) <= 1.0f) drawPixel(x0 + x, y0 + y, c); }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    int minx = std::min({x0, x1, x2}), maxx = std::max({x0, x1, x2}), miny = std::min({y0, y1, y2}), maxy = std::max({y0, y1, y2});
    auto ed = [](int ax, int ay, int bx, int by, int px, int py) { return (long)(bx - ax) * (py - ay) - (long)(by - ay) * (px - ax); };
    for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++) {
      long a = ed(x0, y0, x1, y1, x, y), b = ed(x1, y1, x2, y2, x, y), d = ed(x2, y2, x0, y0, x, y);
      if ((a >= 0 && b >= 0 && d >= 0) || (a <= 0 && b <= 0 && d <= 0)) drawPixel(x, y, c);
    }
  }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) { fillRect(x, y, w, h, c); }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) { drawRect(x, y, w, h, c); }
  void drawBitmap(int x, int y, const uint8_t *b, int w, int h, uint16_t c) {
    int bw = (w + 7) / 8;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (b[j * bw + i / 8] & (0x80 >> (i & 7))) drawPixel(x + i, y + j, c);
  }
  void setSwapBytes(bool) {}
  void pushImage(int x, int y, int w, int h, const uint16_t *d) { for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) drawPixel(x + i, y + j, d[j * w + i]); }
  void setTextColor(uint16_t f) { fg = f; bg = f; }
  void startWrite() {}
  void endWrite() {}
  void setAddrWindow(int x, int y, int w, int h) { wx = x; wy = y; ww = w; wh = h; wp = 0; }
  void pushPixels(const uint16_t *d, int n) { for (int i = 0; i < n; i++, wp++) drawPixel(wx + wp % ww, wy + wp / ww, d[i]); }
  void setTextFont(int f) { font = f; }
  void setTextSize(int s) { tsize = s; }
  void setTextColor(uint16_t f, uint16_t b) { fg = f; bg = b; }
  void setTextDatum(int d) { datum = d; }
  void setCursor(int x, int y) { cx = x; cy = y; }
  void drawChar(int x, int y, unsigned char ch);
  void print(char c) { drawChar(cx, cy, c); cx += 6 * tsize; }
  int drawString(const String &s, int x, int y) {
    int w = s.length() * 6 * tsize, h = 8 * tsize;
    if (datum == TC_DATUM) x -= w / 2;
    if (datum == MC_DATUM) { x -= w / 2; y -= h / 2; }
    for (unsigned i = 0; i < s.length(); i++) drawChar(x + i * 6 * tsize, y, s[i]);
    return w;
  }
  int drawNumber(long n, int x, int y) { return drawString(String(n), x, y); }
};
