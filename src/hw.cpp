#include "hw.h"
#include "config.h"
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>

TFT_eSPI tft;
static SPIClass touchSpi(VSPI);
static XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);

// Raw ADC values that correspond to landscape screen (0,0) and (319,239).
// Defaults suit most CYD boards; SETUP > TOUCH CALIBRATE refines them.
static int16_t calX0 = 200, calX1 = 3750, calY0 = 240, calY1 = 3800;
static bool calibrated = false;
static bool portrait = false;

static void loadCal() {
  Preferences p;
  p.begin("touch", true);
  calibrated = p.getBool("ok", false);
  if (calibrated) {
    calX0 = p.getShort("x0", calX0); calX1 = p.getShort("x1", calX1);
    calY0 = p.getShort("y0", calY0); calY1 = p.getShort("y1", calY1);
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
  tft.cp437(true);
  setLandscape();
  tft.fillScreen(TFT_BLACK);

  touchSpi.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  ts.begin(touchSpi);
  ts.setRotation(ROT_LANDSCAPE);
  loadCal();
}

void setLandscape() { tft.setRotation(ROT_LANDSCAPE); portrait = false; }
void setPortrait()  { tft.setRotation(ROT_PORTRAIT);  portrait = true; }
bool isPortrait() { return portrait; }
bool touchCalibrated() { return calibrated; }

static bool rawTouch(int &rx, int &ry) {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  if (p.z < 250) return false;
  rx = p.x; ry = p.y;
  return true;
}

bool touchDown(int &x, int &y) {
  int rx, ry;
  if (!rawTouch(rx, ry)) return false;
  int lx = map(rx, calX0, calX1, 0, 319);
  int ly = map(ry, calY0, calY1, 0, 239);
  lx = constrain(lx, 0, 319);
  ly = constrain(ly, 0, 239);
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
  if (down) {
    if (!wasDown && now - upAt > 60) {
      wasDown = true; downX = tx; downY = ty; downAt = now;
    }
    upAt = now;
    return false;
  }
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
  // Wait for a firm press, average a few samples, wait for release.
  long sx = 0, sy = 0; int n = 0;
  while (n < 12) {
    int a, b;
    if (rawTouch(a, b)) { sx += a; sy += b; n++; }
    delay(15);
  }
  rx = sx / n; ry = sy / n;
  int a, b;
  uint32_t t = millis();
  while (millis() - t < 300) { if (rawTouch(a, b)) t = millis(); delay(10); }
}

void runTouchCalibration() {
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  tft.setTextFont(1); tft.setTextSize(2);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("TOUCH THE CROSS", 160, 110);
  const int ax = 20, ay = 20, bx = 299, by = 219;
  int r1x, r1y, r2x, r2y;
  crosshair(ax, ay, TFT_WHITE);
  sampleRaw(r1x, r1y);
  crosshair(ax, ay, TFT_BLACK);
  crosshair(bx, by, TFT_WHITE);
  sampleRaw(r2x, r2y);
  // Extrapolate the measured points to the screen edges.
  float kx = (float)(r2x - r1x) / (bx - ax);
  float ky = (float)(r2y - r1y) / (by - ay);
  calX0 = r1x - kx * ax; calX1 = r1x + kx * (319 - ax);
  calY0 = r1y - ky * ay; calY1 = r1y + ky * (239 - ay);
  calibrated = true;
  Preferences p;
  p.begin("touch", false);
  p.putBool("ok", true);
  p.putShort("x0", calX0); p.putShort("x1", calX1);
  p.putShort("y0", calY0); p.putShort("y1", calY1);
  p.end();
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
}

void ledColor(uint8_t r, uint8_t g, uint8_t b) {
  ledcWrite(0, 255 - r);
  ledcWrite(1, 255 - g);
  ledcWrite(2, 255 - b);
}
