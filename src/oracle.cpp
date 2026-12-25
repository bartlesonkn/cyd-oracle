#include "oracle.h"
#include "hw.h"
#include "speech.h"
#include "store.h"
#include "voice.h"
#include <math.h>
#include <Preferences.h>

// ---------------------------------------------------------------------------
// Pixel-art face. Drawn into a 160x70 palette framebuffer and pushed at 2x so
// every "pixel" is a chunky 2x2 block.
// ---------------------------------------------------------------------------
static const int FW = 160, FH = 70, FACE_Y = 0;
static uint8_t fb[FW * FH];

enum { P_BLACK, P_GLOW1, P_GLOW2, P_WHITE, P_IRIS, P_IRIS2, P_SHINE, P_MOUTH, P_TONGUE, P_COUNT };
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

static void fbRect(int x, int y, int w, int h, uint8_t c) {
  for (int yy = max(0, y); yy < min(FH, y + h); yy++)
    for (int xx = max(0, x); xx < min(FW, x + w); xx++) fb[yy * FW + xx] = c;
}

// ---------------------------------------------------------------------------
// Style tables
// ---------------------------------------------------------------------------
OracleStyle style;
uint16_t uiAccent = 0x881F, uiDim = 0x4010, uiHighlight = 0xFEA0, uiText = 0xFFFF;
bool keepCase = false;

struct RGB { uint8_t r, g, b; };
static const RGB IRIS_A[IRIS_COUNT] = {
  {120, 40, 220}, {230, 150, 0}, {0, 160, 80}, {40, 140, 230}, {200, 20, 40}, {130, 130, 150},
  {230, 60, 150}, {0, 170, 170}, {120, 200, 0}, {240, 100, 0}, {90, 60, 30}, {30, 30, 40}};
static const RGB IRIS_B[IRIS_COUNT] = {
  {180, 110, 255}, {255, 215, 80}, {90, 230, 140}, {140, 210, 255}, {255, 100, 110}, {210, 210, 225},
  {255, 150, 210}, {90, 240, 230}, {200, 255, 90}, {255, 180, 80}, {170, 120, 70}, {90, 90, 110}};
static const RGB GLOWS[GLOW_COUNT] = {
  {170, 30, 255}, {40, 120, 255}, {40, 230, 90}, {255, 40, 50}, {255, 180, 20}, {220, 220, 255},
  {255, 60, 170}, {0, 220, 255}, {255, 110, 0}, {0, 200, 150}, {170, 255, 0}, {0, 0, 0}};  // last = rainbow
struct Theme { uint16_t accent, dim, highlight, text; };
static const Theme THEMES[THEME_COUNT] = {
  {0x881F, 0x4010, 0xFEA0, 0xFFFF},   // midnight violet
  {0xC4A0, 0x5200, 0xFFE0, 0xFFFF},   // black and gold
  {0x0660, 0x0200, 0xAFE5, 0xFFFF},   // emerald
  {0xC000, 0x5000, 0xFD20, 0xFFFF},   // crimson
  {0x3D9F, 0x1088, 0x9FFF, 0xFFFF},   // ice
  {0x07E0, 0x0200, 0xAFE5, 0x07E0},   // green terminal
  {0xF8B2, 0x5808, 0xFFDF, 0xFFFF},   // rose
  {0xFC00, 0x6180, 0xFFE0, 0xFFFF},   // sunset
  {0x07FF, 0x0228, 0xFFFF, 0xFFFF},   // cyan
  {0xC618, 0x4208, 0xFFFF, 0xFFFF},   // mono
};

void applyTheme() {
  const Theme &t = THEMES[style.theme % THEME_COUNT];
  uiAccent = t.accent; uiDim = t.dim; uiHighlight = t.highlight; uiText = t.text;
}

void loadStyle() {
  Preferences p;
  p.begin("style", true);
  style.expression = p.getUChar("expr", style.expression) % EXPR_COUNT;
  style.eyes = p.getUChar("eyes", style.eyes) % EYES_COUNT;
  style.mouth = p.getUChar("mouth", style.mouth) % MOUTH_COUNT;
  style.iris = p.getUChar("iris", style.iris) % IRIS_COUNT;
  style.glow = p.getUChar("glow", style.glow) % GLOW_COUNT;
  style.theme = p.getUChar("theme", style.theme) % THEME_COUNT;
  style.caps = p.getUChar("caps", style.caps) % 2;
  style.speed = p.getUChar("speed", style.speed) % SPEED_COUNT;
  p.end();
  applyTheme();
}

void saveStyle() {
  Preferences p;
  p.begin("style", false);
  p.putUChar("expr", style.expression); p.putUChar("eyes", style.eyes);
  p.putUChar("mouth", style.mouth); p.putUChar("iris", style.iris);
  p.putUChar("glow", style.glow); p.putUChar("theme", style.theme);
  p.putUChar("caps", style.caps); p.putUChar("speed", style.speed);
  p.end();
}

// ---------------------------------------------------------------------------
// Eyes and mouth
// ---------------------------------------------------------------------------
// Is (u, v) inside the unit eye shape? u, v are offsets divided by the radii.
static bool shapeTest(float u, float v) {
  switch (style.eyes) {
    case EYES_PIXEL: return fabsf(u) <= 1 && fabsf(v) <= 1;
    case EYES_DIAMOND: return fabsf(u) + fabsf(v) <= 1;
    case EYES_HEART: {
      float X = u * 1.25f, Y = -v * 1.25f + 0.3f;
      float a = X * X + Y * Y - 1;
      return a * a * a - X * X * Y * Y * Y <= 0;
    }
    case EYES_STAR: {
      float r = sqrtf(u * u + v * v);
      float th = atan2f(v, u) + M_PI / 2;
      float k = (cosf(5 * th) + 1) / 2;
      return r <= 0.45f + 0.55f * k * k;
    }
    default: return u * u + v * v <= 1;
  }
}

static bool glowEyes() {
  return style.eyes == EYES_ORB || style.eyes == EYES_HEART || style.eyes == EYES_STAR ||
         style.eyes == EYES_DIAMOND;
}

static bool inEye(float x, float y, float cx, float cy, float rx, float ry) {
  return shapeTest((x - cx) / rx, (y - cy) / ry);
}

static void eyeDisc(float px, float py, float r, uint8_t c, float cx, float cy, float rx, float ry,
                    float sx = 1.0f, float sy = 1.0f) {
  int x0 = max(0, (int)floorf(px - r * sx)), x1 = min(FW - 1, (int)ceilf(px + r * sx));
  int y0 = max(0, (int)floorf(py - r * sy)), y1 = min(FH - 1, (int)ceilf(py + r * sy));
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) {
      float fx = x + 0.5f, fy = y + 0.5f;
      bool in;
      if (style.eyes == EYES_PIXEL) in = fabsf(fx - px) <= r && fabsf(fy - py) <= r;
      else { float dx = (fx - px) / (r * sx), dy = (fy - py) / (r * sy); in = dx * dx + dy * dy <= 1.0f; }
      if (in && inEye(fx, fy, cx, cy, rx, ry)) fb[y * FW + x] = c;
    }
}

static void eyeShape(float cx, float cy, float rx, float ry, uint8_t c) {
  int x0 = max(0, (int)floorf(cx - rx)), x1 = min(FW - 1, (int)ceilf(cx + rx));
  int y0 = max(0, (int)floorf(cy - ry)), y1 = min(FH - 1, (int)ceilf(cy + ry));
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++)
      if (shapeTest((x + 0.5f - cx) / rx, (y + 0.5f - cy) / ry)) fb[y * FW + x] = c;
}

static float lidAmount() {
  float lid;
  switch (style.expression) {
    case EXPR_CHEERFUL:   lid = 0.0f; break;
    case EXPR_MYSTERIOUS: lid = 0.36f; break;
    case EXPR_STERN:      lid = 0.28f; break;
    default:              lid = 0.14f; break;
  }
  if (mood == MOOD_MYSTIC) lid = min(lid + 0.2f, 0.5f);
  if (mood == MOOD_SURPRISED) lid = 0;
  return lid;
}

static void drawEye(float cx, float cy, float open, bool left) {
  float rx = 17, ry = 13;
  if (style.eyes == EYES_ALMOND) { rx = 19; ry = 9.5f; }
  if (style.eyes == EYES_ORB) { rx = 12.5f; ry = 12.5f; }
  if (style.eyes == EYES_PIXEL) { rx = 15; ry = 11; }
  if (style.eyes == EYES_ANIME) { rx = 15; ry = 17; }
  if (style.eyes == EYES_HEART || style.eyes == EYES_STAR) { rx = 15; ry = 15; }
  if (style.eyes == EYES_DIAMOND) { rx = 14; ry = 16; }
  const float glowPad = 3;
  if (style.eyes == EYES_ARC) {
    // Contented closed eyes: two glowing upturned arcs.
    float h = 6 + 3 * (1 - fminf(open, 1.0f));
    for (int x = -16; x <= 16; x++) {
      float t = x / 16.0f;
      int y = (int)(cy + 4 - h * (1 - t * t));
      fbRect((int)cx + x, y - 2, 1, 6, P_GLOW1);
      fbRect((int)cx + x, y - 1, 1, 3, P_GLOW2);
      fbRect((int)cx + x, y, 1, 2, P_IRIS2);
    }
    return;
  }
  if (open < 0.12f) {
    fbEllipse(cx, cy + 1, rx + glowPad, 3.5f, P_GLOW1);
    fbRect((int)(cx - rx), (int)cy, (int)(2 * rx), 2, glowEyes() ? P_IRIS2 : P_WHITE);
    return;
  }
  float ery = ry * open;
  eyeShape(cx, cy, rx + glowPad + 1, ery + glowPad + 1, P_GLOW1);
  eyeShape(cx, cy, rx + glowPad - 1, ery + glowPad - 1, P_GLOW2);
  float ix = cx + lookX * (rx * 0.4f), iy = cy + 1.5f + lookY * 4;
  if (glowEyes()) {
    // A glowing shape that brightens towards the gaze point.
    eyeShape(cx, cy, rx, ery, P_IRIS);
    eyeDisc(ix, iy, 8, P_IRIS2, cx, cy, rx, ery);
    eyeDisc(ix - 3, iy - 3, 2.5f, P_SHINE, cx, cy, rx, ery);
  } else if (style.eyes == EYES_ANIME) {
    // Big sparkly eyes: tall iris, two highlights.
    eyeShape(cx, cy, rx, ery, P_WHITE);
    eyeDisc(ix, iy, 10, P_IRIS, cx, cy, rx, ery, 0.85f, 1.15f);
    eyeDisc(ix, iy + 2, 7, P_IRIS2, cx, cy, rx, ery, 0.85f, 1.1f);
    eyeDisc(ix, iy, 4, P_BLACK, cx, cy, rx, ery, 0.85f, 1.2f);
    eyeDisc(ix - 4, iy - 5, 2.6f, P_SHINE, cx, cy, rx, ery);
    eyeDisc(ix + 3, iy + 4, 1.4f, P_SHINE, cx, cy, rx, ery);
  } else {
    eyeShape(cx, cy, rx, ery, P_WHITE);
    float ir = style.eyes == EYES_ALMOND ? 7 : 8;
    eyeDisc(ix, iy, ir, P_IRIS, cx, cy, rx, ery);
    eyeDisc(ix, iy, ir - 2.5f, P_IRIS2, cx, cy, rx, ery);
    if (style.eyes == EYES_CAT) eyeDisc(ix, iy, ir - 1, P_BLACK, cx, cy, rx, ery, 0.25f);  // slit
    else eyeDisc(ix, iy, 3, P_BLACK, cx, cy, rx, ery);
    eyeDisc(ix - 3, iy - 3, 1.6f, P_SHINE, cx, cy, rx, ery);
  }

  // Upper lid. Serene: level with a soft outer droop. Stern: lower at the
  // inner corner. Mysterious: heavy.
  float lid = lidAmount();
  bool shaped = style.eyes == EYES_HEART || style.eyes == EYES_STAR || style.eyes == EYES_DIAMOND;
  if (shaped) lid = mood == MOOD_MYSTIC ? 0.3f : 0;
  if (lid > 0) {
    int top = (int)(cy - ery - glowPad - 2);
    int lidY = (int)(cy - ery + 2 * ery * lid);
    for (int x = -(int)(rx + glowPad + 1); x <= (int)(rx + glowPad + 1); x++) {
      float t = x / rx;
      float outer = left ? -t : t;            // -1 inner .. 1 outer
      float slant = style.expression == EXPR_STERN ? (-outer) * 2.5f : (outer > 0 ? outer * 1.5f : 0);
      int y = lidY + (int)slant;
      fbRect((int)cx + x, top, 1, y - top, P_BLACK);
      if (fabsf(t) <= 0.95f) fbRect((int)cx + x, y, 1, 1, P_GLOW2);
    }
  }
  // Cheerful (or happy mood): lower lid pushes up into a smiling eye.
  if (!shaped && (style.expression == EXPR_CHEERFUL || mood == MOOD_HAPPY)) {
    for (int x = -(int)(rx + glowPad); x <= (int)(rx + glowPad); x++) {
      float t = x / (rx + glowPad);
      int y = (int)(cy + ery * 0.62f + ery * 0.45f * t * t);
      fbRect((int)cx + x, y + 1, 1, (int)(cy + ery + glowPad + 3) - y, P_BLACK);
      if (fabsf(t) < 0.9f) fbRect((int)cx + x, y, 1, 1, P_GLOW2);
    }
  }
}

static void drawMouth(float cx, float cy) {
  if (style.mouth == MOUTH_NONE) return;
  if (talking && mouthOpen > 0.08f) {
    float w = style.mouth == MOUTH_GRIN ? 12 : 10;
    float h = 1.5f + mouthOpen * 4.5f;
    if (style.eyes == EYES_PIXEL) {
      fbRect((int)(cx - w - 2), (int)(cy - h - 2), (int)(2 * w + 4), (int)(2 * h + 4), P_GLOW1);
      fbRect((int)(cx - w), (int)(cy - h), (int)(2 * w), (int)(2 * h), P_WHITE);
      fbRect((int)(cx - w + 2), (int)(cy - h + 1.5f), (int)(2 * w - 4), (int)(2 * h - 3), P_MOUTH);
      return;
    }
    fbEllipse(cx, cy, w + 2, h + 2, P_GLOW1);
    fbEllipse(cx, cy, w, h, P_WHITE);
    fbEllipse(cx, cy, w - 2, h - 1.5f, P_MOUTH);
    return;
  }
  if (mood == MOOD_SURPRISED) {
    fbEllipse(cx, cy, 6, 6, P_WHITE);
    fbEllipse(cx, cy, 4, 4, P_MOUTH);
    return;
  }
  if (style.mouth == MOUTH_O) {
    fbEllipse(cx, cy - 1, 6, 5, P_GLOW1);
    fbEllipse(cx, cy - 1, 4.5f, 4, P_WHITE);
    fbEllipse(cx, cy - 1, 2.8f, 2.5f, P_MOUTH);
    return;
  }
  if (style.mouth == MOUTH_TEETH) {
    fbRect((int)cx - 13, (int)cy - 6, 26, 10, P_GLOW1);
    fbRect((int)cx - 11, (int)cy - 4, 22, 6, P_WHITE);
    for (int x = -7; x <= 7; x += 7) fbRect((int)cx + x, (int)cy - 4, 1, 6, P_MOUTH);
    fbRect((int)cx - 11, (int)cy - 1, 22, 1, P_MOUTH);
    return;
  }
  if (style.mouth == MOUTH_CAT) {
    // ":3" / "w" mouth: two little bumps.
    for (int x = -10; x <= 10; x++) {
      float t = fabsf((float)x) / 5.0f;          // 0..2
      int y = (int)(cy - 4 + 3.5f * (1 - (t - 1) * (t - 1)));
      fbRect((int)cx + x, y - 1, 1, 4, P_GLOW1);
      fbRect((int)cx + x, y, 1, 2, P_WHITE);
    }
    return;
  }
  if (style.mouth == MOUTH_SMIRK) {
    for (int x = -11; x <= 11; x++) {
      float t = (x + 11) / 22.0f;                // 0 left .. 1 right
      int y = (int)(cy - 2 - (t > 0.55f ? (t - 0.55f) * 9 : 0) + 0.5f);
      fbRect((int)cx + x, y - 1, 1, 4, P_GLOW1);
      fbRect((int)cx + x, y, 1, 2, P_WHITE);
    }
    return;
  }
  float w = 11, depth = 2.0f;
  switch (style.expression) {
    case EXPR_CHEERFUL:   w = 13; depth = 4.0f; break;
    case EXPR_MYSTERIOUS: w = 10; depth = 1.0f; break;
    case EXPR_STERN:      w = 10; depth = 0.6f; break;
    default: break;
  }
  if (mood == MOOD_HAPPY) depth += 1.5f;
  if (mood == MOOD_MYSTIC) depth *= 0.5f;
  if (style.mouth == MOUTH_LINE) depth = 0;
  if (style.mouth == MOUTH_GRIN) { w += 3; depth += 2.5f; }
  for (int x = -(int)w; x <= (int)w; x++) {
    int y = (int)(cy - 3 + depth * (1.0f - (float)(x * x) / (w * w)) + 0.5f);
    if (style.mouth == MOUTH_GRIN) {
      // Open grin: lips along the top, dark inside, white curve below.
      int top = (int)(cy - 3);
      fbRect((int)cx + x, top - 1, 1, y - top + 4, P_GLOW1);
      fbRect((int)cx + x, top, 1, 1, P_WHITE);
      if (y > top + 1) fbRect((int)cx + x, top + 1, 1, y - top - 1, P_MOUTH);
      fbRect((int)cx + x, y, 1, 2, P_WHITE);
    } else {
      fbRect((int)cx + x, y - 1, 1, 4, P_GLOW1);
      fbRect((int)cx + x, y, 1, 2, P_WHITE);
    }
  }
  if (style.mouth == MOUTH_FANGS) {
    for (int sgn = -1; sgn <= 1; sgn += 2) {
      int fx = (int)(cx + sgn * w * 0.45f);
      int fy = (int)(cy - 3 + depth * (1.0f - 0.2f) + 2);
      for (int k = 0; k < 4; k++) fbRect(fx - (3 - k) / 2, fy + k, 3 - k > 0 ? 3 - k : 1, 1, P_WHITE);
    }
  }
  if (style.mouth == MOUTH_TONGUE) {
    fbEllipse(cx + 3, cy + depth + 1, 4.5f, 4, P_TONGUE);
    fbRect((int)cx + 3, (int)(cy + depth - 1), 1, 4, P_MOUTH);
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
  RGB g = GLOWS[style.glow % GLOW_COUNT];
  if (style.glow == GLOW_COUNT - 1) {
    // Rainbow: hue drifts slowly through the spectrum.
    float h = fmodf(now / 40.0f, 360.0f) / 60.0f;
    float x = 1 - fabsf(fmodf(h, 2) - 1);
    float r = 0, gg = 0, b = 0;
    if (h < 1) { r = 1; gg = x; } else if (h < 2) { r = x; gg = 1; } else if (h < 3) { gg = 1; b = x; }
    else if (h < 4) { gg = x; b = 1; } else if (h < 5) { r = x; b = 1; } else { r = 1; b = x; }
    g = {(uint8_t)(255 * r), (uint8_t)(255 * gg), (uint8_t)(255 * b)};
  }
  float k1 = 0.25f + 0.2f * breath, k2 = 0.65f + 0.3f * breath;
  pal[P_BLACK] = 0x0000;
  pal[P_GLOW1] = rgb(g.r * k1, g.g * k1, g.b * k1);
  pal[P_GLOW2] = rgb(g.r * k2, g.g * k2, g.b * k2);
  pal[P_WHITE] = rgb(235, 228, 250);
  const RGB &a = IRIS_A[style.iris % IRIS_COUNT], &b = IRIS_B[style.iris % IRIS_COUNT];
  pal[P_IRIS]  = rgb(a.r, a.g, a.b);
  pal[P_IRIS2] = rgb(b.r, b.g, b.b);
  pal[P_SHINE] = rgb(255, 255, 255);
  pal[P_MOUTH] = rgb(g.r / 5, g.g / 8, g.b / 6);
  pal[P_TONGUE] = rgb(240, 90, 130);
  float l = talking ? 0.25f + 0.55f * mouthOpen : 0.04f + 0.12f * breath;
  ledColor(g.r * l, g.g * l, g.b * l);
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

  // While he speaks aloud the mouth follows the loudness of the recording.
  if (voiceBusy()) {
    float want = constrain(voiceLevel() * 1.7f, 0.0f, 1.0f);
    mouthOpen += (want - mouthOpen) * 0.7f;
    talking = true;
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
  String u = s; if (style.caps && !keepCase) u.toUpperCase();
  tft.drawString(u, x, y);
}

void text8c(const String &s, int cx, int y, uint16_t fg, int size, uint16_t bg) {
  tft.setTextFont(1);
  tft.setTextSize(size);
  tft.setTextColor(fg, bg);
  tft.setTextDatum(TC_DATUM);
  String u = s; if (style.caps && !keepCase) u.toUpperCase();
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
  if (!pressed && label[0]) navStop(x, y, w, h, border, label);
}

static void dialogBox() {
  navReset();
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

// Speaks along with the typing: starts each sentence's recording when its first letter
// appears and spreads the letters over its length.
class Narrator {
  const String &text;
  std::vector<Sentence> sentences;
  size_t next = 0;           // sentence to say next
  int seen = 0;              // visible characters typed so far
  int endsAt = 0;            // where the sentence being said ends
  uint32_t startAt = 0, lengthMs = 0;
  int startSeen = 0;
 public:
  bool spoke = false;        // something was said since the last clear
  explicit Narrator(const String &t) : text(t) { if (voiceOn()) splitSentences(t, sentences); }

  // A new sentence is due, so what came before should be finished first.
  bool due() const { return next < sentences.size() && seen >= sentences[next].at; }
  void say() {
    const Sentence &s = sentences[next++];
    lengthMs = voiceSay(text.substring(s.from, s.to), profile.name);
    startAt = millis(); startSeen = seen; endsAt = s.at + s.len;
    if (lengthMs) spoke = true;
  }
  void typed() { seen++; }
  bool midSentence() const { return lengthMs && seen < endsAt; }
  // When the letter just typed should be followed by the next one; 0 if nothing is being said.
  uint32_t nextAt() const {
    if (!lengthMs || seen > endsAt) return 0;
    return startAt + (uint64_t)lengthMs * 9 / 10 * (seen - startSeen) / max(1, endsAt - startSeen);
  }
};

void speak(const String &text) {
  static String lines[160];
  int n = wrapText(text, lines, 160);
  Narrator voice(text);
  flushTouch();
  bool skipAll = false;
  int i = 0;
  while (i < n && !skipAll) {
    dialogBox();
    // Gather a page.
    int row = 0;
    bool gold = false;
    bool fast = false;
    voice.spoke = voice.midSentence();
    tft.setTextFont(1);
    tft.setTextSize(2);
    auto wait = [&]() {
      faceTick();
      int tx, ty; uint32_t hold;
      if (pollTap(tx, ty, &hold)) { fast = true; if (hold > 700) skipAll = true; }
    };
    while (i < n && row < LINES_PER_PAGE) {
      if (lines[i] == "\f") { i++; if (row > 0) break; else continue; }
      String ln = lines[i++];
      if (style.caps) ln.toUpperCase();
      int col = 0;
      for (unsigned k = 0; k < ln.length(); k++) {
        char c = ln[k];
        if (c == '^') { gold = !gold; continue; }
        if (speechVisible(c) && voice.due()) {
          while (voiceBusy() && !fast) wait();
          if (!skipAll) voice.say();
        }
        tft.setTextFont(1);
        tft.setTextSize(2);
        tft.setTextColor(gold ? COL_GOLD : COL_TEXT, TFT_BLACK);
        tft.setCursor(TEXT_X + col * 12, TEXT_Y + row * LINE_H);
        tft.print(c);
        col++;
        if (speechVisible(c)) voice.typed();
        if (!fast) {
          uint32_t until = voice.nextAt();
          if (!until) {
            talking = true;
            bool vowel = strchr("AEIOUYaeiouy", c) != nullptr;
            if (c == ' ' || c == '.' || c == ',') mouthOpen = 0.05f;
            else mouthOpen = vowel ? 0.6f + random(40) / 100.0f : 0.2f + random(30) / 100.0f;
            static const uint8_t CHAR_MS[SPEED_COUNT] = {50, 28, 12};
            until = millis() + (c == '.' || c == ',' ? 120 : CHAR_MS[style.speed % SPEED_COUNT]);
          }
          while ((int32_t)(until - millis()) > 0 && !fast) wait();
        }
      }
      row++;
    }
    talking = false; mouthOpen = 0;
    if (skipAll) break;
    bool last = i >= n;
    // A sentence that runs on to the next page takes the page with it.
    if (!last && !fast && voice.midSentence()) continue;
    // Wait for a tap. When he reads aloud, the pages turn by themselves, except the last
    // one and any page that was tapped to show at once.
    int tx, ty; uint32_t hold = 0, t0 = millis(), quietAt = t0;
    while (true) {
      if (voiceBusy()) quietAt = millis();
      else { talking = false; mouthOpen = 0; }
      drawMore(((millis() - t0) / 400) % 2 == 0);
      if (idleUntilTap(tx, ty, &hold)) break;
      if (!last && !fast && voice.spoke && millis() - quietAt > 600) break;
    }
    voiceStop();
    if (hold > 700) skipAll = true;
  }
  voiceStop();
  talking = false; mouthOpen = 0;
  dialogBox();
}

int ask(const String &prompt, const char *const *options, int n, bool aloud) {
  String lines[4];
  int nl = wrapText(prompt, lines, n > 4 ? 1 : 2);
  dialogBox();
  flushTouch();
  if (aloud) voiceSayAll(prompt, profile.name);
  tft.setTextFont(1); tft.setTextSize(2);
  bool gold = false;
  for (int r = 0; r < nl; r++) {
    String ln = lines[r]; if (style.caps) ln.toUpperCase();
    int col = 0;
    for (unsigned k = 0; k < ln.length(); k++) {
      char c = ln[k];
      if (c == '^') { gold = !gold; continue; }
      tft.setTextColor(gold ? COL_GOLD : COL_TEXT, TFT_BLACK);
      tft.setCursor(TEXT_X + col * 12, TEXT_Y + r * LINE_H);
      tft.print(c);
      col++;
      talking = true;
      if (!voiceBusy()) mouthOpen = strchr("AEIOUYaeiouy", c) ? 0.8f : (c == ' ' ? 0.05f : 0.3f);
      uint32_t until = millis() + 22;
      while (millis() < until) faceTick();
    }
  }
  talking = false; mouthOpen = 0;
  // Up to 4 buttons in one row; 5-6 buttons in two rows of 3.
  const int gap = 6;
  int perRow = n <= 4 ? n : 3;
  int rows = (n + perRow - 1) / perRow;
  const int bh = rows == 1 ? 36 : 28;
  const int by0 = rows == 1 ? BOX_Y + 50 : BOX_Y + 28;
  int bw = (308 - gap * (perRow - 1)) / perRow;
  auto bx = [&](int k) { return 6 + (k % perRow) * (bw + gap); };
  auto byk = [&](int k) { return by0 + (k / perRow) * (bh + 4); };
  for (int k = 0; k < n; k++) button8(bx(k), byk(k), bw, bh, options[k]);
  while (true) {
    int x, y;
    if (!voiceBusy()) { talking = false; mouthOpen = 0; }
    if (idleUntilTap(x, y)) {
      for (int k = 0; k < n; k++) {
        if (x >= bx(k) && x < bx(k) + bw && y >= byk(k) - 2 && y < byk(k) + bh + 2) {
          button8(bx(k), byk(k), bw, bh, options[k], true);
          voiceStop();
          talking = false; mouthOpen = 0;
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
  const int y0 = 32, rh = n <= 6 ? 34 : 29;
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
static bool keyboardImpl(const String &prompt, String &value, int maxLen, const char *skipLabel);

bool keyboardInput(const String &prompt, String &value, int maxLen, const char *skipLabel) {
  bool ok = keyboardImpl(prompt, value, maxLen, skipLabel);
  keepCase = false;
  return ok;
}

static bool keyboardImpl(const String &prompt, String &value, int maxLen, const char *skipLabel) {
  static const char *rowsLower[3] = {"qwertyuiop", "asdfghjkl'", "zxcvbnm.-_"};
  static const char *rowsUpper[3] = {"QWERTYUIOP", "ASDFGHJKL\"", "ZXCVBNM,!?"};
  static const char *rowsSym[3]   = {"1234567890", "@#$%&*()+=", "/\\:;<>[]~^"};
  int page = 0;  // 0 lower, 1 upper, 2 symbols
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  keepCase = false;
  promptHeader(prompt, "");
  keepCase = true;   // keys and typed text show real upper/lower case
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

// ---------------------------------------------------------------------------
// Customisation screen
// ---------------------------------------------------------------------------
static const char *const CAT_NAMES[] = {"Expression", "Eyes", "Mouth", "Eye colour",
                                        "Glow", "UI theme", "Text", "Text speed"};
static const int CAT_COUNT = 8;
static const char *const EXPR_NAMES[EXPR_COUNT] = {"Serene", "Cheerful", "Mysterious", "Stern"};
static const char *const EYE_NAMES[EYES_COUNT] = {"Round", "Almond", "Cat", "Glowing orbs", "Pixel",
                                                  "Anime", "Hearts", "Stars", "Diamonds", "Happy arcs"};
static const char *const MOUTH_NAMES[MOUTH_COUNT] = {"Smile", "Straight", "Grin", "No mouth", "Smirk",
                                                      "Cat :3", "Fangs", "Tongue", "Little o", "Teeth"};
static const char *const IRIS_NAMES[IRIS_COUNT] = {"Violet", "Gold", "Emerald", "Ice blue", "Crimson", "Silver",
                                                    "Pink", "Teal", "Lime", "Orange", "Brown", "Shadow"};
static const char *const GLOW_NAMES[GLOW_COUNT] = {"Purple", "Blue", "Green", "Red", "Gold", "White",
                                                    "Pink", "Cyan", "Orange", "Teal", "Lime", "Rainbow"};
static const char *const THEME_NAMES[THEME_COUNT] = {"Midnight", "Black+gold", "Emerald", "Crimson", "Ice",
                                                      "Terminal", "Rose", "Sunset", "Cyan", "Mono"};
static const char *const CAPS_NAMES[2] = {"Mixed case", "ALL CAPS"};
static const char *const SPEED_NAMES[SPEED_COUNT] = {"Slow", "Normal", "Fast"};

static uint8_t *catField(int c, int &count, const char *const *&names) {
  switch (c) {
    case 0: count = EXPR_COUNT;  names = EXPR_NAMES;  return &style.expression;
    case 1: count = EYES_COUNT;  names = EYE_NAMES;   return &style.eyes;
    case 2: count = MOUTH_COUNT; names = MOUTH_NAMES; return &style.mouth;
    case 3: count = IRIS_COUNT;  names = IRIS_NAMES;  return &style.iris;
    case 4: count = GLOW_COUNT;  names = GLOW_NAMES;  return &style.glow;
    case 5: count = THEME_COUNT; names = THEME_NAMES; return &style.theme;
    case 6: count = 2;           names = CAPS_NAMES;  return &style.caps;
    default: count = SPEED_COUNT; names = SPEED_NAMES; return &style.speed;
  }
}

static void drawStyleControls(int cat) {
  dialogBox();
  int count; const char *const *names;
  uint8_t *f = catField(cat, count, names);
  const int r1 = BOX_Y + 6, r2 = BOX_Y + 36, r3 = BOX_Y + 66, h = 26;
  button8(8, r1, 40, h, "<");
  button8(272, r1, 40, h, ">");
  text8c(CAT_NAMES[cat], 160, r1 + 5, COL_GOLD, 2);
  button8(8, r2, 40, h, "-");
  button8(272, r2, 40, h, "+");
  keepCase = true;   // show names as written (e.g. "ALL CAPS" vs "Mixed case")
  text8c(names[*f % count], 160, r2 + 5, COL_TEXT, 2);
  keepCase = false;
  button8(8, r3, 148, h, "HEAR ME");
  button8(164, r3, 148, h, "DONE", false, COL_GOLD);
}

void styleScreen() {
  oracleScreen();
  setMood(MOOD_HAPPY);
  speak("I present myself however you prefer. Change my eyes, my smile and my colours, then tap DONE.");
  setMood(MOOD_NORMAL);
  int cat = 0;
  drawStyleControls(cat);
  flushTouch();
  const int r1 = BOX_Y + 6, r2 = BOX_Y + 36, r3 = BOX_Y + 66, h = 26;
  while (true) {
    int x, y;
    if (!pollTap(x, y)) { faceTick(); continue; }
    int count; const char *const *names;
    uint8_t *f = catField(cat, count, names);
    if (y >= r1 && y < r1 + h + 2) {
      if (x < 80) cat = (cat + CAT_COUNT - 1) % CAT_COUNT;
      else if (x > 240) cat = (cat + 1) % CAT_COUNT;
      else continue;
    } else if (y >= r2 && y < r2 + h + 2) {
      if (x < 80) *f = (*f + count - 1) % count;
      else if (x > 240 || (x >= 80 && x <= 240)) *f = (*f + 1) % count;
      if (cat == 5) applyTheme();
    } else if (y >= r3) {
      if (x < 160) {
        speak("Is this how you see me? Tap DONE when I look right.");
      } else {
        saveStyle();
        oracleScreen();
        setMood(MOOD_HAPPY);
        speak("So be it. This is how I will appear to you.");
        setMood(MOOD_NORMAL);
        return;
      }
    } else continue;
    // Redraw (a theme change recolours the whole screen).
    if (cat == 5) { tft.fillRect(0, BOX_Y, 320, BOX_H, TFT_BLACK); }
    drawStyleControls(cat);
  }
}

// ---------------------------------------------------------------------------
// Voice screen
// ---------------------------------------------------------------------------
void voiceScreen() {
  if (voiceState() != VOICE_READY) voiceBegin();    // the card may have been put in since
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  text8c("VOICE", 160, 8, COL_GOLD, 2);
  static const char *const PROBLEM[] = {"", "No SD card found", "No oracle.vox on the SD card",
                                        "oracle.vox is damaged: copy it again", "No memory for sound"};
  VoiceState st = voiceState();
  keepCase = true;
  if (st == VOICE_READY) text8c(voiceName(), 160, 36, COL_DIMTEXT, 1);
  else {
    text8c(PROBLEM[st], 160, 60, COL_TEXT, strlen(PROBLEM[st]) > 25 ? 1 : 2);
    text8c("Copy oracle.vox to a FAT32 card and put it in the slot.", 160, 90, COL_DIMTEXT, 1);
  }
  keepCase = false;
  const int y1 = 56, y2 = 110, y3 = 164, h = 42;
  auto draw = [&]() {
    if (st == VOICE_READY) {
      button8(10, y1, 300, h, voiceEnabled() ? "SPEAKS ALOUD: ON" : "SPEAKS ALOUD: OFF");
      button8(10, y2, 60, h, "-");
      button8(250, y2, 60, h, "+");
      for (int i = 0; i < VOICE_VOLUME_MAX; i++)
        tft.fillRect(82 + i * 16, y2 + 4, 12, h - 8, i < voiceVolume() ? COL_VIOLET : 0x2104);
      button8(10, y3, 145, h, "HEAR ME");
    } else button8(10, y3, 145, h, "TRY AGAIN");
    button8(165, y3, 145, h, "DONE", false, COL_GOLD);
  };
  draw();
  flushTouch();
  while (true) {
    int x, y;
    if (!pollTap(x, y)) { delay(5); continue; }
    if (y >= y3) {
      if (x >= 160) break;
      if (st != VOICE_READY) { voiceScreen(); return; }
      voiceStop();
      voiceEnable(true);
      draw();
      voiceSayAll("Is this how you hear me?", "");
      continue;
    }
    if (st != VOICE_READY || y < y1) continue;
    if (y < y2) voiceEnable(!voiceEnabled());
    else if (x < 80 || x > 240) {
      voiceSetVolume(voiceVolume() + (x < 80 ? -1 : 1));
      if (!voiceBusy()) voiceSayAll("Is this how you hear me?", "");
    }
    draw();
  }
  voiceStop();
  voiceSaveSettings();
}
