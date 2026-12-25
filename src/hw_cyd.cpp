// Display, touch and RGB LED for the ESP32-2432S028 "Cheap Yellow Display".
#include "hw.h"
#ifndef BOARD_SUPERMINI_S3
#include "config.h"
#include <Preferences.h>
#ifdef ESP32
#include "xpt2046_soft.h"
#else
#include <XPT2046_Touchscreen.h>   // the simulator's stand-in
#endif

TFT_eSPI tft;
#ifdef ESP32
static SoftTouch ts(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS, TOUCH_IRQ);
#endif

// Touch calibration: raw ADC values at landscape screen x=0 / x=319 and
// y=0 / y=239. "swap" means the panel's raw X axis runs along screen Y
// (it differs between CYD revisions). SETUP > CALIBRATE TOUCH, or holding
// the screen while powering on, re-runs the calibration.
static int16_t calX0 = 200, calX1 = 3750, calY0 = 240, calY1 = 3800;
static bool calSwap = false;
static bool calibrated = false;
static bool portrait = false;

static void loadCal() {
  Preferences p;
  p.begin("touch2", true);   // new key: older single-axis calibrations are redone
  calibrated = p.getBool("ok", false);
  if (calibrated) {
    calX0 = p.getShort("x0", calX0); calX1 = p.getShort("x1", calX1);
    calY0 = p.getShort("y0", calY0); calY1 = p.getShort("y1", calY1);
    calSwap = p.getBool("swap", false);
  }
  p.end();
}

void hwBegin() {
  pinMode(LED_R, OUTPUT); pinMode(LED_G, OUTPUT); pinMode(LED_B, OUTPUT);
  ledcSetup(0, 5000, 8); ledcAttachPin(LED_R, 0);
  ledcSetup(1, 5000, 8); ledcAttachPin(LED_G, 1);
  ledcSetup(2, 5000, 8); ledcAttachPin(LED_B, 2);
  ledColor(0, 0, 0);

  tft.init();
  setLandscape();
  tft.fillScreen(TFT_BLACK);

#ifdef ESP32
  ts.begin();
#endif
  loadCal();
}

void setLandscape() { tft.setRotation(ROT_LANDSCAPE); portrait = false; }
void setPortrait()  { tft.setRotation(ROT_PORTRAIT);  portrait = true; }
bool isPortrait() { return portrait; }
bool touchCalibrated() { return calibrated; }

static bool rawTouch(int &rx, int &ry) {
#ifdef ESP32
  int z;
  return ts.read(rx, ry, z);
#else
  if (!simTouched()) return false;
  TS_Point p = simPoint();
  rx = p.x; ry = p.y;
  return true;
#endif
}

static void mapRaw(int rx, int ry, int &lx, int &ly) {
  int u = calSwap ? ry : rx, v = calSwap ? rx : ry;
  lx = constrain((int)map(u, calX0, calX1, 0, 319), 0, 319);
  ly = constrain((int)map(v, calY0, calY1, 0, 239), 0, 239);
}

bool touchDown(int &x, int &y) {
  int rx, ry;
  if (!rawTouch(rx, ry)) return false;
  int lx, ly;
  mapRaw(rx, ry, lx, ly);
  if (!portrait) { x = lx; y = ly; return true; }
  // Convert landscape coordinates to the portrait frame (rotation is 90 deg).
#if (ROT_LANDSCAPE - ROT_PORTRAIT + 4) % 4 == 1
  x = 239 - ly; y = lx;
#else
  x = ly; y = 319 - lx;
#endif
  return true;
}

static bool wasDown = false;
static int downX, downY;
static uint32_t downAt, upAt;

bool pollTap(int &x, int &y, uint32_t *holdMs) {
  int tx, ty;
  bool down = touchDown(tx, ty);
  uint32_t now = millis();
  static uint8_t downCount = 0;
  if (down) {
    // Require two consecutive readings so a single noisy sample is not a tap.
    if (!wasDown && downCount < 2) { downCount++; return false; }
    if (!wasDown && now - upAt > 60) {
      wasDown = true; downX = tx; downY = ty; downAt = now;
    }
    upAt = now;
    return false;
  }
  if (!wasDown) downCount = 0;
  // Treat 60 ms without contact as a release (resistive panels flicker).
  if (wasDown && now - upAt > 60) {
    wasDown = false;
    x = downX; y = downY;
    if (holdMs) *holdMs = upAt - downAt;
    return true;
  }
  return false;
}

void waitTap(int &x, int &y) {
  while (!pollTap(x, y)) delay(5);
}

void flushTouch() {
  int x, y;
  uint32_t t = millis();
  while (millis() - t < 150) { if (touchDown(x, y)) t = millis(); delay(5); }
  wasDown = false;
}

static void crosshair(int x, int y, uint16_t c) {
  tft.drawFastHLine(x - 10, y, 21, c);
  tft.drawFastVLine(x, y - 10, 21, c);
  tft.drawCircle(x, y, 5, c);
}

static void sampleRaw(int &rx, int &ry) {
  // Wait for a firm press, let it settle, average the samples, wait for release.
  int a, b;
  while (!rawTouch(a, b)) delay(10);
  delay(60);
  long sx = 0, sy = 0; int n = 0;
  uint32_t t0 = millis();
  while (n < 16 && millis() - t0 < 2000) {
    if (rawTouch(a, b)) { sx += a; sy += b; n++; }
    delay(10);
  }
  if (n == 0) { rx = ry = 0; return; }
  rx = sx / n; ry = sy / n;
  uint32_t t = millis();
  while (millis() - t < 400) { if (rawTouch(a, b)) t = millis(); delay(10); }
}

static void calMessage(const char *l1, const char *l2) {
  tft.fillRect(40, 90, 240, 60, TFT_BLACK);
  tft.setTextFont(1); tft.setTextSize(2);
  tft.setTextColor(0xFEA0, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(l1, 160, 105);
  tft.setTextSize(1);
  tft.setTextColor(0x8410, TFT_BLACK);
  tft.drawString(l2, 160, 132);
  tft.setTextDatum(TL_DATUM);
}

bool touchHeldAtBoot() {
  int a, b, hits = 0;
  for (int i = 0; i < 10; i++) { if (rawTouch(a, b)) hits++; delay(10); }
  if (hits < 8) return false;
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  calMessage("RELEASE TO CALIBRATE", "");
  uint32_t t = millis();
  while (millis() - t < 400) { if (rawTouch(a, b)) t = millis(); delay(10); }
  return true;
}

void runTouchCalibration() {
  setLandscape();
  while (true) {
    tft.fillScreen(TFT_BLACK);
    calMessage("TOUCH EACH CROSS", "Use a fingernail or stylus. Hold until it moves.");
    // Three corners: top-left, top-right, bottom-left.
    const int px[3] = {20, 299, 20}, py[3] = {20, 20, 219};
    int rx[3], ry[3];
    for (int i = 0; i < 3; i++) {
      crosshair(px[i], py[i], TFT_WHITE);
      sampleRaw(rx[i], ry[i]);
      crosshair(px[i], py[i], TFT_BLACK);
    }
    // Which raw axis follows screen X?
    calSwap = abs(ry[1] - ry[0]) > abs(rx[1] - rx[0]);
    int uA = calSwap ? ry[0] : rx[0], uB = calSwap ? ry[1] : rx[1];
    int vA = calSwap ? rx[0] : ry[0], vC = calSwap ? rx[2] : ry[2];
    float kx = (float)(uB - uA) / (px[1] - px[0]);
    float ky = (float)(vC - vA) / (py[2] - py[0]);
    bool sane = fabsf(kx) > 3 && fabsf(ky) > 3;   // ~10x range over the screen
    if (sane) {
      calX0 = uA - kx * px[0]; calX1 = uA + kx * (319 - px[0]);
      calY0 = vA - ky * py[0]; calY1 = vA + ky * (239 - py[0]);
      // Verify with a tap in the middle.
      tft.fillScreen(TFT_BLACK);
      calMessage("NOW TOUCH THE CENTRE", "");
      crosshair(160, 170, TFT_WHITE);
      int r1, r2, lx, ly;
      sampleRaw(r1, r2);
      mapRaw(r1, r2, lx, ly);
      if (abs(lx - 160) <= 30 && abs(ly - 170) <= 30) break;
    }
    tft.fillScreen(TFT_BLACK);
    calMessage("LET'S TRY THAT AGAIN", "");
    delay(1200);
  }
  calibrated = true;
  Preferences p;
  p.begin("touch2", false);
  p.putBool("ok", true);
  p.putBool("swap", calSwap);
  p.putShort("x0", calX0); p.putShort("x1", calX1);
  p.putShort("y0", calY0); p.putShort("y1", calY1);
  p.end();
  tft.fillScreen(TFT_BLACK);
  calMessage("TOUCH CALIBRATED", "Hold the screen while powering on to redo this.");
  delay(1500);
  tft.fillScreen(TFT_BLACK);
}

void ledColor(uint8_t r, uint8_t g, uint8_t b) {
  ledcWrite(0, 255 - r);
  ledcWrite(1, 255 - g);
  ledcWrite(2, 255 - b);
}

// Touch boards tap the buttons directly: no knob focus needed.
void navReset() {}
void navStop(int, int, int, int, uint16_t, const char *) {}
bool displayInverted() { return true; }
void toggleInvert() {}
#endif  // !BOARD_SUPERMINI_S3
