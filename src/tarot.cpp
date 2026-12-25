#include "tarot.h"
#include "deck.h"
#include "hw.h"
#include "config.h"
#include "oracle.h"
#include "texts.h"
#include "store.h"
#include <math.h>

// ------------------------------------------------------------- geometry ----
// One card size for front and back. tools/fetch_tarot.py scales every scan to
// exactly CARD_W x CARD_H so the two faces line up during the flip.
static const int CARD_W = 184, CARD_H = 316;
static const int CARD_X = (240 - CARD_W) / 2, CARD_Y = (320 - CARD_H) / 2;
static const int CORNER = 9;
static const int ACX = 120, ACY = 150;   // procedural art centre
static const uint16_t FRONT_BG = 0x0843, PALE = 0xEF5D;
#define LINE COL_GOLD

static bool flipArt = false;  // reversed card: art rotated 180 degrees
static inline int AX(int x) { return flipArt ? ACX - x : ACX + x; }
static inline int AY(int y) { return flipArt ? ACY - y : ACY + y; }

static void L(int x1, int y1, int x2, int y2, uint16_t c = LINE) {
  tft.drawLine(AX(x1), AY(y1), AX(x2), AY(y2), c);
  tft.drawLine(AX(x1) + 1, AY(y1), AX(x2) + 1, AY(y2), c);
}
static void C(int x, int y, int r, uint16_t c = LINE) { tft.drawCircle(AX(x), AY(y), r, c); tft.drawCircle(AX(x), AY(y), r - 1, c); }
static void FC(int x, int y, int r, uint16_t c = LINE) { tft.fillCircle(AX(x), AY(y), r, c); }
static void FR(int x, int y, int w, int h, uint16_t c = LINE) {
  int x1 = AX(x), y1 = AY(y), x2 = AX(x + w), y2 = AY(y + h);
  tft.fillRect(min(x1, x2), min(y1, y2), abs(x2 - x1), abs(y2 - y1), c);
}
static void RR(int x, int y, int w, int h, uint16_t c = LINE) {
  L(x, y, x + w, y, c); L(x + w, y, x + w, y + h, c); L(x + w, y + h, x, y + h, c); L(x, y + h, x, y, c);
}
static void FT(int x1, int y1, int x2, int y2, int x3, int y3, uint16_t c = LINE) {
  tft.fillTriangle(AX(x1), AY(y1), AX(x2), AY(y2), AX(x3), AY(y3), c);
}
static void star(int x, int y, int r, int points, uint16_t c = LINE) {
  for (int i = 0; i < points; i++) {
    float a = i * 2 * M_PI / points - M_PI / 2, a2 = a + M_PI / points, a0 = a - M_PI / points;
    int ri = r * 0.4f;
    FT(x + r * cosf(a), y + r * sinf(a), x + ri * cosf(a2), y + ri * sinf(a2), x + ri * cosf(a0), y + ri * sinf(a0), c);
  }
  FC(x, y, r * 0.4f, c);
}
static void rays(int x, int y, int r1, int r2, int n, uint16_t c = LINE) {
  for (int i = 0; i < n; i++) {
    float a = i * 2 * M_PI / n;
    L(x + r1 * cosf(a), y + r1 * sinf(a), x + r2 * cosf(a), y + r2 * sinf(a), c);
  }
}
static void crescent(int x, int y, int r, int off, uint16_t c, uint16_t bg) {
  FC(x, y, r, c); FC(x + off, y - off / 3, r - 2, bg);
}
static void figure(int x, int y, int s, uint16_t c = PALE) {  // little stick person, feet at y
  FC(x, y - 5 * s, s + 1, c);
  L(x, y - 4 * s, x, y - 2 * s, c);
  L(x - 2 * s, y - 3 * s, x + 2 * s, y - 3 * s, c);
  L(x, y - 2 * s, x - s, y, c); L(x, y - 2 * s, x + s, y, c);
}
static void cup(int x, int y, uint16_t c = LINE) {
  FT(x - 12, y - 14, x + 12, y - 14, x, y, c); L(x, y, x, y + 10, c); L(x - 7, y + 10, x + 7, y + 10, c);
}
static void wave(int y, uint16_t c) {
  for (int x = -90; x < 90; x += 6) L(x, y + ((x / 6) % 2 ? 2 : -2), x + 6, y + ((x / 6) % 2 ? -2 : 2), c);
}

static void drawArt(int n) {
  const uint16_t V = COL_VIOLET, B = FRONT_BG, W = PALE, R = 0xF800, S = 0x6D9F;
  switch (n) {
    case 0:  // Fool: sun, cliff, traveller with bindle
      FC(55, -55, 16); rays(55, -55, 20, 28, 12);
      L(-90, 50, 20, 50); L(20, 50, 40, 80); figure(0, 48, 6);
      L(12, 18, 30, 8, W); FC(32, 6, 5, R);
      FC(-40, 44, 4, W); L(-40, 44, -46, 50, W);
      break;
    case 1:  // Magician: infinity, wand, table with symbols
      C(-12, -60, 10); C(12, -60, 10);
      L(0, -40, 0, 20, W); FC(0, -40, 4, W);
      FR(-70, 30, 140, 8, V);
      cup(-45, 18); star(-15, 14, 9, 5); C(15, 14, 9); L(45, 2, 45, 26);
      break;
    case 2:  // High Priestess: pillars and crescent
      FR(-75, -70, 22, 140, W); FR(53, -70, 22, 140, 0x2104);
      text8("B", AX(-68), AY(-60) - 4, B, 2, W);
      text8("J", AX(58), AY(-60) - 4, W, 2, 0x2104);
      crescent(0, -10, 30, 14, LINE, B);
      FC(0, 50, 6, S); L(-30, 60, 30, 60, S);
      break;
    case 3:  // Empress: Venus sign with a crown of stars
      C(0, -15, 32); L(0, 17, 0, 60); L(-20, 40, 20, 40);
      for (int i = 0; i < 12; i++) { float a = M_PI + i * M_PI / 11; star(70 * cosf(a), -15 + 55 * sinf(a) - 10, 5, 5, W); }
      break;
    case 4:  // Emperor: throne, ram horns, ankh
      RR(-50, -30, 100, 100, V);
      C(-50, -45, 14); C(50, -45, 14);
      C(0, -10, 10, W); L(0, 0, 0, 45, W); L(-15, 12, 15, 12, W);
      break;
    case 5:  // Hierophant: triple cross and crossed keys
      L(0, -70, 0, 20); L(-14, -55, 14, -55); L(-20, -42, 20, -42); L(-26, -29, 26, -29);
      L(-40, 30, 40, 70, W); L(40, 30, -40, 70, W);
      C(-40, 30, 7, W); C(40, 30, 7, W);
      break;
    case 6:  // Lovers: angel sun, two figures, heart
      FC(0, -60, 14); rays(0, -60, 18, 26, 10);
      figure(-40, 60, 7); figure(40, 60, 7);
      FC(-7, 0, 9, R); FC(7, 0, 9, R); FT(-16, 3, 16, 3, 0, 22, R);
      break;
    case 7:  // Chariot: canopy of stars, car, two sphinxes
      RR(-40, -20, 80, 50);
      for (int i = -30; i <= 30; i += 15) star(i, -40, 5, 5, W);
      L(-50, -30, 50, -30);
      FC(-55, 55, 13, W); FC(55, 55, 13, 0x4208);
      C(-20, 40, 10); C(20, 40, 10);
      break;
    case 8:  // Strength: infinity over a lion's head
      C(-10, -65, 8); C(10, -65, 8);
      rays(0, 10, 28, 46, 18); FC(0, 10, 28);
      FC(-10, 2, 4, B); FC(10, 2, 4, B); FT(-6, 16, 6, 16, 0, 22, B);
      break;
    case 9:  // Hermit: lantern with star, staff
      L(30, -70, 30, 75, W);
      L(-20, -40, -20, -30); RR(-34, -30, 28, 36); star(-20, -12, 10, 6, W);
      L(-90, 75, 90, 75, V);
      break;
    case 10:  // Wheel of Fortune
      C(0, 0, 60); C(0, 0, 45); C(0, 0, 12); rays(0, 0, 12, 60, 8);
      text8("T", AX(-4), AY(-56) - 8, W, 2, B);
      star(-75, -65, 8, 5, W); star(75, -65, 8, 5, W); star(-75, 65, 8, 5, W); star(75, 65, 8, 5, W);
      break;
    case 11:  // Justice: sword and scales
      L(0, -70, 0, 60, W); L(-8, 45, 8, 45, W);
      L(-50, -30, 50, -30);
      L(-50, -30, -62, 0); L(-50, -30, -38, 0); FR(-64, 0, 28, 4);
      L(50, -30, 38, 0); L(50, -30, 62, 0); FR(36, 0, 28, 4);
      break;
    case 12:  // Hanged Man: T cross, inverted figure, halo
      L(-50, -70, 50, -70, 0x8A22); L(0, -70, 0, -55, W);
      FC(0, 10, 10, LINE); FC(0, 10, 7, W);
      L(0, -55, 0, -10, W); L(-15, -40, 15, -40, W); L(0, -55, 12, -48, W);
      break;
    case 13:  // Death: skull, rising sun between towers
      FC(0, 55, 25, LINE); FR(-90, 55, 180, 30, B);
      FR(-70, 10, 18, 45, V); FR(52, 10, 18, 45, V);
      FC(0, -25, 26, W); FR(-14, -6, 28, 16, W);
      FC(-10, -28, 6, B); FC(10, -28, 6, B); FT(-3, -15, 3, -15, 0, -20, B);
      for (int i = -10; i <= 10; i += 5) L(i, -2, i, 8, B);
      break;
    case 14:  // Temperance: two cups and a flowing stream
      cup(-40, -20); cup(40, 10);
      for (int i = 0; i < 9; i++) FC(-40 + i * 10, -20 + i * 3 - (int)(10 * sinf(i * M_PI / 8)), 3, S);
      FT(-12, 40, 12, 40, 0, 60, W);
      break;
    case 15:  // Devil: inverted pentagram and horns
      for (int i = 0; i < 5; i++) {
        float a1 = M_PI / 2 + i * 4 * M_PI / 5, a2 = M_PI / 2 + (i + 1) * 4 * M_PI / 5;
        L(40 * cosf(a1), -10 + 40 * sinf(a1), 40 * cosf(a2), -10 + 40 * sinf(a2), R);
      }
      C(0, -10, 44, R);
      L(-30, -60, -45, -85); L(30, -60, 45, -85);
      L(-30, 60, 30, 60, W); C(-15, 60, 6, W); C(15, 60, 6, W);
      break;
    case 16:  // Tower: tower, falling crown, lightning
      FR(-25, -40, 50, 110, V);
      FR(-8, -10, 16, 20, LINE); FR(-8, 30, 16, 20, LINE);
      FT(-30, -50, 30, -50, 0, -62, LINE);
      L(60, -85, 35, -55, W); L(35, -55, 55, -50, W); L(55, -50, 25, -25, W);
      FC(-55, 0, 4, R); FC(-60, 30, 4, R); FC(58, 20, 4, R);
      break;
    case 17:  // Star: big star, seven little stars, water
      star(0, -30, 34, 8);
      for (int i = 0; i < 7; i++) { float a = i * 2 * M_PI / 7; star(70 * cosf(a), -30 + 40 * sinf(a), 6, 8, W); }
      wave(55, S); wave(68, S);
      break;
    case 18:  // Moon: face moon, towers, path, drops
      crescent(0, -45, 30, 14, LINE, B);
      FR(-80, -10, 18, 50, V); FR(62, -10, 18, 50, V);
      for (int i = 0; i < 6; i++) FC(-25 + i * 10, -5 + (i % 2) * 6, 2, W);
      L(0, 75, -12, 50, LINE); L(-12, 50, 8, 30, LINE); wave(70, S);
      break;
    case 19:  // Sun: blazing sun and sunflowers
      FC(0, -25, 32); rays(0, -25, 36, 55, 16);
      FC(-10, -30, 3, B); FC(10, -30, 3, B);
      for (int i = -50; i <= 50; i += 50) { L(i, 40, i, 75, 0x3666); FC(i, 40, 9, LINE); FC(i, 40, 4, 0x8A22); }
      break;
    case 20:  // Judgement: trumpet, rays, rising figures
      L(-40, -60, 30, -30); FT(30, -30, 45, -45, 45, -15);
      rays(-40, -60, 10, 30, 8, W);
      FR(-70, 50, 40, 20, V); FR(30, 50, 40, 20, V);
      figure(-50, 50, 5); figure(50, 50, 5); figure(0, 70, 5);
      break;
    default:  // World: wreath, dancer, four corners
      for (int i = 0; i < 24; i++) { float a = i * 2 * M_PI / 24; FC(45 * cosf(a), 65 * sinf(a), 5, 0x3666); }
      figure(0, 30, 8, W);
      star(-75, -70, 7, 5); star(75, -70, 7, 5); star(-75, 70, 7, 5); star(75, 70, 7, 5);
      break;
  }
}

// ------------------------------------------------------------ card back ----
// Drawn once into an 8-bit palette buffer so the flip animation can squeeze it
// column by column. It is 180-degree symmetric, like a real tarot back, so a
// reversed card can't be told apart from the back.
enum {
  B_OUT, B_CREAM, B_EDGE, B_FIELD, B_LATTICE, B_STARDIM, B_GOLD, B_GOLDDK, B_PLUM, B_PETAL,
  B_PETAL2, B_IRIS, B_IRIS2, B_MOONDK, B_WHITE, B_STAR, B_COUNT
};
static uint16_t backPal[B_COUNT];
static uint8_t *backBuf = nullptr;

static inline uint16_t c565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

// Distance (pixels) from the card's rounded outline, negative outside.
static float edgeDist(float x, float y) {
  float dx = fminf(x, CARD_W - 1 - x), dy = fminf(y, CARD_H - 1 - y);
  if (dx < CORNER && dy < CORNER) {
    float ex = CORNER - dx, ey = CORNER - dy;
    return CORNER - sqrtf(ex * ex + ey * ey);
  }
  return fminf(dx, dy);
}

static bool sparkle(float u, float v, float sx, float sy, float s) {
  float du = fabsf(u - sx), dv = fabsf(v - sy);
  return (du < 0.8f && dv < s) || (dv < 0.8f && du < s) || (du + dv < s * 0.45f);
}

static uint8_t backPixel(int x, int y) {
  float fx = x + 0.5f, fy = y + 0.5f;
  float d = edgeDist(fx - 0.5f, fy - 0.5f);
  if (d < 0) return B_OUT;
  if (d < 5) return B_CREAM;           // cream border, like the 1909 card fronts
  if (d < 6) return B_EDGE;
  // Work in the top half; the bottom half is the same design rotated 180.
  float u = fx - CARD_W / 2.0f, v = fy - CARD_H / 2.0f;
  if (v > 0) { u = -u; v = -v; }
  // Gold double frame with corner rosettes.
  if (d >= 10 && d < 11.5f) return B_GOLD;
  if (d >= 13.5f && d < 14.5f) return B_GOLDDK;
  float ax = fabsf(u), cxr = CARD_W / 2.0f - 19, cyr = CARD_H / 2.0f - 19;
  float rq = sqrtf((ax - cxr) * (ax - cxr) + (v + cyr) * (v + cyr));
  if (rq < 2.5f) return B_GOLD;
  if (rq >= 5 && rq < 6.2f) return B_GOLD;
  if (rq < 10 && d >= 11.5f && d < 13.5f) return B_FIELD;
  if (d < 14.5f) return B_FIELD;

  float r = sqrtf(u * u + v * v), th = atan2f(v, u);
  // Central mandala.
  if (r < 76) {
    // The Oracle's eye.
    float ex = u / 23.0f;
    if (fabsf(ex) < 1) {
      float h = 12.0f * (1 - ex * ex);
      float ay = fabsf(fy - CARD_H / 2.0f);
      float ux = fx - CARD_W / 2.0f;
      if (ay < h - 1.2f) {
        float ir = sqrtf(ux * ux + (fy - CARD_H / 2.0f) * (fy - CARD_H / 2.0f));
        float hx = ux + 3, hy = (fy - CARD_H / 2.0f) + 3;
        if (hx * hx + hy * hy < 3.2f) return B_WHITE;
        if (ir < 3.6f) return B_OUT;
        if (ir < 6) return B_IRIS2;
        if (ir < 9) return B_IRIS;
        return B_WHITE;
      }
      if (ay < h + 0.4f) return B_GOLD;
    }
    if (r < 15) return B_PLUM;
    // Eight-pointed star.
    float k = fabsf(cosf(4 * th));
    float sr = 16 + 18 * k * k * k * k * k * k;
    if (r < sr - 1.3f) return r < 20 ? B_PLUM : B_GOLDDK;
    if (r < sr) return B_GOLD;
    if (r < 36) return B_PLUM;
    if (r < 37.5f) return B_GOLD;
    // Two rings of twelve petals.
    float p1 = 37 + 27 * fabsf(cosf(6 * th));
    float p2 = 37 + 20 * fabsf(cosf(6 * th + M_PI / 2));
    if (r < p1 - 1.4f) return B_PETAL;
    if (r < p1) return B_GOLD;
    if (r < p2 - 1.4f) return B_PETAL2;
    if (r < p2) return B_GOLDDK;
    if (r < 66) return B_PLUM;
    if (r < 67.2f) return B_GOLD;
    if (r < 71.5f) {
      // Twelve zodiac beads.
      float a = fmodf(th + 2 * M_PI + M_PI / 12, M_PI / 6) - M_PI / 12;
      float bx = 69.2f * a, by = r - 69.2f;
      if (bx * bx + by * by < 3.2f) return B_GOLD;
      return B_PLUM;
    }
    if (r < 73) return B_GOLD;
    if (r < 76) return B_FIELD;
  }
  // Row of moon phases near each end.
  static const float PHASE[5] = {60, 110, 180, 250, 300};
  for (int i = 0; i < 5; i++) {
    float mx = -64 + 32 * i, my = -118;
    float du = u - mx, dv = v - my, mr = sqrtf(du * du + dv * dv);
    if (mr < 9.5f) {
      if (mr >= 8.3f) return B_GOLDDK;
      float px = du / 8.3f, pz = sqrtf(fmaxf(0, 1 - px * px - (dv / 8.3f) * (dv / 8.3f)));
      float e = PHASE[i] * M_PI / 180;
      return px * sinf(e) - pz * cosf(e) > 0 ? B_CREAM : B_MOONDK;
    }
  }
  if (fabsf(v + 118) < 0.6f && fabsf(u) < 80) return B_GOLDDK;   // line the moons sit on
  // Sparkles between the moons and the mandala.
  if (sparkle(u, v, 0, -95, 7)) return B_GOLD;
  if (sparkle(u, v, -52, -90, 4) || sparkle(u, v, 52, -90, 4)) return B_STAR;
  if (sparkle(u, v, -64, -50, 3) || sparkle(u, v, 64, -50, 3)) return B_STAR;
  // Field: fine diamond lattice and a scatter of stars.
  uint32_t hsh = (uint32_t)(x * 73856093u) ^ (uint32_t)(y * 19349663u);
  hsh ^= hsh >> 13; hsh *= 0x5bd1e995u; hsh ^= hsh >> 15;
  if (hsh % 157 == 0) return B_STAR;
  if (hsh % 41 == 0) return B_STARDIM;
  int ix = (int)floorf(u + 200), iy = (int)floorf(v + 400);
  if ((ix + iy) % 12 == 0 || (ix - iy + 1200) % 12 == 0) return B_LATTICE;
  return B_FIELD;
}

static void buildBack() {
  if (backBuf) return;
  backBuf = (uint8_t *)malloc(CARD_W * CARD_H);
  if (!backBuf) return;
  backPal[B_OUT] = TFT_BLACK;
  backPal[B_CREAM] = c565(236, 226, 196);
  backPal[B_EDGE] = c565(60, 40, 30);
  backPal[B_FIELD] = c565(16, 10, 44);
  backPal[B_LATTICE] = c565(44, 24, 88);
  backPal[B_STARDIM] = c565(110, 110, 150);
  backPal[B_GOLD] = c565(236, 184, 64);
  backPal[B_GOLDDK] = c565(150, 100, 30);
  backPal[B_PLUM] = c565(44, 12, 64);
  backPal[B_PETAL] = c565(116, 44, 176);
  backPal[B_PETAL2] = c565(72, 26, 124);
  backPal[B_IRIS] = c565(120, 60, 220);
  backPal[B_IRIS2] = c565(180, 130, 255);
  backPal[B_MOONDK] = c565(34, 34, 66);
  backPal[B_WHITE] = c565(250, 248, 240);
  backPal[B_STAR] = c565(230, 230, 255);
  for (int y = 0; y < CARD_H; y++)
    for (int x = 0; x < CARD_W; x++) backBuf[y * CARD_W + x] = backPixel(x, y);
}

static void freeBack() { free(backBuf); backBuf = nullptr; }

// Card back squeezed to width w (centred), for the flip.
static void cardBack(int w) {
  static uint16_t line[CARD_W];
  tft.fillRect(CARD_X, CARD_Y, CARD_W, CARD_H, TFT_BLACK);
  if (w < 2) return;
  buildBack();
  int x0 = CARD_X + (CARD_W - w) / 2;
  if (!backBuf) { tft.fillRoundRect(x0, CARD_Y, w, CARD_H, CORNER, 0x3008); return; }
  tft.startWrite();
  tft.setAddrWindow(x0, CARD_Y, w, CARD_H);
  for (int y = 0; y < CARD_H; y++) {
    const uint8_t *row = backBuf + y * CARD_W;
    for (int i = 0; i < w; i++) line[i] = backPal[row[i * CARD_W / w]];
    tft.pushPixels(line, w);
  }
  tft.endWrite();
}

// ----------------------------------------------------------- card fronts ---
static void maskCorners() {
  // Round the corners of the scanned card to match the back.
  for (int y = 0; y < CORNER; y++)
    for (int x = 0; x < CORNER; x++)
      if (edgeDist(x, y) < 0) {
        tft.drawPixel(CARD_X + x, CARD_Y + y, TFT_BLACK);
        tft.drawPixel(CARD_X + CARD_W - 1 - x, CARD_Y + y, TFT_BLACK);
        tft.drawPixel(CARD_X + x, CARD_Y + CARD_H - 1 - y, TFT_BLACK);
        tft.drawPixel(CARD_X + CARD_W - 1 - x, CARD_Y + CARD_H - 1 - y, TFT_BLACK);
      }
}

#if __has_include("tarot_art.h")
// Real Rider-Waite-Smith (1909) art, embedded as JPEGs.
#include "tarot_art.h"
#include <TJpg_Decoder.h>
#define HAVE_TAROT_ART 1
#ifndef TAROT_ART_COUNT
#define TAROT_ART_COUNT 22
#endif
static int artX, artY, artW, artH;
static bool artFlip;
static uint16_t *thumb = nullptr;   // half-size front for the flip animation
static const int TW = CARD_W / 2, TH = CARD_H / 2;

static bool jpgBlock(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bmp) {
  if (artFlip) {
    // Rotate 180 degrees: reverse the block and mirror its position.
    for (uint32_t i = 0, j = (uint32_t)w * h - 1; i < j; i++, j--) { uint16_t t = bmp[i]; bmp[i] = bmp[j]; bmp[j] = t; }
    x = artX + artW - (x - artX) - w;
    y = artY + artH - (y - artY) - h;
  }
  tft.pushImage(x, y, w, h, bmp);
  return true;
}

static bool thumbBlock(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bmp) {
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) {
      int tx = x + i, ty = y + j;
      if (tx < TW && ty < TH) thumb[ty * TW + tx] = bmp[j * w + i];
    }
  return true;
}

static bool drawRealCard(int idx, bool reversed) {
  if (idx >= TAROT_ART_COUNT) return false;
  const TarotArt &a = TAROT_ART[idx];
  artW = a.w; artH = a.h;
  artX = (240 - artW) / 2; artY = (320 - artH) / 2;
  artFlip = reversed;
  tft.fillScreen(TFT_BLACK);
  TJpgDec.setJpgScale(1);
  TJpgDec.setCallback(jpgBlock);
  tft.setSwapBytes(true);
  TJpgDec.drawJpg(artX, artY, a.jpg, a.len);
  tft.setSwapBytes(false);
  if (artW == CARD_W && artH == CARD_H) maskCorners();
  return true;
}

static bool buildThumb(int idx) {
  if (idx >= TAROT_ART_COUNT || TAROT_ART[idx].w != CARD_W) return false;
  if (!thumb) thumb = (uint16_t *)malloc(TW * TH * 2);
  if (!thumb) return false;
  memset(thumb, 0, TW * TH * 2);
  TJpgDec.setJpgScale(2);
  TJpgDec.setCallback(thumbBlock);
  TJpgDec.drawJpg(0, 0, TAROT_ART[idx].jpg, TAROT_ART[idx].len);
  TJpgDec.setJpgScale(1);
  return true;
}

static void freeThumb() { free(thumb); thumb = nullptr; }
#endif

static void cardFrontBlank(int w) {
  tft.fillRect(CARD_X, CARD_Y, CARD_W, CARD_H, TFT_BLACK);
  if (w < 2) return;
  int x = CARD_X + (CARD_W - w) / 2;
  tft.fillRoundRect(x, CARD_Y, w, CARD_H, CORNER, backPal[B_CREAM] ? backPal[B_CREAM] : PALE);
  if (w > 14) tft.fillRect(x + 6, CARD_Y + 6, w - 12, CARD_H - 12, FRONT_BG);
}

// Front squeezed to width w, from the half-size thumbnail when we have one.
static void cardFrontSqueezed(int idx, bool reversed, int w) {
#ifdef HAVE_TAROT_ART
  if (thumb && w >= 2) {
    static uint16_t line[CARD_W];
    tft.fillRect(CARD_X, CARD_Y, CARD_W, CARD_H, TFT_BLACK);
    int x0 = CARD_X + (CARD_W - w) / 2;
    tft.startWrite();
    tft.setAddrWindow(x0, CARD_Y, w, CARD_H);
    tft.setSwapBytes(true);
    for (int y = 0; y < CARD_H; y++) {
      int ty = reversed ? TH - 1 - y / 2 : y / 2;
      for (int i = 0; i < w; i++) {
        int tx = i * TW / w;
        if (reversed) tx = TW - 1 - tx;
        line[i] = thumb[ty * TW + tx];
      }
      tft.pushPixels(line, w);
    }
    tft.setSwapBytes(false);
    tft.endWrite();
    return;
  }
#endif
  (void)idx; (void)reversed;
  cardFrontBlank(w);
}

static void cardFront(int idx, bool reversed) {
#ifdef HAVE_TAROT_ART
  if (drawRealCard(idx, reversed)) return;
#endif
  tft.fillScreen(TFT_BLACK);
  cardFrontBlank(CARD_W);
  const Card &c = DECK[idx];
  text8c(cardNumeral(idx), 120, 16, COL_GOLD, idx < 22 ? 3 : 2, FRONT_BG);
  tft.drawFastHLine(40, 44, 160, COL_DIMVIO);
  if (idx < 22) {
    flipArt = reversed;
    drawArt(idx);
    flipArt = false;
  } else {
    text8c(SUIT_NAMES[cardSuit(idx)], 120, 140, PALE, 2, FRONT_BG);
  }
  tft.drawFastHLine(40, 246, 160, COL_DIMVIO);
  String name = c.name;
  int size = name.length() * 12 <= 170 ? 2 : 1;
  text8c(name, 120, 256, COL_GOLD, size, FRONT_BG);
  text8c(reversed ? "- reversed -" : c.keywords, 120, 280, reversed ? 0xF8A0 : PALE, 1, FRONT_BG);
  if (reversed) text8c(c.keywords, 120, 292, PALE, 1, FRONT_BG);
}

static void flip(int idx, bool reversed) {
#ifdef HAVE_TAROT_ART
  buildThumb(idx);
#endif
  const int steps = 9;
  for (int s = 1; s <= steps; s++) {
    int w = (int)(CARD_W * cosf(s * (M_PI / 2) / steps));
    cardBack(max(w, 0));
    ledColor(40, 30, 0);
  }
  for (int s = steps - 1; s >= 1; s--) {
    int w = (int)(CARD_W * cosf(s * (M_PI / 2) / steps));
    cardFrontSqueezed(idx, reversed, max(w, 2));
  }
  cardFront(idx, reversed);
#ifdef HAVE_TAROT_ART
  freeThumb();
#endif
  ledColor(120, 80, 0);
}

static void showBack() {
  setPortrait();
  tft.fillScreen(TFT_BLACK);
  cardBack(CARD_W);
}

// -------------------------------------------------------------- daily draw -
static void todaysCard(int &idx, bool &reversed) {
  uint32_t seed = dailySeed() * 2654435761u ^ 0x5EED7A20u;
  seed ^= seed >> 16;
  idx = seed % DECK_SIZE;
  reversed = ((seed >> 8) % 10) < 3;
}

String tarotTodayText() {
  int idx; bool reversed;
  todaysCard(idx, reversed);
  const Card &c = DECK[idx];
  return String(c.name) + (reversed ? " (reversed)" : "") + " - " + c.keywords + "\n" +
         (reversed ? c.reversed : c.upright) + "\nOn the card: " + c.scene;
}

static String dailyCardText(int idx, bool reversed, const Chart &natal, const Chart &now) {
  const Card &c = DECK[idx];
  String s = String("Today you drew ^") + c.name + "^" + (reversed ? ", reversed." : ".") + " ";
  s += reversed ? c.reversed : c.upright;
  s += "|";
  // Personal tie-in with the sky and the natal chart.
  int sunSign = signOf(natal.body[SUN].lon);
  s += moonToday(now) + " ";
  static const char *const ELEMENT_TIE[4] = {
    "Your fiery spirit wants to act on this card right away.",
    "Your earthy nature will ground this card in something practical.",
    "Your airy mind will want to talk this card through with someone.",
    "Your watery heart will feel this card before you understand it."
  };
  s += String(sunSign == 0 || sunSign == 10 ? "As an ^" : "As a ^") + SIGN_NAMES[sunSign] + "^, " + ELEMENT_TIE[sunSign % 4];
  s += "|The card stays with you until midnight. Think of it when you need guidance.";
  return s;
}

static void dailyCard(const Chart &natal, const Chart &now) {
  int idx; bool reversed;
  todaysCard(idx, reversed);

  showBack();
  flushTouch();
  uint32_t t0 = millis();
  int x, y;
  const uint16_t field = c565(16, 10, 44);
  while (!pollTap(x, y)) {
    // Blinking hint on the card, pulsing LED.
    bool on = ((millis() - t0) / 500) % 2 == 0;
    tft.fillRect(80, 290, 80, 10, field);
    #if HAS_TOUCH
    if (on) text8c("tap to flip", 120, 291, COL_GOLD, 1, field);
#else
    if (on) text8c("press to flip", 120, 291, COL_GOLD, 1, field);
#endif
    float b = 0.5f + 0.5f * sinf(millis() / 300.0f);
    ledColor(40 * b, 0, 80 * b);
    delay(10);
  }
  flip(idx, reversed);
  freeBack();
  flushTouch();
  waitTap(x, y);

  // The Oracle explains.
  oracleScreen();
  setMood(MOOD_MYSTIC);
  speak(dailyCardText(idx, reversed, natal, now));
  setMood(MOOD_NORMAL);
}

// ----------------------------------------------------------------- catalog -
static String cardDescription(int idx) {
  const Card &c = DECK[idx];
  int suit = cardSuit(idx);
  String s = String("^") + c.name + "^. ";
  if (suit == 0) s += String("Major Arcana, card ") + cardNumeral(idx) + ". ";
  else {
    static const char *const SUIT_TEXT[5] = {"", "Wands are fire: passion, ambition and action.",
                                             "Cups are water: love, feelings and intuition.",
                                             "Swords are air: thought, truth and conflict.",
                                             "Pentacles are earth: work, money and the body."};
    s += SUIT_TEXT[suit];
    s += " ";
  }
  s += String("|") + c.scene + "|^Upright:^ " + c.upright + "|^Reversed:^ " + c.reversed;
  return s;
}

static void viewCard(int idx, int first, int count) {
  while (true) {
    setPortrait();
    cardFront(idx, false);
    flushTouch();
    int x, y;
    waitTap(x, y);
    oracleScreen();
    setMood(MOOD_MYSTIC);
    speak(cardDescription(idx));
    setMood(MOOD_NORMAL);
    static const char *const OPTS[4] = {"PREV", "SEE CARD", "NEXT", "LIST"};
    int c = ask(String(DECK[idx].name) + ": " + DECK[idx].keywords, OPTS, 4);
    if (c == 0) idx = first + (idx - first + count - 1) % count;
    else if (c == 2) idx = first + (idx - first + 1) % count;
    else if (c == 3) return;
  }
}

static void cardGrid(int suit) {
  int first = suit == 0 ? 0 : 22 + (suit - 1) * 14;
  int count = suit == 0 ? 22 : 14;
  const int perPage = 14, y0 = 26, rh = 26;
  int page = 0, pages = (count + perPage - 1) / perPage;
  while (true) {
    setLandscape();
    tft.fillScreen(TFT_BLACK);
    String title = SUIT_NAMES[suit];
    if (pages > 1) title += String(" ") + (page + 1) + "/" + pages;
    text8c(title, 160, 5, COL_GOLD, 2);
    int n = min(perPage, count - page * perPage);
    static const char *const RANKS[14] = {"Ace", "Two", "Three", "Four", "Five", "Six", "Seven",
                                          "Eight", "Nine", "Ten", "Page", "Knight", "Queen", "King"};
    for (int k = 0; k < n; k++) {
      int idx = first + page * perPage + k;
      int bx = 6 + (k / 7) * 156, by = y0 + (k % 7) * rh;
      tft.drawRect(bx, by, 152, rh - 3, COL_VIOLET);
      tft.drawRect(bx + 1, by + 1, 150, rh - 5, COL_VIOLET);
      navStop(bx, by, 152, rh - 3, COL_VIOLET, "");
      if (suit == 0) {
        text8(cardNumeral(idx), bx + 6, by + 8, COL_GOLD, 1);
        text8(DECK[idx].name, bx + 38, by + 8, COL_TEXT, 1);
      } else {
        text8c(RANKS[k], bx + 76, by + 4, COL_TEXT, 2);
      }
    }
    if (pages > 1) {
      button8(6, 210, 100, 28, "< PREV", false, COL_DIMVIO);
      button8(214, 210, 100, 28, "NEXT >", false, COL_DIMVIO);
    }
    button8(110, 210, 100, 28, "BACK", false, COL_GOLD);
    flushTouch();
    int x, y;
    while (true) {
      if (!pollTap(x, y)) { delay(5); continue; }
      if (y >= 208) {
        if (x >= 110 && x < 210) return;
        if (pages > 1) { page = (page + (x < 110 ? pages - 1 : 1)) % pages; break; }
        continue;
      }
      int row = (y - y0) / rh, col = x < 160 ? 0 : 1;
      int k = col * 7 + row;
      if (y < y0 || row > 6 || k >= n) continue;
      viewCard(first + page * perPage + k, first, count);
      break;
    }
  }
}

static void catalog() {
  static const char *const SUITS[6] = {"MAJOR ARCANA", "WANDS", "CUPS", "SWORDS", "PENTACLES", "BACK"};
  while (true) {
    int s = menuList("THE DECK", SUITS, 6);
    if (s == 5) return;
    cardGrid(s);
  }
}

void tarotMenu(const Chart &natal, const Chart &now) {
  static const char *const OPTS[3] = {"DAILY CARD", "THE DECK", "BACK"};
  oracleScreen();
  int c = ask("Draw today's card, or browse the whole deck?", OPTS, 3);
  if (c == 0) dailyCard(natal, now);
  else if (c == 1) catalog();
}

void tarotDraw(const Chart &natal, const Chart &now) { dailyCard(natal, now); }
