// Display, knob, buttons and RGB LED for the ESP32-S3 SuperMini with a 2.4"
// ST7789 and an EC11 rotary encoder (see PORTING-supermini-s3.md).
//
// The Oracle's screens are written for touch. Here every button a screen
// draws becomes a "stop": turning the knob moves a white highlight between
// stops, pressing the knob taps the centre of the highlighted stop.
//   knob press      = tap          knob hold (0.7 s) = long press (skip speech)
//   KO / BOOT       = DEL in text entry, else BACK / CANCEL when the screen has one,
//                     else skip ahead (speech, cards). Hold KO = BACK / CANCEL even in text entry.
#include "hw.h"
#ifdef BOARD_SUPERMINI_S3
#include "config.h"
#include <Preferences.h>
#ifndef SIM_KNOB
#include <soc/gpio_struct.h>
#endif

#ifndef ENC_A
#define ENC_A 4
#define ENC_B 5
#define ENC_SW 6
#define BTN_BACK 13
#endif
#ifndef ENC_STEPS
#define ENC_STEPS 4
#endif
#ifndef ENC_REVERSE
#define ENC_REVERSE 0
#endif
#define BOOT_BTN 0

TFT_eSPI tft;
static bool portrait = false;
static bool inverted = false;

// ------------------------------------------------------------------ input -
#ifdef SIM_KNOB
int simKnobDelta();     // detents turned since the last call
bool simKnobDown();
bool simBackDown();
static int encSteps() { return simKnobDelta(); }
static bool knobRaw() { return simKnobDown(); }
static bool backRaw() { return simBackDown(); }
static void inputBegin() {}
#else
static volatile int32_t encRaw = 0;
static volatile uint8_t encState = 0;

static void IRAM_ATTR encIsr() {
  static const int8_t T[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint32_t in = GPIO.in;   // read the register directly: safe while flash is busy
  uint8_t s = (((in >> ENC_A) & 1) << 1) | ((in >> ENC_B) & 1);
  encState = ((encState << 2) | s) & 0x0F;
  encRaw += T[encState];
}

static int encSteps() {
  static int32_t last = 0;
  int32_t r = encRaw;
  int32_t d = (r - last) / ENC_STEPS;
  last += d * ENC_STEPS;
  return ENC_REVERSE ? -d : d;
}
static bool knobRaw() { return digitalRead(ENC_SW) == LOW; }
static bool backRaw() { return digitalRead(BTN_BACK) == LOW || digitalRead(BOOT_BTN) == LOW; }

static void inputBegin() {
  pinMode(ENC_A, INPUT_PULLUP); pinMode(ENC_B, INPUT_PULLUP);
  pinMode(ENC_SW, INPUT_PULLUP); pinMode(BTN_BACK, INPUT_PULLUP);
  pinMode(BOOT_BTN, INPUT_PULLUP);
  attachInterrupt(ENC_A, encIsr, CHANGE);
  attachInterrupt(ENC_B, encIsr, CHANGE);
}
#endif

// Debounced button: reports a release with how long it was held.
struct Btn {
  bool (*raw)();
  bool down = false;
  uint32_t t0 = 0, lastChange = 0;
  explicit Btn(bool (*r)()) : raw(r) {}
  // Returns true once per release; holdMs = press length.
  bool released(uint32_t &holdMs) {
    bool r = raw(); uint32_t now = millis();
    if (r != down && now - lastChange > 25) {
      lastChange = now; down = r;
      if (down) t0 = now;
      else { holdMs = now - t0; return true; }
    }
    return false;
  }
};
static Btn knobBtn(knobRaw);
static Btn backBtn(backRaw);

// ------------------------------------------------------------------ stops -
#define MAX_STOPS 48
#define HILITE 0xFFFF
struct Stop { int16_t x, y, w, h; uint16_t border; char label[14]; };
static Stop stops[MAX_STOPS];
static int nStops = 0, focus = 0;
static bool dirty = false;     // stops changed: pick focus and draw the highlight
static bool shown = false;     // highlight currently drawn on `focus`

// Remember the focus per screen (signature = hash of its stop rectangles),
// so going back to a menu lands on the item you came from.
struct Memo { uint32_t sig; int8_t focus; };
static Memo memo[12];
static int memoNext = 0;

static uint32_t signature() {
  uint32_t h = 2166136261u ^ nStops;
  for (int i = 0; i < nStops; i++) {
    h = (h ^ (uint16_t)stops[i].x) * 16777619u; h = (h ^ (uint16_t)stops[i].y) * 16777619u;
    h = (h ^ (uint16_t)stops[i].w) * 16777619u; h = (h ^ (uint16_t)stops[i].h) * 16777619u;
  }
  return h;
}

static void remember() {
  if (!nStops) return;
  uint32_t sig = signature();
  for (auto &m : memo) if (m.sig == sig) { m.focus = focus; return; }
  memo[memoNext] = {sig, (int8_t)focus};
  memoNext = (memoNext + 1) % 12;
}

void navReset() {
  remember();
  nStops = 0; focus = 0; shown = false; dirty = true;
}

void navStop(int x, int y, int w, int h, uint16_t border, const char *label) {
  dirty = true;
  for (int i = 0; i < nStops; i++)
    if (stops[i].x == x && stops[i].y == y && stops[i].w == w && stops[i].h == h) {
      stops[i].border = border;
      strlcpy(stops[i].label, label ? label : "", sizeof(stops[i].label));
      if (i == focus) shown = false;   // the button was redrawn over the highlight
      return;
    }
  if (nStops >= MAX_STOPS) return;
  // Keep reading order (top to bottom, left to right) so the knob walks rows.
  int k = nStops;
  while (k > 0 && (stops[k - 1].y > y || (stops[k - 1].y == y && stops[k - 1].x > x))) {
    stops[k] = stops[k - 1];
    k--;
  }
  stops[k].x = x; stops[k].y = y; stops[k].w = w; stops[k].h = h;
  stops[k].border = border;
  strlcpy(stops[k].label, label ? label : "", sizeof(stops[k].label));
  nStops++;
  if (k <= focus && nStops > 1 && shown) focus++;
}

static void drawHighlight(int i, bool on) {
  if (i < 0 || i >= nStops) return;
  const Stop &s = stops[i];
  uint16_t c = on ? HILITE : s.border;
  tft.drawRect(s.x, s.y, s.w, s.h, c);
  tft.drawRect(s.x + 1, s.y + 1, s.w - 2, s.h - 2, c);
  if (!s.border) return;   // plain row (no button frame): the frame alone marks it
  if (on) {
    // A small pointer on the left edge so the focus reads even on white-ish themes.
    int cy = s.y + s.h / 2;
    tft.fillTriangle(s.x + 3, cy - 3, s.x + 3, cy + 3, s.x + 6, cy, HILITE);
  } else {
    int cy = s.y + s.h / 2;
    tft.fillTriangle(s.x + 3, cy - 3, s.x + 3, cy + 3, s.x + 6, cy, TFT_BLACK);
  }
}

static void settleFocus() {
  if (!dirty) return;
  dirty = false;
  if (!nStops) return;
  if (!shown) {
    uint32_t sig = signature();
    for (auto &m : memo) if (m.sig == sig && m.focus < nStops) focus = m.focus;
  }
  if (focus >= nStops) focus = 0;
  drawHighlight(focus, true);
  shown = true;
}

static void moveFocus(int d) {
  if (!nStops) return;
  drawHighlight(focus, false);
  focus = ((focus + d) % nStops + nStops) % nStops;
  drawHighlight(focus, true);
  shown = true;
}

static bool isBackLabel(const char *l) {
  static const char *const BACKS[] = {"BACK", "CANCEL", "LATER", "KEEP", "LIST", "DONE", "SKIP",
                                      "SAME AS BIRTH", "SKIP PLACE"};
  String s = l; s.toUpperCase();
  for (auto b : BACKS) if (s == b) return true;
  return false;
}

// ------------------------------------------------------------------- API -
static void applyInvert() { tft.invertDisplay(inverted); }

void hwBegin() {
#ifndef SIM_KNOB
  delay(200);   // let USB serial come up so the boot line is visible
#endif
  Serial.println("[oracle] SuperMini S3 build: ST7789 240x320, EC11 knob");
  Preferences p;
  p.begin("disp", true);
  inverted = p.getBool("inv", false);   // this panel shows true colours with inversion off
  p.end();
  tft.init();
  applyInvert();
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  inputBegin();
  ledColor(0, 0, 0);
}

void setLandscape() { tft.setRotation(ROT_LANDSCAPE); portrait = false; navReset(); }
void setPortrait()  { tft.setRotation(ROT_PORTRAIT);  portrait = true;  navReset(); }
bool isPortrait() { return portrait; }
bool touchCalibrated() { return true; }
bool touchHeldAtBoot() { return false; }
void runTouchCalibration() {}
bool touchDown(int &, int &) { return false; }

bool displayInverted() { return inverted; }
void toggleInvert() {
  inverted = !inverted;
  applyInvert();
  Preferences p;
  p.begin("disp", false);
  p.putBool("inv", inverted);
  p.end();
}

static void centre(int &x, int &y) {
  if (nStops) { x = stops[focus].x + stops[focus].w / 2; y = stops[focus].y + stops[focus].h / 2; }
  else { x = portrait ? 120 : 160; y = portrait ? 160 : 120; }
}

bool pollTap(int &x, int &y, uint32_t *holdMs) {
  settleFocus();
  int d = encSteps();
  if (d) moveFocus(d);
  uint32_t hold = 0;
  if (knobBtn.released(hold)) {
    centre(x, y);
    if (holdMs) *holdMs = hold;
    return true;
  }
  if (backBtn.released(hold)) {
    int pick = -1;
    // Short press deletes in text entry; a long press always means BACK / CANCEL.
    if (hold < 650)
      for (int i = 0; i < nStops && pick < 0; i++) if (!strcmp(stops[i].label, "DEL")) pick = i;
    for (int i = nStops - 1; i >= 0 && pick < 0; i--) if (isBackLabel(stops[i].label)) pick = i;
    if (pick >= 0) {
      if (pick != focus) { drawHighlight(focus, false); focus = pick; drawHighlight(focus, true); }
      centre(x, y);
      if (holdMs) *holdMs = 0;
      return true;
    }
    if (!nStops) {           // text / card screens: BACK skips ahead
      centre(x, y);
      if (holdMs) *holdMs = 1000;
      return true;
    }
  }
  return false;
}

void waitTap(int &x, int &y) {
  while (!pollTap(x, y)) delay(5);
}

void flushTouch() {
  uint32_t t = millis();
  while (millis() - t < 120) { if (knobRaw() || backRaw()) t = millis(); delay(5); }
  uint32_t h;
  knobBtn.released(h); backBtn.released(h);
  knobBtn.down = backBtn.down = false;
  encSteps();   // drop turns made while the screen was busy
}

void ledColor(uint8_t r, uint8_t g, uint8_t b) {
  // The WS2812 is very bright next to the screen: scale it down.
  neopixelWrite(RGB_LED_PIN, r / 4, g / 4, b / 4);
}
#endif  // BOARD_SUPERMINI_S3
