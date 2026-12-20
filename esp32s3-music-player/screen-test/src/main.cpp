// Screen test for the ESP32-S3 music player hardware.
//
// Checks the SPI TFT (colours, edges/offsets, gradients, speed), the rotary encoder
// with its PUSH key, the K0 key and the battery voltage reader.
//
//   Turn the encoder    previous / next page
//   PUSH  short         page action (next colour on page 1, reset counters on page 5)
//   PUSH  long          invert colours
//   K0    short         back to page 1 (it will be the Back key in the player)
//   K0    long          backlight 100% > 50% > 20% > 5%
//
// Every second a status line goes to the USB serial port (115200 baud).

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "pins.h"

#if defined(PANEL_ST7735)
static const char *PANEL_NAME = "ST7735 128x160";
#elif defined(PANEL_ST7789)
static const char *PANEL_NAME = "ST7789 240x320";
#else
#error "Build with -DPANEL_ST7789 or -DPANEL_ST7735 (pick an env in platformio.ini)"
#endif

// The display has its own SPI bus (FSPI); the SD card gets the other one in the main firmware.
Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCLK, PIN_TFT_MOSI,
                                            GFX_NOT_DEFINED /* MISO */, FSPI);

// RES is tied to 3.3V: with rst = GFX_NOT_DEFINED both drivers send a software reset.
#if defined(PANEL_ST7735)
// Common 1.8" 128x160 panel: not IPS, no offsets.
Arduino_TFT *panel = new Arduino_ST7735(bus, GFX_NOT_DEFINED, 0, false /* ips */, 128, 160, 0, 0, 0, 0, false /* bgr */);
#else
// This 2.4" 240x320 panel shows correct colours with inversion off (ips = false), checked on hardware.
Arduino_TFT *panel = new Arduino_ST7789(bus, GFX_NOT_DEFINED, 0, false /* ips */, 240, 320);
#endif
Arduino_Canvas *gfx = nullptr;   // full-frame canvas, created in setup()
int W, H, CX, CY;

// ---------------------------------------------------------------- encoder
volatile int32_t encSteps = 0;   // quarter steps
volatile uint8_t encState = 0;

void IRAM_ATTR encISR() {
  // Gray-code state table: +1 / -1 for valid transitions, 0 for bounce
  static const int8_t table[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t s = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  encState = ((encState << 2) | s) & 0x0F;
  encSteps += table[encState];
}
int32_t encDetents() { return encSteps / 4; }   // most EC11 encoders: 4 steps per click

// ---------------------------------------------------------------- keys
struct Key {
  uint8_t pin;
  bool down = false, lastRaw = false, longFired = false;
  bool shortEvent = false, longEvent = false;
  uint32_t changedAt = 0, pressedAt = 0, presses = 0;
};
Key keys[2] = {{PIN_ENC_PUSH}, {PIN_KEY_K0}};
enum { PUSH = 0, K0 = 1 };

void pollKeys() {
  uint32_t now = millis();
  for (auto &k : keys) {
    bool raw = digitalRead(k.pin) == LOW;
    if (raw != k.lastRaw) { k.lastRaw = raw; k.changedAt = now; }
    if (now - k.changedAt > 25 && raw != k.down) {
      k.down = raw;
      if (raw) { k.pressedAt = now; k.longFired = false; k.presses++; }
      else if (!k.longFired) k.shortEvent = true;
    }
    if (k.down && !k.longFired && now - k.pressedAt > 700) { k.longFired = true; k.longEvent = true; }
  }
}
bool takeShort(int i) { bool e = keys[i].shortEvent; keys[i].shortEvent = false; return e; }
bool takeLong(int i)  { bool e = keys[i].longEvent;  keys[i].longEvent = false;  return e; }

// ---------------------------------------------------------------- backlight
static const uint8_t BL_LEVELS[] = {255, 128, 51, 13};
int blIndex = 0;
void setBacklight(uint8_t duty) { ledcWrite(PIN_TFT_BL, duty); }

// ---------------------------------------------------------------- battery
float battVolts = 0;
int battRaw = 0;

void readBattery() {
  uint32_t mv = 0, raw = 0;
  for (int i = 0; i < 16; i++) { mv += analogReadMilliVolts(PIN_BATT); raw += analogRead(PIN_BATT); }
  battRaw = raw / 16;
  float v = (mv / 16) * BATT_DIVIDER / 1000.0f;
  battVolts = battVolts == 0 ? v : battVolts * 0.8f + v * 0.2f;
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
uint8_t big() { return W >= 200 ? 2 : 1; }   // text scale for the screen size

void centerText(const char *s, int y, uint8_t size, uint16_t color) {
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  gfx->setCursor(CX - (int)strlen(s) * 3 * size, y);
  gfx->print(s);
}

uint16_t hsv(float h) {   // h 0..360, full saturation and value
  float x = 1 - fabsf(fmodf(h / 60.0f, 2) - 1);
  float r = 0, g = 0, b = 0;
  if (h < 60) { r = 1; g = x; } else if (h < 120) { r = x; g = 1; } else if (h < 180) { g = 1; b = x; }
  else if (h < 240) { g = x; b = 1; } else if (h < 300) { r = x; b = 1; } else { r = 1; b = x; }
  return RGB565((uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255));
}

void footer(int n) {
  char s[8];
  snprintf(s, sizeof s, "%d/6", n);
  centerText(s, H - 12, 1, RGB565_LIGHTGREY);
}

// ---------------------------------------------------------------- pages
int page = 0;
int fillIndex = 0;
bool inverted = false;
uint32_t frames = 0, fpsAt = 0;
float fps = 0;

// 1: solid fills. RED showing as BLUE = colour order wrong. WHITE showing black = inversion wrong.
void pageFills() {
  static const uint16_t cols[] = {RGB565_RED, RGB565_GREEN, RGB565_BLUE, RGB565_WHITE, RGB565_BLACK};
  static const char *names[] = {"RED", "GREEN", "BLUE", "WHITE", "BLACK"};
  int i = fillIndex % 5;
  gfx->fillScreen(cols[i]);
  uint16_t ink = (i == 1 || i == 3) ? RGB565_BLACK : RGB565_WHITE;
  centerText(names[i], CY - 16, big() * 2, ink);
  centerText("PUSH = next colour", CY + 20, 1, ink);
  footer(1);
}

// 2: colour bars + hue strip
void pageBars() {
  static const uint16_t cols[] = {RGB565_WHITE, RGB565_YELLOW, RGB565_CYAN, RGB565_GREEN,
                                  RGB565_MAGENTA, RGB565_RED, RGB565_BLUE, RGB565_BLACK};
  gfx->fillScreen(RGB565_BLACK);
  int bh = H * 2 / 3;
  for (int i = 0; i < 8; i++) gfx->fillRect(i * W / 8, 0, W / 8 + 1, bh, cols[i]);
  for (int x = 0; x < W; x++) gfx->drawFastVLine(x, bh + 4, H / 8, hsv(x * 359.0f / W));
  centerText("W Y C G M R B K", bh + H / 8 + 10, 1, RGB565_WHITE);
  footer(2);
}

// 3: edges. The red frame must touch all four edges with no gap, garbage or wrap-around.
// If it doesn't, the panel needs column/row offsets.
void pageEdges() {
  gfx->fillScreen(RGB565_BLACK);
  gfx->drawRect(0, 0, W, H, RGB565_RED);
  gfx->drawRect(2, 2, W - 4, H - 4, RGB565_GREEN);
  gfx->drawLine(0, 0, W - 1, H - 1, RGB565_DARKGREY);
  gfx->drawLine(W - 1, 0, 0, H - 1, RGB565_DARKGREY);
  gfx->drawCircle(CX, CY, min(W, H) / 2 - 6, RGB565_YELLOW);   // must look round, not oval
  gfx->setTextSize(1);
  gfx->setTextColor(RGB565_WHITE);
  gfx->setCursor(6, 6);            gfx->print("TL");
  gfx->setCursor(W - 18, 6);       gfx->print("TR");
  gfx->setCursor(6, H - 14);       gfx->print("BL");
  gfx->setCursor(W - 18, H - 14);  gfx->print("BR");
  char s[24];
  snprintf(s, sizeof s, "%dx%d", W, H);
  centerText(s, CY - 20, big(), RGB565_WHITE);
  centerText("red frame on all", CY + 10, 1, RGB565_WHITE);
  centerText("4 edges?", CY + 22, 1, RGB565_WHITE);
}

// 4: gradients. Smooth ramps = 16-bit colour working (fine steps are normal for RGB565).
void pageGradients() {
  gfx->fillScreen(RGB565_BLACK);
  int x0 = W / 10, w = W - 2 * x0, bh = (H - 50) / 4;
  for (int x = 0; x < w; x++) {
    uint8_t v = x * 255 / (w - 1);
    gfx->drawFastVLine(x0 + x, 20 + 0 * bh, bh - 2, RGB565(v, 0, 0));
    gfx->drawFastVLine(x0 + x, 20 + 1 * bh, bh - 2, RGB565(0, v, 0));
    gfx->drawFastVLine(x0 + x, 20 + 2 * bh, bh - 2, RGB565(0, 0, v));
    gfx->drawFastVLine(x0 + x, 20 + 3 * bh, bh - 2, RGB565(v, v, v));
  }
  centerText("GRADIENTS", 6, 1, RGB565_WHITE);
  footer(4);
}

// 5: live inputs and battery
void pageInputs() {
  gfx->fillScreen(RGB565_BLACK);
  uint8_t s1 = big();
  int y = 8;
  centerText("INPUTS", y, s1, RGB565_WHITE);
  y += 8 * s1 + 8;

  // Encoder: a dot that moves round a ring with each click
  int r = min(W, H) / 5;
  int ey = y + r + 4;
  gfx->drawCircle(CX, ey, r, RGB565_DARKGREY);
  float a = encDetents() * (2 * PI / 20) - PI / 2;   // 20 clicks per turn
  gfx->fillCircle(CX + r * cosf(a), ey + r * sinf(a), 4 * s1, RGB565_CYAN);
  char s[40];
  snprintf(s, sizeof s, "%ld", (long)encDetents());
  centerText(s, ey - 4 * s1, s1, RGB565_CYAN);
  y = ey + r + 10;
  snprintf(s, sizeof s, "raw steps %ld", (long)encSteps);
  centerText(s, y, 1, RGB565_LIGHTGREY);
  y += 14;

  // Keys
  const char *names[2] = {"PUSH", "K0"};
  for (int i = 0; i < 2; i++) {
    int bw = W / 2 - 12, bx = 6 + i * (W / 2), bh = 8 * s1 + 8;
    if (keys[i].down) gfx->fillRoundRect(bx, y, bw, bh, 4, RGB565_GREEN);
    else gfx->drawRoundRect(bx, y, bw, bh, 4, RGB565_DARKGREY);
    snprintf(s, sizeof s, "%s %lu", names[i], (unsigned long)keys[i].presses);
    gfx->setTextSize(s1);
    gfx->setTextColor(keys[i].down ? RGB565_BLACK : RGB565_WHITE);
    gfx->setCursor(bx + 4, y + 4);
    gfx->print(s);
  }
  y += 8 * s1 + 16;

  // Battery
  int pct = battPercent(battVolts);
  snprintf(s, sizeof s, "%.2fV %d%%", battVolts, pct);
  centerText(s, y, s1, battVolts < 3.5f ? RGB565_RED : RGB565_GREEN);
  y += 8 * s1 + 6;
  gfx->drawRect(W / 6, y, W * 2 / 3, 8, RGB565_WHITE);
  gfx->fillRect(W / 6 + 2, y + 2, pct * (W * 2 / 3 - 4) / 100, 4, pct < 15 ? RGB565_RED : RGB565_GREEN);
  y += 14;
  snprintf(s, sizeof s, "adc %d  bl %d%%", battRaw, BL_LEVELS[blIndex] * 100 / 255);
  centerText(s, y, 1, RGB565_LIGHTGREY);
  y += 12;
  snprintf(s, sizeof s, "PSRAM %uK", (unsigned)(ESP.getPsramSize() / 1024));
  centerText(s, y, 1, RGB565_LIGHTGREY);
  footer(5);
}

// 6: speed: bouncing balls + rotating spokes, frame rate shown
void pageSpeed() {
  static float bx[6], by[6], vx[6], vy[6];
  static bool init = false;
  int rad = W / 16;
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
    gfx->drawLine(CX, CY, CX + H * cosf(a), CY + H * sinf(a), hsv(fmodf(t * 60 + k * 120, 360)));
  }
  for (int i = 0; i < 6; i++) {
    bx[i] += vx[i]; by[i] += vy[i];
    if (bx[i] < rad || bx[i] > W - rad) { vx[i] = -vx[i]; bx[i] = constrain(bx[i], rad, W - rad); }
    if (by[i] < rad || by[i] > H - rad) { vy[i] = -vy[i]; by[i] = constrain(by[i], rad, H - rad); }
    gfx->fillCircle(bx[i], by[i], rad, hsv(i * 60));
  }
  char s[16];
  snprintf(s, sizeof s, "%.0f FPS", fps);
  centerText(s, 8, big(), RGB565_WHITE);
  footer(6);
}

static const int PAGES = 6;
void (*const drawPage[PAGES])() = {pageFills, pageBars, pageEdges, pageGradients, pageInputs, pageSpeed};

// ---------------------------------------------------------------- main
void setup() {
  Serial.begin(115200);
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  for (auto &k : keys) pinMode(k.pin, INPUT_PULLUP);
  attachInterrupt(PIN_ENC_A, encISR, CHANGE);
  attachInterrupt(PIN_ENC_B, encISR, CHANGE);
  pinMode(PIN_SD_CS, OUTPUT);   // keep the SD card off the shared bus
  digitalWrite(PIN_SD_CS, HIGH);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_BATT, ADC_11db);
  ledcAttach(PIN_TFT_BL, 5000, 8);
  setBacklight(0);              // dark until the first frame is ready

  delay(300);
  Serial.printf("\n=== Music player screen test (%s) ===\n", PANEL_NAME);
  Serial.printf("PSRAM: %u bytes, flash: %u bytes\n", ESP.getPsramSize(), ESP.getFlashChipSize());

  W = panel->width(); H = panel->height(); CX = W / 2; CY = H / 2;
  gfx = new Arduino_Canvas(W, H, panel);
  if (!gfx->begin(40000000)) Serial.println("Display init failed (canvas allocation?)");
  gfx->fillScreen(RGB565_BLACK);
  centerText("SCREEN TEST", CY - 30, big(), RGB565_WHITE);
  centerText(PANEL_NAME, CY - 4, 1, RGB565_YELLOW);
  centerText("turn = page", CY + 14, 1, RGB565_LIGHTGREY);
  centerText("PUSH = action", CY + 26, 1, RGB565_LIGHTGREY);
  centerText("hold PUSH = invert", CY + 38, 1, RGB565_LIGHTGREY);
  centerText("K0 = back to page 1", CY + 50, 1, RGB565_LIGHTGREY);
  centerText("hold K0 = backlight", CY + 62, 1, RGB565_LIGHTGREY);
  gfx->flush();
  setBacklight(BL_LEVELS[0]);
  delay(2000);
  readBattery();
}

void loop() {
  pollKeys();
  static uint32_t battAt = 0, logAt = 0;
  static int32_t lastDetent = 0;
  if (millis() - battAt > 250) { battAt = millis(); readBattery(); }

  int32_t d = encDetents();
  if (d != lastDetent) {
    page = ((page + (d - lastDetent)) % PAGES + PAGES) % PAGES;
    lastDetent = d;
  }
  if (takeShort(PUSH)) {
    if (page == 0) fillIndex++;
    if (page == 4) {
      noInterrupts(); encSteps = 0; interrupts();
      lastDetent = 0;
      keys[PUSH].presses = keys[K0].presses = 0;
    }
  }
  // K0 = Back: return to page 1 (on page 5 it only counts, so it can be tested there)
  if (takeShort(K0) && page != 4) page = 0;
  if (takeLong(K0)) {
    blIndex = (blIndex + 1) % sizeof(BL_LEVELS);
    setBacklight(BL_LEVELS[blIndex]);
  }
  if (takeLong(PUSH)) {
    inverted = !inverted;
    panel->invertDisplay(inverted);
    Serial.printf("Inversion toggled (%s)\n", inverted ? "flipped" : "default");
  }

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
    Serial.printf("page %d  enc %ld (raw %ld)  PUSH %d  K0 %d  batt %.2f V (%d%%, raw %d)  %.0f fps\n", page + 1,
                  (long)encDetents(), (long)encSteps, keys[PUSH].down, keys[K0].down, battVolts,
                  battPercent(battVolts), battRaw, fps);
  }
}
