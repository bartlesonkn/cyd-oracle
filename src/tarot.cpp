#include "tarot.h"
#include "hw.h"
#include "oracle.h"
#include "texts.h"
#include "store.h"
#include <math.h>

struct Card { const char *numeral, *name, *keywords, *upright, *reversed; };

static const Card CARDS[22] = {
  {"0", "The Fool", "beginnings, leaps, innocence",
   "A new journey starts now. Leap with an open heart, even if you cannot see the whole path.",
   "Look before you leap. Recklessness or fear of the unknown is holding you back."},
  {"I", "The Magician", "will, skill, manifestation",
   "You have every tool you need. Focus your will and turn an idea into something real.",
   "Talent is scattered or misused. Beware of tricks, including the ones you play on yourself."},
  {"II", "The High Priestess", "intuition, mystery, silence",
   "The answer is already inside you. Be still, watch your dreams, and trust what you sense.",
   "You are ignoring your inner voice. Secrets surface, and the noise needs to quiet down."},
  {"III", "The Empress", "abundance, nurture, beauty",
   "Life is fertile. Create, nurture and enjoy the senses. Something you planted is growing.",
   "You are giving too much or too little. Return to self care before caring for others."},
  {"IV", "The Emperor", "structure, authority, stability",
   "Take command. Order, boundaries and a clear plan will protect what you are building.",
   "Control has become rigidity. Soften, or face a struggle with authority."},
  {"V", "The Hierophant", "tradition, teaching, belief",
   "Wisdom comes from a mentor or a tried path. Learn the rules before you break them.",
   "Question the rules that no longer fit you. Your own path is calling."},
  {"VI", "The Lovers", "love, union, choice",
   "A meaningful bond or an important choice. Follow what your heart and values both agree on.",
   "Imbalance in a relationship, or a choice made against your values. Realign."},
  {"VII", "The Chariot", "willpower, victory, drive",
   "Victory through determination. Hold the reins of opposing forces and charge ahead.",
   "You are pulled in too many directions. Regain control before you push forward."},
  {"VIII", "Strength", "courage, patience, compassion",
   "Gentle strength wins today. Tame the wild thing with patience, not force.",
   "Self doubt is creeping in. Your courage is still there, quieter than usual."},
  {"IX", "The Hermit", "solitude, wisdom, searching",
   "Step back and turn inward. A lantern of insight shines brightest in quiet places.",
   "Too much isolation. It is time to come back and share what you have learned."},
  {"X", "Wheel of Fortune", "cycles, fate, turning points",
   "The wheel turns in your favor. Luck and change arrive, ride the momentum.",
   "A downturn in the cycle. Accept what you cannot control, it will turn again."},
  {"XI", "Justice", "truth, fairness, cause and effect",
   "Truth and fairness prevail. Your choices return to you, so choose honestly.",
   "Something is unfair or unexamined. Take responsibility and seek the truth."},
  {"XII", "The Hanged Man", "surrender, pause, new view",
   "Pause and let go. Seeing the world upside down reveals what you missed.",
   "You are stalling or resisting a needed sacrifice. Stop waiting and decide."},
  {"XIII", "Death", "endings, transformation, release",
   "An ending clears the way for rebirth. Release what is finished and make room.",
   "You are clinging to what has already ended. Change is coming either way."},
  {"XIV", "Temperance", "balance, moderation, healing",
   "Blend opposites with patience. The middle way brings healing and calm.",
   "Excess and haste upset your balance. Slow down and find your center."},
  {"XV", "The Devil", "temptation, shadow, chains",
   "Look at what binds you, a habit, a fear, a desire. The chains are looser than they seem.",
   "You are breaking free. A bad pattern is losing its grip on you."},
  {"XVI", "The Tower", "upheaval, revelation, awakening",
   "Sudden change shakes false foundations. What falls was not meant to stand.",
   "You sense the shake-up coming. Change gently now, before it is forced on you."},
  {"XVII", "The Star", "hope, renewal, inspiration",
   "Hope returns after the storm. Heal, dream, and trust that you are guided.",
   "Your faith is dimmed. Reconnect with what inspires you, the stars still shine."},
  {"XVIII", "The Moon", "illusion, dreams, the unknown",
   "Not everything is as it seems. Walk carefully and let intuition light the path.",
   "Confusion lifts. Fears fade and the truth becomes clear."},
  {"XIX", "The Sun", "joy, success, vitality",
   "Pure joy and success. Warmth, clarity and celebration are yours today.",
   "Your sunshine is behind a cloud. Find the small joys, they are still there."},
  {"XX", "Judgement", "awakening, calling, reckoning",
   "A call to rise. Reflect on the past, forgive it, and answer your true calling.",
   "Self criticism keeps you stuck. Listen to the call instead of the doubt."},
  {"XXI", "The World", "completion, wholeness, travel",
   "A cycle completes. Celebrate how far you have come, the world is open to you.",
   "Almost there. Tie up loose ends before the next chapter begins."}
};

// ------------------------------------------------------------- geometry ----
static const int CARD_X = 4, CARD_Y = 4, CARD_W = 232, CARD_H = 312;
static const int ACX = 120, ACY = 150;   // art centre
static const uint16_t BACK_COL = 0x3008, FRONT_BG = 0x0843, PALE = 0xEF5D;
#define LINE COL_GOLD
#if __has_include("tarot_art.h")
#define FLIP_BG PALE       // real cards have cream borders
#else
#define FLIP_BG FRONT_BG
#endif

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

// ------------------------------------------------------- card faces -------
static void cardBack(int w) {
  int x = CARD_X + (CARD_W - w) / 2;
  tft.fillRect(CARD_X, CARD_Y, (CARD_W - w) / 2 + 1, CARD_H, TFT_BLACK);
  tft.fillRect(x + w - 1, CARD_Y, CARD_X + CARD_W - (x + w) + 2, CARD_H, TFT_BLACK);
  if (w < 4) return;
  tft.fillRoundRect(x, CARD_Y, w, CARD_H, 10, BACK_COL);
  tft.drawRoundRect(x, CARD_Y, w, CARD_H, 10, COL_GOLD);
  if (w > 20) tft.drawRoundRect(x + 6, CARD_Y + 6, w - 12, CARD_H - 12, 6, COL_GOLD);
  if (w == CARD_W) {
    // Diamond lattice.
    for (int k = -CARD_H; k < CARD_W; k += 24) {
      for (int t = 0; t < CARD_H - 24; t += 2) {
        int px = CARD_X + 12 + k + t, py = CARD_Y + 12 + t;
        if (px > CARD_X + 12 && px < CARD_X + CARD_W - 12 && py < CARD_Y + CARD_H - 12) tft.drawPixel(px, py, 0x6011);
        int qx = CARD_X + CARD_W - 12 - k - t;
        if (qx > CARD_X + 12 && qx < CARD_X + CARD_W - 12 && py < CARD_Y + CARD_H - 12) tft.drawPixel(qx, py, 0x6011);
      }
    }
    tft.fillCircle(120, 150, 54, BACK_COL);
    tft.drawCircle(120, 150, 54, COL_GOLD);
    tft.drawCircle(120, 150, 50, COL_GOLD);
    // Eye of the Oracle.
    tft.fillEllipse(120, 150, 34, 18, PALE);
    tft.fillCircle(120, 150, 13, COL_VIOLET);
    tft.fillCircle(120, 150, 6, TFT_BLACK);
    tft.fillCircle(116, 146, 2, TFT_WHITE);
    for (int i = 0; i < 4; i++) {
      int sx = i % 2 ? 196 : 44, sy = i < 2 ? 40 : 260;
      tft.fillCircle(sx, sy, 4, COL_GOLD);
      tft.drawLine(sx - 9, sy, sx + 9, sy, COL_GOLD);
      tft.drawLine(sx, sy - 9, sx, sy + 9, COL_GOLD);
    }
  } else {
    // Cheap squashed eye while flipping.
    int ew = w * 34 / CARD_W;
    if (ew > 1) tft.fillEllipse(120, 150, ew, 18, PALE);
  }
}

static void cardFrontBlank(int w) {
  int x = CARD_X + (CARD_W - w) / 2;
  tft.fillRect(CARD_X, CARD_Y, (CARD_W - w) / 2 + 1, CARD_H, TFT_BLACK);
  tft.fillRect(x + w - 1, CARD_Y, CARD_X + CARD_W - (x + w) + 2, CARD_H, TFT_BLACK);
  if (w < 4) return;
  tft.fillRoundRect(x, CARD_Y, w, CARD_H, 10, FLIP_BG);
  tft.drawRoundRect(x, CARD_Y, w, CARD_H, 10, COL_GOLD);
  if (w > 20) tft.drawRoundRect(x + 6, CARD_Y + 6, w - 12, CARD_H - 12, 6, COL_GOLD);
}

#if __has_include("tarot_art.h")
// Real Rider-Waite-Smith (1909) art, embedded as JPEGs.
#include "tarot_art.h"
#include <TJpg_Decoder.h>
#define HAVE_TAROT_ART 1
static int artX, artY, artW, artH;
static bool artFlip;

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

static bool drawRealCard(int idx, bool reversed) {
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
  return true;
}
#endif

static void cardFront(int idx, bool reversed) {
#ifdef HAVE_TAROT_ART
  if (drawRealCard(idx, reversed)) return;
#endif
  cardFrontBlank(CARD_W);
  const Card &c = CARDS[idx];
  text8c(c.numeral, 120, 16, COL_GOLD, 3, FRONT_BG);
  tft.drawFastHLine(30, 44, 180, COL_DIMVIO);
  flipArt = reversed;
  drawArt(idx);
  flipArt = false;
  tft.drawFastHLine(30, 246, 180, COL_DIMVIO);
  String name = c.name;
  int size = name.length() * 12 <= 210 ? 2 : 1;
  text8c(name, 120, 256, COL_GOLD, size, FRONT_BG);
  text8c(reversed ? "- reversed -" : c.keywords, 120, 280, reversed ? 0xF8A0 : PALE, 1, FRONT_BG);
  if (reversed) text8c(c.keywords, 120, 292, PALE, 1, FRONT_BG);
}

static void flip(int idx, bool reversed) {
  const int steps = 10;
  for (int s = 1; s <= steps; s++) {
    int w = (int)(CARD_W * cosf(s * (M_PI / 2) / steps));
    cardBack(max(w, 0));
    ledColor(40, 30, 0);
    delay(12);
  }
  for (int s = steps - 1; s >= 0; s--) {
    int w = (int)(CARD_W * cosf(s * (M_PI / 2) / steps));
    cardFrontBlank(max(w, 2));
    delay(12);
  }
  cardFront(idx, reversed);
  ledColor(120, 80, 0);
}

void tarotDraw(const Chart &natal, const Chart &now) {
  uint32_t seed = dailySeed() * 2654435761u ^ 0x5EED7A20u;
  seed ^= seed >> 16;
  int idx = seed % 22;
  bool reversed = ((seed >> 8) % 10) < 3;

  setPortrait();
  tft.fillScreen(TFT_BLACK);
  cardBack(CARD_W);
  flushTouch();
  uint32_t t0 = millis();
  int x, y;
  while (!pollTap(x, y)) {
    // Blinking hint on the card, pulsing LED.
    bool on = ((millis() - t0) / 500) % 2 == 0;
    text8c("tap to flip", 120, 290, on ? COL_GOLD : BACK_COL, 1, BACK_COL);
    float b = 0.5f + 0.5f * sinf(millis() / 300.0f);
    ledColor(40 * b, 0, 80 * b);
    delay(10);
  }
  flip(idx, reversed);
  flushTouch();
  waitTap(x, y);

  // The Oracle explains.
  const Card &c = CARDS[idx];
  oracleScreen();
  setMood(MOOD_MYSTIC);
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
  s += String("As a ^") + SIGN_NAMES[sunSign] + "^, " + ELEMENT_TIE[sunSign % 4];
  s += "|The card stays with you until midnight. Think of it when you need guidance.";
  speak(s);
  setMood(MOOD_NORMAL);
}
