// PC simulator: runs the firmware with scripted taps and saves screenshots.
#include "Arduino.h"
#include "TFT_eSPI.h"
#include "XPT2046_Touchscreen.h"
#include "Preferences.h"
#include "WiFi.h"
#include "../simfont.h"
#include <atomic>
#include <map>
#include <vector>
#include <string>

uint16_t simFB[320 * 320];
int simW = 240, simH = 320;
std::map<std::string, std::string> simPrefs;
SerialClass Serial;
WiFiClass WiFi;

std::atomic<double> nowMs{0};
void simAudioWait();
uint32_t millis() { nowMs = nowMs + 0.05; simAudioWait(); return (uint32_t)nowMs; }
void delay(uint32_t ms) { for (; ms; ms--) { nowMs = nowMs + 1; simAudioWait(); } }
long random(long hi) { return hi > 0 ? rand() % hi : 0; }
long random(long lo, long hi) { return hi > lo ? lo + rand() % (hi - lo) : lo; }
void randomSeed(unsigned long s) { srand(s); }
uint32_t esp_random() { return 12345; }
void ledcSetup(int, int, int) {}
void ledcAttachPin(int, int) {}
void ledcWrite(int, int) {}

static time_t clockBase = 0; static double clockSetAt = 0;
time_t sim_time(time_t *) { return clockBase ? clockBase + (time_t)((nowMs - clockSetAt) / 1000) : 0; }
int sim_settimeofday(const struct timeval *tv, const void *) { clockBase = tv->tv_sec; clockSetAt = nowMs; return 0; }

void TFT_eSPI::drawChar(int x, int y, unsigned char ch) {
  for (int r = 0; r < 8; r++) for (int c = 0; c < 6; c++) {
    bool on = SIMFONT[ch][r] & (0x80 >> c);
    if (on || bg != fg) fillRect(x + c * tsize, y + r * tsize, tsize, tsize, on ? fg : bg);
  }
}

// ---- script ----
struct Step { int x, y; std::string shot; int holdMs; };
static std::vector<Step> script;
static size_t stepIdx = 0;
static double phaseStart = 0;
static bool pressing = false;
static const char *outDir = ".";
static int gapMs = 9000;

static void savePPM(const std::string &name) {
  std::string path = std::string(outDir) + "/" + name + ".ppm";
  FILE *f = fopen(path.c_str(), "wb");
  fprintf(f, "P6\n%d %d\n255\n", simW, simH);
  for (int i = 0; i < simW * simH; i++) {
    uint16_t c = simFB[i];
    unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

bool simTouched() {
  if (stepIdx >= script.size()) {
    if (nowMs - phaseStart > gapMs) { fprintf(stderr, "script done at %.0f ms\n", nowMs.load()); _Exit((fflush(nullptr), 0)); }
    return false;
  }
  Step &s = script[stepIdx];
  if (!pressing) {
    if (nowMs - phaseStart > gapMs) {
      if (!s.shot.empty()) savePPM(s.shot);
      pressing = true; phaseStart = nowMs;
    }
    return false;
  }
  if (nowMs - phaseStart > s.holdMs) { pressing = false; phaseStart = nowMs; stepIdx++; return false; }
  return true;
}
TS_Point simPoint() {
  Step &s = script[stepIdx];
  int lx = s.x, ly = s.y;
  TS_Point p;
  p.x = 200 + lx * (3750 - 200) / 319; p.y = 240 + ly * (3800 - 240) / 239; p.z = 1000;
  if (getenv("SIMSWAP")) { int16_t t = 4095 - p.x; p.x = p.y; p.y = t; }  // test rotated/inverted panels
  return p;
}

#ifdef SIM_KNOB
// Knob board (SuperMini S3): script lines are "R n shot" (turn n detents),
// "P ms shot" (press the knob for ms) or "B ms shot" (press BACK for ms).
struct KStep { char op; int val; std::string shot; };
static std::vector<KStep> kscript;
static bool kReady() {
  if (stepIdx >= kscript.size()) {
    if (nowMs - phaseStart > gapMs) { fprintf(stderr, "script done at %.0f ms\n", nowMs.load()); _Exit((fflush(nullptr), 0)); }
    return false;
  }
  return true;
}
int simKnobDelta() {
  if (!kReady()) return 0;
  KStep &s = kscript[stepIdx];
  if (s.op != 'R' || nowMs - phaseStart <= gapMs) return 0;
  if (!s.shot.empty()) savePPM(s.shot);
  stepIdx++; phaseStart = nowMs;
  return s.val;
}
static bool simButton(char op) {
  if (!kReady()) return false;
  KStep &s = kscript[stepIdx];
  if (s.op != op) return false;
  if (!pressing) {
    if (nowMs - phaseStart > gapMs) {
      if (!s.shot.empty()) savePPM(s.shot);
      pressing = true; phaseStart = nowMs;
    }
    return false;
  }
  if (nowMs - phaseStart > s.val) { pressing = false; phaseStart = nowMs; stepIdx++; return false; }
  return true;
}
bool simKnobDown() { return simButton('P'); }
bool simBackDown() { return simButton('B'); }
#endif
void neopixelWrite(int, int, int, int) {}

// JPEG stand-in: decode the real card with PIL beforehand is overkill; draw a
// cream card with a dark frame so layout and flipping can be checked.
#include "TJpg_Decoder.h"
TJpg_Decoder TJpgDec;
int TJpg_Decoder::drawJpg(int x, int y, const uint8_t *, uint32_t) {
  static uint16_t blk[16 * 16];
  for (int by = 0; by < 320; by += 16) for (int bx = 0; bx < 186; bx += 16) {
    for (int i = 0; i < 256; i++) { int px = bx + i % 16, py = by + i / 16; blk[i] = (px < 6 || px > 179 || py < 6 || py > 313) ? 0x2104 : (py < 160 ? 0xEF5D : 0xC618); }
    if (cb) cb(x + bx, y + by, 16, 16, blk);
  }
  return 0;
}

void setup();
void loop();

int main(int argc, char **argv) {
  // usage: sim outdir gapMs epoch [prefsfile] < script   (script lines: x y holdMs shotname|-)
  outDir = argv[1]; gapMs = atoi(argv[2]);
  time_t epoch = atol(argv[3]);
  if (epoch) { clockBase = epoch; clockSetAt = 0; }
  if (argc > 4) { FILE *f = fopen(argv[4], "r"); char k[128], v[128]; while (fscanf(f, "%127s %127[^\n]", k, v) == 2) simPrefs[k] = v; fclose(f); }
  int x, y, h; char name[128];
#ifdef SIM_KNOB
  char op[8];
  while (scanf("%7s %d %127s", op, &h, name) == 3) kscript.push_back({op[0], h, name[0] == '-' ? "" : name});
  (void)x; (void)y;
#else
  while (scanf("%d %d %d %127s", &x, &y, &h, name) == 4) script.push_back({x, y, name[0] == '-' ? "" : name, h});
#endif
  setup();
  for (;;) loop();
}
