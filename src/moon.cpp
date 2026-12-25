#include "moon.h"
#include "hw.h"
#include "oracle.h"
#include "store.h"
#include <math.h>
#if __has_include("moon_photo.h")
#include "moon_photo.h"
#define HAVE_MOON_PHOTO 1
#endif

#ifndef HAVE_MOON_PHOTO
struct Mare { float x, y, r, dark; };
// Rough positions of the major maria and two bright craters (x right, y down,
// unit radius, as seen from the northern hemisphere).
static const Mare MARIA[] = {
  {-0.35f, -0.38f, 0.26f, 0.42f}, {0.14f, -0.36f, 0.15f, 0.40f}, {0.30f, -0.08f, 0.18f, 0.42f},
  {0.66f, -0.30f, 0.10f, 0.40f},  {0.50f, 0.16f, 0.14f, 0.38f},  {0.30f, 0.32f, 0.09f, 0.35f},
  {-0.62f, -0.02f, 0.33f, 0.36f}, {-0.20f, 0.36f, 0.14f, 0.32f}, {-0.50f, 0.42f, 0.09f, 0.35f},
  {-0.05f, 0.05f, 0.08f, 0.25f},
};
static const int NMARIA = sizeof(MARIA) / sizeof(MARIA[0]);

// Brightness 0..1 of the lunar surface at (x, y) on the unit disc.
static float albedo(float x, float y) {
  float a = 0.92f;
  for (int i = 0; i < NMARIA; i++) {
    float dx = x - MARIA[i].x, dy = y - MARIA[i].y;
    float d2 = (dx * dx + dy * dy) / (MARIA[i].r * MARIA[i].r);
    if (d2 < 1.0f) a -= MARIA[i].dark * (1.0f - d2 * d2);
  }
  // Tycho and Copernicus: bright craters.
  float t = (x + 0.15f) * (x + 0.15f) + (y - 0.74f) * (y - 0.74f);
  if (t < 0.003f) a = 1.0f;
  float c = (x + 0.36f) * (x + 0.36f) + (y - 0.06f) * (y - 0.06f);
  if (c < 0.002f) a = 1.0f;
  // Fine speckle so it does not look flat.
  uint32_t h = (uint32_t)((x + 2) * 977) * 2654435761u ^ (uint32_t)((y + 2) * 1361) * 40503u;
  a += ((h >> 13) % 7 - 3) * 0.012f;
  return constrain(a, 0.15f, 1.0f);
}
#endif

static uint16_t moonPixel(float x, float y, double elong) {
  float r2 = x * x + y * y;
  if (r2 > 1.0f) return TFT_BLACK;
  float z = sqrtf(1.0f - r2);
  // Sun direction: from behind the Moon at new, from behind us at full.
  float e = elong * M_PI / 180.0f;
  float sx = sinf(e), sz = -cosf(e);
  float lit = x * sx + z * sz;
#ifdef HAVE_MOON_PHOTO
  // Real NASA LRO photo of the nearside (taken at full Moon, so already lit
  // face-on); we only darken it past the terminator for today's phase.
  int px = (int)((x + 1) * 0.5f * (MOON_PHOTO_SIZE - 1) + 0.5f);
  int py = (int)((y + 1) * 0.5f * (MOON_PHOTO_SIZE - 1) + 0.5f);
  float a = pgm_read_byte(&MOON_PHOTO[py * MOON_PHOTO_SIZE + px]) / 255.0f;
  if (lit <= 0) {
    uint8_t v = (uint8_t)(10 + 26 * a);
    return ((v >> 3) << 11) | ((v >> 2) << 5) | ((v + 12) >> 3);
  }
  float shade = fminf(1.0f, lit * 4.0f);
  shade = shade * shade * (3 - 2 * shade);
  float f = 0.14f + 0.86f * shade;
  uint8_t v = (uint8_t)fminf(255, 255 * a * f * 1.08f);
  uint8_t r = v, g = (uint8_t)(v * 0.98f), b = (uint8_t)fminf(255, v * 0.92f + 8);
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
#else
  float a = albedo(x, y);
  if (lit <= 0) {
    // Earthshine on the dark side.
    uint8_t v = (uint8_t)(18 * a);
    return ((v >> 3) << 11) | ((v >> 2) << 5) | ((v + 10) >> 3);
  }
  float shade = fminf(1.0f, lit * 3.0f) * (0.75f + 0.25f * z);
  uint8_t v = (uint8_t)(255 * a * shade);
  uint8_t r = v, g = v, b = (uint8_t)fminf(255, v * 0.92f + 12);
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
#endif
}

void drawMoonIcon(int cx, int cy, int r, double elong) {
  for (int y = -r; y <= r; y++)
    for (int x = -r; x <= r; x++) {
      float fx = (float)x / r, fy = (float)y / r;
      if (fx * fx + fy * fy <= 1.0f) tft.drawPixel(cx + x, cy + y, moonPixel(fx, fy, elong));
    }
}

static const char *const PHASE_NAMES[8] = {"New Moon", "Waxing Crescent", "First Quarter", "Waxing Gibbous",
                                           "Full Moon", "Waning Gibbous", "Last Quarter", "Waning Crescent"};
static const char *const PHASE_TEXT[8] = {
  "A New Moon: the sky is dark and the slate is clean. Plant a wish and tell no one.",
  "A Waxing Crescent: a small light growing. Take the first small step toward your intention.",
  "The First Quarter: half lit and pushing forward. Expect a challenge and meet it with action.",
  "A Waxing Gibbous: almost full. Refine, adjust and be patient, it is nearly ripe.",
  "The Full Moon: everything is revealed. Feelings peak, truths surface, celebrate what has grown.",
  "A Waning Gibbous: the light begins to share itself. Give thanks and pass on what you learned.",
  "The Last Quarter: time to release. Let go of what no longer serves you.",
  "A Waning Crescent: the quiet before renewal. Rest, dream and forgive."
};

static int phaseIndex(double e) { return ((int)((e + 22.5) / 45.0)) % 8; }

static String moonText(int phase, int percent, int sign) {
  return String(PHASE_TEXT[phase]) + " The Moon is " + String(percent) + " percent lit, in ^" + SIGN_NAMES[sign] + "^.";
}

void showMoon(const Chart &now) {
  double e = moonElongation(now);
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  // Large Moon, 200x200 at full resolution.
  static uint16_t line[200];
  const int R = 100, X0 = 20, Y0 = 20;
  tft.startWrite();
  tft.setAddrWindow(X0, Y0, 200, 200);
  for (int y = 0; y < 2 * R; y++) {
    for (int x = 0; x < 2 * R; x++) line[x] = moonPixel((x + 0.5f - R) / R, (y + 0.5f - R) / R, e);
    tft.pushPixels(line, 200);
  }
  tft.endWrite();
  // A few background stars.
  uint32_t lcg = 7;
  for (int i = 0; i < 40; i++) {
    lcg = lcg * 1664525u + 1013904223u; int x = (lcg >> 8) % 236;
    lcg = lcg * 1664525u + 1013904223u; int y = (lcg >> 8) % 240;
    int dx = x - 120, dy = y - 120;
    if (dx * dx + dy * dy > 104 * 104) tft.drawPixel(x, y, (lcg >> 20) & 1 ? 0x8410 : 0xC618);
  }

  int idx = phaseIndex(e);
  double illum = moonIllumination(now) * 100.0;
  double age = e / 360.0 * 29.53;
  double toFull = norm360(180.0 - e) / 12.19, toNew = norm360(360.0 - e) / 12.19;
  String name = PHASE_NAMES[idx];
  int sp = name.indexOf(' ');
  String w1 = name.substring(0, sp), w2 = name.substring(sp + 1);
  text8(w1, 244, 14, COL_GOLD, w1.length() <= 6 ? 2 : 1);
  text8(w2, 244, 34, COL_GOLD, w2.length() <= 6 ? 2 : 1);
  text8(String((int)lround(illum)) + "% lit", 244, 64, COL_TEXT, 1);
  text8("Age " + String(age, 1) + " days", 244, 78, COL_TEXT, 1);
  text8("Full in " + String((int)lround(toFull)) + "d", 244, 96, COL_DIMTEXT, 1);
  text8("New in " + String((int)lround(toNew)) + "d", 244, 110, COL_DIMTEXT, 1);
  text8("Moon in", 244, 128, COL_DIMTEXT, 1);
  text8(SIGN_NAMES[signOf(now.body[MOON].lon)], 244, 142, COL_TEXT, 1);
  button8(242, 170, 76, 30, "MEANING", false, COL_GOLD);
  button8(242, 206, 76, 30, "BACK", false, COL_DIMVIO);
  flushTouch();
  while (true) {
    int x, y;
    if (!pollTap(x, y)) { delay(5); continue; }
    if (x >= 240 && y >= 200) return;
    if (x >= 240 && y >= 165) {
      oracleScreen();
      setMood(MOOD_MYSTIC);
      speak(moonText(idx, (int)lround(illum), signOf(now.body[MOON].lon)));
      setMood(MOOD_NORMAL);
      showMoon(now);
      return;
    }
  }
}
