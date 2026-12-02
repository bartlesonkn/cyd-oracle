#include "oracle.h"
#include "hw.h"
#include <math.h>

// ---------------------------------------------------------------------------
// Pixel-art face. Drawn into a 160x70 palette framebuffer and pushed at 2x so
// every "pixel" is a chunky 2x2 block.
// ---------------------------------------------------------------------------
static const int FW = 160, FH = 70, FACE_Y = 0;
static uint8_t fb[FW * FH];

enum { P_BLACK, P_GLOW1, P_GLOW2, P_WHITE, P_IRIS, P_IRIS2, P_SHINE, P_MOUTH, P_COUNT };
static uint16_t pal[P_COUNT];

static Mood mood = MOOD_NORMAL;
static float lookX = 0, lookY = 0, lookTX = 0, lookTY = 0;
static uint32_t nextLook = 0, nextBlink = 0, blinkStart = 0, lastFrame = 0;
static bool blinking = false;
static float mouthOpen = 0;      // 0 closed .. 1 wide open
static bool talking = false;

static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

static void fbClear() { memset(fb, P_BLACK, sizeof(fb)); }

static void fbEllipse(float cx, float cy, float rx, float ry, uint8_t c) {
  if (rx <= 0 || ry <= 0) return;
  int x0 = max(0, (int)floorf(cx - rx)), x1 = min(FW - 1, (int)ceilf(cx + rx));
  int y0 = max(0, (int)floorf(cy - ry)), y1 = min(FH - 1, (int)ceilf(cy + ry));
  for (int y = y0; y <= y1; y++) {
    float dy = (y + 0.5f - cy) / ry;
    for (int x = x0; x <= x1; x++) {
      float dx = (x + 0.5f - cx) / rx;
      if (dx * dx + dy * dy <= 1.0f) fb[y * FW + x] = c;
    }
  }
}

// Like fbEllipse, but only paints pixels inside the eye ellipse (clip).
static void fbEllipseClip(float cx, float cy, float r, uint8_t c,
                          float ex, float ey, float erx, float ery) {
  int x0 = max(0, (int)floorf(cx - r)), x1 = min(FW - 1, (int)ceilf(cx + r));
  int y0 = max(0, (int)floorf(cy - r)), y1 = min(FH - 1, (int)ceilf(cy + r));
  for (int y = y0; y <= y1; y++) {
    for (int x = x0; x <= x1; x++) {
      float dx = (x + 0.5f - cx) / r, dy = (y + 0.5f - cy) / r;
      float qx = (x + 0.5f - ex) / erx, qy = (y + 0.5f - ey) / ery;
      if (dx * dx + dy * dy <= 1.0f && qx * qx + qy * qy <= 1.0f) fb[y * FW + x] = c;
    }
  }
}

static void fbRect(int x, int y, int w, int h, uint8_t c) {
  for (int yy = max(0, y); yy < min(FH, y + h); yy++)
    for (int xx = max(0, x); xx < min(FW, x + w); xx++) fb[yy * FW + xx] = c;
}

static void drawEye(float cx, float cy, float open, bool left) {
  const float rx = 17, ry = 13;
  float glowPad = 3;
  if (open < 0.12f) {
    // Closed: a glowing slit.
    fbEllipse(cx, cy + 1, rx + glowPad, 3.5f, P_GLOW1);
    fbRect((int)(cx - rx), (int)cy, (int)(2 * rx), 2, P_WHITE);
    return;
  }
  float ery = ry * open;
  fbEllipse(cx, cy, rx + glowPad + 1, ery + glowPad + 1, P_GLOW1);
  fbEllipse(cx, cy, rx + glowPad - 1, ery + glowPad - 1, P_GLOW2);
  fbEllipse(cx, cy, rx, ery, P_WHITE);
  float ix = cx + lookX * 7, iy = cy + 1.5f + lookY * 4;
  fbEllipseClip(ix, iy, 8, P_IRIS, cx, cy, rx, ery);
  fbEllipseClip(ix, iy, 5.5f, P_IRIS2, cx, cy, rx, ery);
  fbEllipseClip(ix, iy, 3, P_BLACK, cx, cy, rx, ery);
  fbEllipseClip(ix - 3, iy - 3, 1.6f, P_SHINE, cx, cy, rx, ery);
  // Upper lid: a calm, attentive look by default, heavy and knowing when mystic.
  float lid = mood == MOOD_MYSTIC ? 0.36f : mood == MOOD_SURPRISED ? 0.0f : 0.14f;
  if (lid > 0) {
    int lidY = (int)(cy - ery + 2 * ery * lid);
    fbRect((int)(cx - rx - 5), (int)(cy - ery - 5), (int)(2 * rx + 10), lidY - (int)(cy - ery - 5), P_BLACK);
    // Lid edge glows, slightly lower towards the outer corner for a gentle expression.
    for (int x = -(int)rx + 2; x <= (int)rx - 2; x++) {
      float outer = left ? -x / rx : x / rx;      // -1 inner .. 1 outer
      int y = lidY + (int)(outer > 0 ? outer * 1.5f : 0);
      if (y > lidY) fbRect((int)cx + x, lidY, 1, y - lidY, P_BLACK);
      fbRect((int)cx + x, y, 1, 1, P_GLOW2);
    }
  }
}

static void drawMouth(float cx, float cy) {
  if (talking && mouthOpen > 0.08f) {
    float h = 1.5f + mouthOpen * 4.5f;
    fbEllipse(cx, cy, 10 + 2, h + 2, P_GLOW1);
    fbEllipse(cx, cy, 10, h, P_WHITE);
    fbEllipse(cx, cy, 8, h - 1.5f, P_MOUTH);
    return;
  }
  if (mood == MOOD_SURPRISED) {
    fbEllipse(cx, cy, 6, 6, P_WHITE);
    fbEllipse(cx, cy, 4, 4, P_MOUTH);
    return;
  }
  // Smile: a thick parabola. Happy = wider and deeper.
  // Small, composed smile: serious but kind.
  float w = (mood == MOOD_HAPPY) ? 14 : 11;
  float depth = (mood == MOOD_HAPPY) ? 3.5f : 2.0f;
  if (mood == MOOD_MYSTIC) { w = 10; depth = 1.0f; }
  for (int x = -(int)w; x <= (int)w; x++) {
    // Middle of the mouth sits lowest, the corners turn up.
    int y = (int)(cy - 3 + depth * (1.0f - (float)(x * x) / (w * w)) + 0.5f);
    fbRect((int)cx + x, y - 1, 1, 4, P_GLOW1);
    fbRect((int)cx + x, y, 1, 2, P_WHITE);
  }
}

static void pushFace() {
  static uint16_t line[FW * 2];
  tft.startWrite();
  tft.setAddrWindow(0, FACE_Y, FW * 2, FH * 2);
  for (int y = 0; y < FH; y++) {
    const uint8_t *row = fb + y * FW;
    for (int x = 0; x < FW; x++) {
      uint16_t c = pal[row[x]];
      line[2 * x] = c; line[2 * x + 1] = c;
    }
    tft.pushPixels(line, FW * 2);
    tft.pushPixels(line, FW * 2);
  }
  tft.endWrite();
}

static void updatePalette(uint32_t now) {
  float breath = 0.5f + 0.5f * sinf(now / 700.0f);
  pal[P_BLACK] = 0x0000;
  pal[P_GLOW1] = rgb(40 + 30 * breath, 0, 70 + 50 * breath);
  pal[P_GLOW2] = rgb(110 + 60 * breath, 20, 190 + 50 * breath);
  pal[P_WHITE] = rgb(235, 225, 255);
  pal[P_IRIS]  = mood == MOOD_MYSTIC ? rgb(255, 170, 0) : rgb(120, 40, 220);
  pal[P_IRIS2] = mood == MOOD_MYSTIC ? rgb(255, 220, 90) : rgb(180, 110, 255);
  pal[P_SHINE] = rgb(255, 255, 255);
  pal[P_MOUTH] = rgb(60, 0, 40);
  if (talking) ledColor(30 + 90 * mouthOpen, 0, 60 + 120 * mouthOpen);
  else ledColor(8 + 20 * breath, 0, 16 + 40 * breath);
}

void faceTick() {
  uint32_t now = millis();
  if (now - lastFrame < 40) return;  // ~25 fps
  lastFrame = now;

  if (now > nextLook) {
    // A steady gaze: mostly at you, with slow, small glances away.
    if (random(100) < 55) { lookTX = 0; lookTY = 0; }
    else { lookTX = random(-70, 71) / 100.0f; lookTY = random(-35, 36) / 100.0f; }
    nextLook = now + random(1800, 4800);
  }
  lookX += (lookTX - lookX) * 0.12f;
  lookY += (lookTY - lookY) * 0.12f;

  float open = (mood == MOOD_SURPRISED) ? 1.15f : 1.0f;
  if (!blinking && now > nextBlink) { blinking = true; blinkStart = now; }
  if (blinking) {
    float t = (now - blinkStart) / 170.0f;
    if (t >= 1) { blinking = false; nextBlink = now + random(1800, 5500); }
    else open *= fabsf(1 - 2 * t);
  }

  updatePalette(now);
  fbClear();
  drawEye(52, 28, open, true);
  drawEye(108, 28, open, false);
  drawMouth(80, 58);
  pushFace();
}

void setMood(Mood m) { mood = m; }
void faceLook(int dx, int dy) { lookTX = dx; lookTY = dy * 0.6f; nextLook = millis() + 1500; }

// ---------------------------------------------------------------------------
// 8-bit text and dialog box
// ---------------------------------------------------------------------------
static const int BOX_Y = 144, BOX_H = 96;
static const int LINE_CHARS = 24, LINES_PER_PAGE = 5;
static const int TEXT_X = 10, TEXT_Y = BOX_Y + 6, LINE_H = 17;

void text8(const String &s, int x, int y, uint16_t fg, int size, uint16_t bg) {
  tft.setTextFont(1);
  tft.setTextSize(size);
  tft.setTextColor(fg, bg);
  tft.setTextDatum(TL_DATUM);
  String u = s; u.toUpperCase();
  tft.drawString(u, x, y);
}

void text8c(const String &s, int cx, int y, uint16_t fg, int size, uint16_t bg) {
  tft.setTextFont(1);
  tft.setTextSize(size);
  tft.setTextColor(fg, bg);
  tft.setTextDatum(TC_DATUM);
  String u = s; u.toUpperCase();
  tft.drawString(u, cx, y);
  tft.setTextDatum(TL_DATUM);
}

void button8(int x, int y, int w, int h, const char *label, bool pressed, uint16_t border) {
  uint16_t bg = pressed ? border : TFT_BLACK;
  tft.fillRect(x, y, w, h, bg);
  tft.drawRect(x, y, w, h, border);
  tft.drawRect(x + 1, y + 1, w - 2, h - 2, border);
  int len = strlen(label);
  int size = (len * 12 + 4 <= w) ? 2 : 1;
  int th = 8 * size;
  text8c(label, x + w / 2, y + (h - th) / 2, pressed ? TFT_BLACK : COL_TEXT, size, bg);
}

static void dialogBox() {
  tft.fillRect(0, BOX_Y, 320, BOX_H, TFT_BLACK);
  tft.drawRect(2, BOX_Y, 316, BOX_H - 2, COL_VIOLET);
  tft.drawRect(4, BOX_Y + 2, 312, BOX_H - 6, COL_DIMVIO);
}

void oracleBegin() {
  randomSeed(esp_random());
  nextBlink = millis() + 1500;
}

void oracleScreen() {
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  lastFrame = 0;
  faceTick();
  dialogBox();
}

// Split text into display lines, honouring '\n' and '|' (page break marker
// is kept as an empty line flagged with '\f').
static int wrapText(const String &text, String *lines, int maxLines) {
  int n = 0;
  String cur, word;
  int curLen = 0, wordLen = 0;
  auto flushLine = [&]() { if (n < maxLines) lines[n++] = cur; cur = ""; curLen = 0; };
  auto flushWord = [&]() {
    if (wordLen == 0 && word.length() == 0) return;
    if (curLen > 0 && curLen + 1 + wordLen > LINE_CHARS) flushLine();
    if (curLen > 0) { cur += ' '; curLen++; }
    cur += word; curLen += wordLen;
    word = ""; wordLen = 0;
  };
  for (unsigned i = 0; i <= text.length(); i++) {
    char c = i < text.length() ? text[i] : '\0';
    if (c == ' ' || c == '\0' || c == '\n' || c == '|') {
      flushWord();
      if (c == '\n') flushLine();
      if (c == '|') { if (curLen) flushLine(); if (n < maxLines) lines[n++] = "\f"; }
    } else {
      word += c;
      if (c != '^') wordLen++;
      if (wordLen >= LINE_CHARS) flushWord();
    }
  }
  if (curLen) flushLine();
  // Balance long paragraphs: 6 lines become 3+3 instead of 5+1.
  String *tmp = new String[maxLines];
  int m = 0, start = 0;
  for (int i = 0; i <= n; i++) {
    if (i < n && lines[i] != "\f") continue;
    int len = i - start;
    int pages = (len + LINES_PER_PAGE - 1) / LINES_PER_PAGE;
    int per = pages > 0 ? (len + pages - 1) / pages : len;
    for (int k = 0; k < len && m < maxLines; k++) {
      if (k > 0 && k % per == 0 && m < maxLines) tmp[m++] = "\f";
      if (m < maxLines) tmp[m++] = lines[start + k];
    }
    if (i < n && m < maxLines) tmp[m++] = "\f";
    start = i + 1;
  }
  for (int i = 0; i < m; i++) lines[i] = tmp[i];
  delete[] tmp;
  return m;
}

// Idle the face while waiting; returns true when a tap arrives.
static bool idleUntilTap(int &x, int &y, uint32_t *hold = nullptr) {
  faceTick();
  return pollTap(x, y, hold);
}

static void drawMore(bool on) {
  uint16_t c = on ? COL_GOLD : TFT_BLACK;
  int x = 303, y = BOX_Y + BOX_H - 14;
  tft.fillTriangle(x, y, x + 10, y, x + 5, y + 6, c);
}

void speak(const String &text) {
  static String lines[160];
  int n = wrapText(text, lines, 160);
  flushTouch();
  bool skipAll = false;
  int i = 0;
  while (i < n && !skipAll) {
    dialogBox();
    // Gather a page.
    int row = 0;
    bool gold = false;
    bool fast = false;
    tft.setTextFont(1);
    tft.setTextSize(2);
    while (i < n && row < LINES_PER_PAGE) {
      if (lines[i] == "\f") { i++; if (row > 0) break; else continue; }
      String ln = lines[i++];
      ln.toUpperCase();
      int col = 0;
      for (unsigned k = 0; k < ln.length(); k++) {
        char c = ln[k];
        if (c == '^') { gold = !gold; continue; }
        tft.setTextColor(gold ? COL_GOLD : COL_TEXT, TFT_BLACK);
        tft.setCursor(TEXT_X + col * 12, TEXT_Y + row * LINE_H);
        tft.print(c);
        col++;
        if (!fast) {
          talking = true;
          bool vowel = strchr("AEIOUY", c) != nullptr;
          if (c == ' ' || c == '.' || c == ',') mouthOpen = 0.05f;
          else mouthOpen = vowel ? 0.6f + random(40) / 100.0f : 0.2f + random(30) / 100.0f;
          uint32_t until = millis() + (c == '.' || c == ',' ? 120 : 28);
          while (millis() < until) {
            faceTick();
            int tx, ty; uint32_t hold;
            if (pollTap(tx, ty, &hold)) { fast = true; if (hold > 700) skipAll = true; }
          }
        }
      }
      row++;
    }
    talking = false; mouthOpen = 0;
    if (skipAll) break;
    if (i >= n) {
      // Last page: wait for a tap to dismiss.
      int tx, ty; uint32_t t0 = millis();
      while (true) {
        drawMore(((millis() - t0) / 400) % 2 == 0);
        if (idleUntilTap(tx, ty)) break;
      }
      break;
    }
    int tx, ty; uint32_t hold = 0; uint32_t t0 = millis();
    while (true) {
      drawMore(((millis() - t0) / 400) % 2 == 0);
      if (idleUntilTap(tx, ty, &hold)) break;
    }
    if (hold > 700) skipAll = true;
  }
  talking = false; mouthOpen = 0;
  dialogBox();
}

int ask(const String &prompt, const char *const *options, int n) {
  String lines[4];
  int nl = wrapText(prompt, lines, 2);
  dialogBox();
  flushTouch();
  tft.setTextFont(1); tft.setTextSize(2);
  bool gold = false;
  for (int r = 0; r < nl; r++) {
    String ln = lines[r]; ln.toUpperCase();
    int col = 0;
    for (unsigned k = 0; k < ln.length(); k++) {
      char c = ln[k];
      if (c == '^') { gold = !gold; continue; }
      tft.setTextColor(gold ? COL_GOLD : COL_TEXT, TFT_BLACK);
      tft.setCursor(TEXT_X + col * 12, TEXT_Y + r * LINE_H);
      tft.print(c);
      col++;
      talking = true;
      mouthOpen = strchr("AEIOUY", c) ? 0.8f : (c == ' ' ? 0.05f : 0.3f);
      uint32_t until = millis() + 22;
      while (millis() < until) faceTick();
    }
  }
  talking = false; mouthOpen = 0;
  const int by = BOX_Y + 50, bh = 36, gap = 6;
  int bw = (308 - gap * (n - 1)) / n;
  for (int k = 0; k < n; k++) button8(6 + k * (bw + gap), by, bw, bh, options[k]);
  while (true) {
    int x, y;
    if (idleUntilTap(x, y)) {
      for (int k = 0; k < n; k++) {
        int bx = 6 + k * (bw + gap);
        if (x >= bx && x < bx + bw && y >= by - 6 && y < by + bh + 6) {
          button8(bx, by, bw, bh, options[k], true);
          delay(120);
          return k;
        }
      }
    }
  }
}

int menuList(const char *title, const char *const *options, int n) {
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  text8c(title, 160, 8, COL_GOLD, 2);
  const int y0 = 32, rh = 34;
  for (int k = 0; k < n; k++) button8(10, y0 + k * rh, 300, rh - 4, options[k]);
  flushTouch();
  while (true) {
    int x, y;
    if (pollTap(x, y)) {
      int k = (y - y0) / rh;
      if (y >= y0 && k >= 0 && k < n) {
        button8(10, y0 + k * rh, 300, rh - 4, options[k], true);
        delay(120);
        return k;
      }
    }
    delay(5);
  }
}

// ---------------------------------------------------------------------------
// Numeric keypad
// ---------------------------------------------------------------------------
static void drawValueBox(const String &v, int y, int h) {
  tft.fillRect(10, y, 300, h, TFT_BLACK);
  tft.drawRect(10, y, 300, h, COL_GOLD);
  String shown = v.length() > 24 ? v.substring(v.length() - 24) : v;
  text8(shown + "_", 18, y + (h - 16) / 2, COL_TEXT, 2);
}

static void promptHeader(const String &prompt, const String &hint) {
  String lines[3];
  int nl = wrapText(prompt, lines, 2);
  for (int r = 0; r < nl; r++) {
    String l = lines[r]; l.replace("^", "");
    text8(l, 10, 4 + r * 18, COL_GOLD, 2);
  }
  if (hint.length()) text8(hint, 10, 42, COL_DIMTEXT, 1);
}

bool keypadInput(const String &prompt, const String &hint, String &value,
                 bool allowNeg, bool allowDot, const char *skipLabel) {
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  promptHeader(prompt, hint);
  const int vy = 54, vh = 32;
  drawValueBox(value, vy, vh);
  const char *keys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9",
                          allowDot ? "." : "", "0", allowNeg ? "+/-" : ""};
  const int kx = 10, ky = 94, kw = 48, kh = 34, gap = 2;
  for (int i = 0; i < 12; i++) {
    if (!keys[i][0]) continue;
    button8(kx + (i % 3) * (kw + gap), ky + (i / 3) * (kh + gap), kw, kh, keys[i]);
  }
  const int ax = 164, aw = 150;
  button8(ax, ky, aw, kh, "DEL");
  if (skipLabel) button8(ax, ky + (kh + gap), aw, kh * 2 + gap, skipLabel, false, COL_DIMVIO);
  button8(ax, ky + 3 * (kh + gap), aw, kh, "OK", false, COL_GOLD);
  flushTouch();
  while (true) {
    int x, y;
    if (!pollTap(x, y)) { delay(5); continue; }
    if (y >= ky && x >= kx && x < kx + 3 * (kw + gap)) {
      int c = (x - kx) / (kw + gap), r = (y - ky) / (kh + gap);
      if (r > 3) continue;
      int i = r * 3 + c;
      String k = keys[i];
      if (k == "+/-") {
        if (value.startsWith("-")) value.remove(0, 1); else value = "-" + value;
      } else if (k == ".") {
        if (value.indexOf('.') < 0) value += ".";
      } else if (k.length() && value.length() < 10) {
        value += k;
      }
      drawValueBox(value, vy, vh);
    } else if (x >= ax && y >= ky) {
      int r = (y - ky) / (kh + gap);
      if (r == 0) { if (value.length()) value.remove(value.length() - 1); drawValueBox(value, vy, vh); }
      else if ((r == 1 || r == 2) && skipLabel) return false;
      else if (r == 3 && value.length() && value != "-" && value != ".") return true;
    }
  }
}

// ---------------------------------------------------------------------------
// QWERTY keyboard
// ---------------------------------------------------------------------------
bool keyboardInput(const String &prompt, String &value, int maxLen, const char *skipLabel) {
  static const char *rowsLower[3] = {"qwertyuiop", "asdfghjkl'", "zxcvbnm.-_"};
  static const char *rowsUpper[3] = {"QWERTYUIOP", "ASDFGHJKL\"", "ZXCVBNM,!?"};
  static const char *rowsSym[3]   = {"1234567890", "@#$%&*()+=", "/\\:;<>[]~^"};
  int page = 0;  // 0 lower, 1 upper, 2 symbols
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  promptHeader(prompt, "");
  const int vy = 40, vh = 30;
  drawValueBox(value, vy, vh);
  const int ky = 76, kw = 30, kh = 30, gap = 1, kx = 5;
  auto drawKeys = [&]() {
    const char **rows = page == 0 ? rowsLower : page == 1 ? rowsUpper : rowsSym;
    for (int r = 0; r < 3; r++)
      for (int c = 0; c < 10; c++) {
        char lbl[2] = {rows[r][c], 0};
        button8(kx + c * (kw + gap), ky + r * (kh + gap), kw, kh, lbl);
      }
    int by = ky + 3 * (kh + gap);
    button8(5, by, 50, kh, page == 1 ? "abc" : "ABC");
    button8(56, by, 50, kh, page == 2 ? "abc" : "123");
    button8(107, by, 70, kh, "SPACE");
    button8(178, by, 46, kh, "DEL");
    button8(225, by, 90, kh, "OK", false, COL_GOLD);
    if (skipLabel) button8(5, by + kh + 3, 310, 26, skipLabel, false, COL_DIMVIO);
  };
  drawKeys();
  flushTouch();
  while (true) {
    int x, y;
    if (!pollTap(x, y)) { delay(5); continue; }
    const char **rows = page == 0 ? rowsLower : page == 1 ? rowsUpper : rowsSym;
    int by = ky + 3 * (kh + gap);
    if (y >= ky && y < by) {
      int r = (y - ky) / (kh + gap), c = (x - kx) / (kw + gap);
      if (r >= 0 && r < 3 && c >= 0 && c < 10 && (int)value.length() < maxLen) {
        value += rows[r][c];
        drawValueBox(value, vy, vh);
      }
    } else if (y >= by && y < by + kh) {
      if (x < 56) { page = page == 1 ? 0 : 1; drawKeys(); }
      else if (x < 107) { page = page == 2 ? 0 : 2; drawKeys(); }
      else if (x < 178) { if ((int)value.length() < maxLen) { value += ' '; drawValueBox(value, vy, vh); } }
      else if (x < 225) { if (value.length()) value.remove(value.length() - 1); drawValueBox(value, vy, vh); }
      else return true;
    } else if (skipLabel && y >= by + kh + 3) {
      return false;
    }
  }
}
