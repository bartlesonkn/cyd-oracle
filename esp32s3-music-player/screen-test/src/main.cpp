// Screen test for the ESP32-S3 music player hardware.
//
// Checks the GC9A01 round display (colours, alignment, gradients, text, speed),
// the three buttons and the battery voltage reader.
//
//   Button A (GPIO7)   previous page
//   Button B (GPIO8)   next page
//   Button C (GPIO43)  short press: page action, long press: invert colours
//
// Every page also prints a line on the USB serial port (115200 baud).

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "pins.h"

static const int W = 240, H = 240, CX = 120, CY = 120;

Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCLK, PIN_TFT_MOSI,
                                            GFX_NOT_DEFINED /* MISO */, FSPI);
// RST is tied to 3.3V, so there is no hardware reset. The library leaves the software-reset branch
// empty, so this subclass sends SWRESET (0x01) before the normal init sequence.
class GC9A01_SoftReset : public Arduino_GC9A01 {
 public:
  using Arduino_GC9A01::Arduino_GC9A01;
 protected:
  void tftInit() override {
    _bus->beginWrite();
    _bus->writeCommand(0x01);   // SWRESET
    _bus->endWrite();
    delay(150);
    Arduino_GC9A01::tftInit();
  }
};
// ips = true: GC9A01 panels are IPS and need colour inversion on.
Arduino_GC9A01 *panel = new GC9A01_SoftReset(bus, GFX_NOT_DEFINED, 0 /* rotation */, true /* ips */);
// Full-frame canvas (115 KB) so pages draw without flicker; flush() pushes it to the panel.
Arduino_Canvas *gfx = new Arduino_Canvas(W, H, panel);

// ---------------------------------------------------------------- buttons
struct Button {
  uint8_t pin;
  bool down = false;          // debounced state
  bool lastRaw = false;
  uint32_t changedAt = 0;
  uint32_t pressedAt = 0;
  bool longFired = false;
  bool shortEvent = false;    // set on release of a short press
  bool longEvent = false;     // set once when held 700 ms
  uint32_t presses = 0;
};
Button btns[3] = {{PIN_BTN_A}, {PIN_BTN_B}, {PIN_BTN_C}};
static const char *BTN_NAMES[3] = {"A", "B", "C"};

void pollButtons() {
  uint32_t now = millis();
  for (auto &b : btns) {
    bool raw = digitalRead(b.pin) == LOW;
    if (raw != b.lastRaw) { b.lastRaw = raw; b.changedAt = now; }
    if (now - b.changedAt > 25 && raw != b.down) {
      b.down = raw;
      if (raw) { b.pressedAt = now; b.longFired = false; b.presses++; }
      else if (!b.longFired) b.shortEvent = true;
    }
    if (b.down && !b.longFired && now - b.pressedAt > 700) { b.longFired = true; b.longEvent = true; }
  }
}
bool takeShort(int i) { bool e = btns[i].shortEvent; btns[i].shortEvent = false; return e; }
bool takeLong(int i)  { bool e = btns[i].longEvent;  btns[i].longEvent = false;  return e; }

// ---------------------------------------------------------------- battery
float battVolts = 0;
int battRaw = 0;

void readBattery() {
  uint32_t mv = 0, raw = 0;
  for (int i = 0; i < 16; i++) { mv += analogReadMilliVolts(PIN_BATT); raw += analogRead(PIN_BATT); }
  battRaw = raw / 16;
  float v = (mv / 16) * BATT_DIVIDER / 1000.0f;
  battVolts = battVolts == 0 ? v : battVolts * 0.8f + v * 0.2f;   // light smoothing
}

// Rough single-cell LiPo resting-voltage curve
int battPercent(float v) {
  static const float pts[][2] = {{4.20f, 100}, {4.10f, 90}, {4.00f, 80}, {3.90f, 65}, {3.80f, 50},
                                 {3.70f, 30},  {3.60f, 15}, {3.50f, 7},  {3.40f, 3},  {3.30f, 0}};
  if (v >= pts[0][0]) return 100;
  for (int i = 1; i < 10; i++)
    if (v >= pts[i][0])
      return pts[i][1] + (v - pts[i][0]) / (pts[i - 1][0] - pts[i][0]) * (pts[i - 1][1] - pts[i][1]);
  return 0;
}

// ---------------------------------------------------------------- helpers
void centerText(const char *s, int y, uint8_t size, uint16_t color) {
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  gfx->setCursor(CX - (int)strlen(s) * 3 * size, y);
  gfx->print(s);
}

void pageTitle(const char *s) {
  gfx->fillRect(0, 14, W, 22, RGB565_BLACK);
  centerText(s, 18, 2, RGB565_WHITE);
}

uint16_t hsv(float h) {   // h 0..360, full saturation and value
  float x = 1 - fabsf(fmodf(h / 60.0f, 2) - 1);
  float r = 0, g = 0, b = 0;
  if (h < 60) { r = 1; g = x; } else if (h < 120) { r = x; g = 1; } else if (h < 180) { g = 1; b = x; }
  else if (h < 240) { g = x; b = 1; } else if (h < 300) { r = x; b = 1; } else { r = 1; b = x; }
  return RGB565((uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255));
}

// ---------------------------------------------------------------- pages
int page = 0;
int fillIndex = 0;         // page 0
bool inverted = false;
uint32_t frames = 0, fpsAt = 0;
float fps = 0;

// 0: full-screen solid fills. If RED shows as BLUE, colour order is wrong (RGB/BGR).
// If WHITE shows black, inversion is wrong (long-press C).
void pageFills() {
  static const uint16_t cols[] = {RGB565_RED, RGB565_GREEN, RGB565_BLUE, RGB565_WHITE, RGB565_BLACK};
  static const char *names[] = {"RED", "GREEN", "BLUE", "WHITE", "BLACK"};
  int i = fillIndex % 5;
  gfx->fillScreen(cols[i]);
  uint16_t ink = (i == 3 || i == 1) ? RGB565_BLACK : RGB565_WHITE;
  centerText(names[i], 100, 4, ink);
  centerText("C = next colour", 150, 1, ink);
  centerText("1/6", 210, 1, ink);
}

// 1: colour wheel + named sectors
void pageWheel() {
  gfx->fillScreen(RGB565_BLACK);
  for (int a = 0; a < 360; a += 2) {
    float r0 = a * DEG_TO_RAD, r1 = (a + 3) * DEG_TO_RAD;
    gfx->fillTriangle(CX, CY, CX + 119 * cosf(r0), CY + 119 * sinf(r0), CX + 119 * cosf(r1), CY + 119 * sinf(r1),
                      hsv(a));
  }
  gfx->fillCircle(CX, CY, 45, RGB565_WHITE);
  centerText("WHEEL", 108, 2, RGB565_BLACK);
  centerText("red at 3 o'clock", 128, 1, RGB565_BLACK);
  centerText("2/6", 200, 1, RGB565_BLACK);
}

// 2: geometry. The outer ring should sit exactly on the glass edge, evenly all round.
void pageGeometry() {
  gfx->fillScreen(RGB565_BLACK);
  gfx->drawCircle(CX, CY, 119, RGB565_RED);
  gfx->drawCircle(CX, CY, 118, RGB565_RED);
  gfx->drawCircle(CX, CY, 110, RGB565_YELLOW);
  gfx->drawCircle(CX, CY, 80, RGB565_GREEN);
  gfx->drawCircle(CX, CY, 40, RGB565_CYAN);
  gfx->drawFastHLine(0, CY, W, RGB565_DARKGREY);
  gfx->drawFastVLine(CX, 0, H, RGB565_DARKGREY);
  for (int a = 0; a < 360; a += 30) {
    float r = a * DEG_TO_RAD;
    gfx->drawLine(CX + 100 * cosf(r), CY + 100 * sinf(r), CX + 117 * cosf(r), CY + 117 * sinf(r), RGB565_WHITE);
  }
  // 1-pixel corner markers of the 240x240 frame (cut off by the round glass, that's expected)
  gfx->drawPixel(0, 0, RGB565_WHITE);
  gfx->drawPixel(W - 1, H - 1, RGB565_WHITE);
  pageTitle("GEOMETRY");
  centerText("red ring = glass edge", 150, 1, RGB565_WHITE);
  centerText("3/6", 200, 1, RGB565_WHITE);
}

// 3: gradients. Smooth ramps = 16-bit colour working; banding in steps of ~8 is normal for RGB565.
void pageGradients() {
  gfx->fillScreen(RGB565_BLACK);
  pageTitle("GRADIENT");
  const int x0 = 30, x1 = 210, w = x1 - x0;
  for (int x = 0; x < w; x++) {
    uint8_t v = x * 255 / (w - 1);
    gfx->drawFastVLine(x0 + x, 50, 30, RGB565(v, 0, 0));
    gfx->drawFastVLine(x0 + x, 82, 30, RGB565(0, v, 0));
    gfx->drawFastVLine(x0 + x, 114, 30, RGB565(0, 0, v));
    gfx->drawFastVLine(x0 + x, 146, 30, RGB565(v, v, v));
  }
  centerText("R G B grey ramps", 186, 1, RGB565_WHITE);
  centerText("4/6", 200, 1, RGB565_WHITE);
}

// 4: live hardware: buttons, battery, memory
void pageHardware() {
  gfx->fillScreen(RGB565_BLACK);
  pageTitle("HARDWARE");
  for (int i = 0; i < 3; i++) {
    int x = 60 + i * 60, y = 68;
    if (btns[i].down) gfx->fillCircle(x, y, 18, RGB565_GREEN);
    else gfx->drawCircle(x, y, 18, RGB565_DARKGREY);
    gfx->setTextSize(2);
    gfx->setTextColor(btns[i].down ? RGB565_BLACK : RGB565_WHITE);
    gfx->setCursor(x - 5, y - 7);
    gfx->print(BTN_NAMES[i]);
    char n[8];
    snprintf(n, sizeof n, "%lu", (unsigned long)btns[i].presses);
    gfx->setTextSize(1);
    gfx->setTextColor(RGB565_LIGHTGREY);
    gfx->setCursor(x - strlen(n) * 3, y + 24);
    gfx->print(n);
  }
  char s[40];
  int pct = battPercent(battVolts);
  snprintf(s, sizeof s, "%.2f V", battVolts);
  centerText(s, 112, 3, battVolts < 3.5f ? RGB565_RED : RGB565_GREEN);
  // battery bar
  gfx->drawRoundRect(70, 142, 100, 16, 3, RGB565_WHITE);
  gfx->fillRect(170, 146, 4, 8, RGB565_WHITE);
  gfx->fillRect(72, 144, pct * 96 / 100, 12, pct < 15 ? RGB565_RED : RGB565_GREEN);
  snprintf(s, sizeof s, "%d%%  raw %d", pct, battRaw);
  centerText(s, 164, 1, RGB565_WHITE);
  snprintf(s, sizeof s, "PSRAM %u KB  heap %u KB", ESP.getPsramSize() / 1024, ESP.getFreeHeap() / 1024);
  centerText(s, 180, 1, RGB565_LIGHTGREY);
  centerText("5/6", 200, 1, RGB565_WHITE);
}

// 5: speed test: bouncing balls over a rotating spoke, frame rate shown
void pageSpeed() {
  static float bx[6], by[6], vx[6], vy[6];
  static bool init = false;
  if (!init) {
    for (int i = 0; i < 6; i++) {
      bx[i] = CX; by[i] = CY;
      float a = i * 1.05f + 0.3f;
      vx[i] = 3 * cosf(a); vy[i] = 3 * sinf(a);
    }
    init = true;
  }
  gfx->fillScreen(RGB565_BLACK);
  float t = millis() / 1000.0f;
  for (int k = 0; k < 3; k++) {
    float a = t * 2 + k * 2.094f;
    gfx->drawLine(CX, CY, CX + 115 * cosf(a), CY + 115 * sinf(a), hsv(fmodf(t * 60 + k * 120, 360)));
  }
  for (int i = 0; i < 6; i++) {
    bx[i] += vx[i]; by[i] += vy[i];
    float dx = bx[i] - CX, dy = by[i] - CY, d = sqrtf(dx * dx + dy * dy);
    if (d > 108) {   // reflect off the round edge
      float nx = dx / d, ny = dy / d, dot = vx[i] * nx + vy[i] * ny;
      vx[i] -= 2 * dot * nx; vy[i] -= 2 * dot * ny;
      bx[i] = CX + nx * 108; by[i] = CY + ny * 108;
    }
    gfx->fillCircle(bx[i], by[i], 10, hsv(i * 60));
  }
  char s[16];
  snprintf(s, sizeof s, "%.0f FPS", fps);
  centerText(s, 30, 2, RGB565_WHITE);
  centerText("6/6", 200, 1, RGB565_WHITE);
}

static const int PAGES = 6;
void (*const drawPage[PAGES])() = {pageFills, pageWheel, pageGeometry, pageGradients, pageHardware, pageSpeed};

// ---------------------------------------------------------------- main
void setup() {
  Serial.begin(115200);
  for (auto &b : btns) pinMode(b.pin, INPUT_PULLUP);
  pinMode(13, OUTPUT);      // keep SD card deselected
  digitalWrite(13, HIGH);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_BATT, ADC_11db);

  delay(300);
  Serial.println("\n=== Music player screen test ===");
  Serial.printf("PSRAM: %u bytes, flash: %u bytes\n", ESP.getPsramSize(), ESP.getFlashChipSize());

  if (!gfx->begin(40000000)) Serial.println("Display init failed (canvas allocation?)");
  gfx->fillScreen(RGB565_BLACK);
  centerText("SCREEN TEST", 100, 2, RGB565_WHITE);
  centerText("A prev  B next  C action", 130, 1, RGB565_LIGHTGREY);
  gfx->flush();
  delay(1500);
  readBattery();
}

void loop() {
  pollButtons();
  static uint32_t battAt = 0, logAt = 0;
  if (millis() - battAt > 250) { battAt = millis(); readBattery(); }

  if (takeShort(0)) page = (page + PAGES - 1) % PAGES;
  if (takeShort(1)) page = (page + 1) % PAGES;
  if (takeShort(2) && page == 0) fillIndex++;
  if (takeLong(2)) {
    inverted = !inverted;
    panel->invertDisplay(inverted);
    Serial.printf("Inversion toggled (%s)\n", inverted ? "flipped" : "default");
  }
  takeLong(0); takeLong(1);

  drawPage[page]();
  gfx->flush();

  frames++;
  if (millis() - fpsAt >= 1000) {
    fps = frames * 1000.0f / (millis() - fpsAt);
    frames = 0;
    fpsAt = millis();
  }
  if (millis() - logAt > 1000) {
    logAt = millis();
    Serial.printf("page %d  btn A%d B%d C%d  batt %.2f V (%d%%, raw %d)  %.0f fps\n", page + 1, btns[0].down,
                  btns[1].down, btns[2].down, battVolts, battPercent(battVolts), battRaw, fps);
  }
}
