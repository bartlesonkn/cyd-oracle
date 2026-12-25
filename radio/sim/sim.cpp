// PC simulator: runs the firmware with scripted taps and saves screenshots.
#include "Arduino.h"
#include "TFT_eSPI.h"
#include "XPT2046_Touchscreen.h"
#include "Preferences.h"
#include "WiFi.h"
#include "../simfont.h"
#include <map>
#include <vector>
#include <string>

uint16_t simFB[320 * 320];
int simW = 240, simH = 320;
std::map<std::string, std::string> simPrefs;
SerialClass Serial;
WiFiClass WiFi;

static double nowMs = 0;
uint32_t millis() { nowMs += 0.05; return (uint32_t)nowMs; }
void delay(uint32_t ms) { nowMs += ms; }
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
    if (nowMs - phaseStart > gapMs) { fprintf(stderr, "script done at %.0f ms\n", nowMs); exit(0); }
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

// Stands in for the network and sound tasks.
#include "../src/player.h"
static PlayInfo pi_;
static double startedAt = 0;
bool playerBegin() { return true; }
void playerPlay(const String &) { pi_ = PlayInfo(); pi_.state = ST_CONNECTING; startedAt = nowMs; }
void playerTone(Tone t) { static const int hz[] = {0, 200, 440, 1000, 3000, 1875, 784}; pi_ = PlayInfo(); pi_.state = ST_TONE; pi_.toneHz = hz[t]; }
void playerStop() { pi_ = PlayInfo(); }
void playerVolume(int) {}
PlayInfo playerInfo() {
  if (pi_.state == ST_CONNECTING || pi_.state == ST_BUFFERING) {
    if (!WiFi.up) pi_.state = ST_NO_WIFI;
    else if (getenv("SIMFAIL")) { pi_.state = ST_RETRY; pi_.error = "Can't reach station"; }
    else if (nowMs - startedAt > 1500) { pi_.state = ST_PLAYING; pi_.kbps = 128; pi_.title = "Zero 7 - In The Waiting Line"; }
    else if (nowMs - startedAt > 500) { pi_.state = ST_BUFFERING; pi_.bufferPct = 43; }
  }
  return pi_;
}
float playerLevel() { return pi_.state == ST_PLAYING ? 0.1f + 0.8f * fabsf(sinf(nowMs / 170) * sinf(nowMs / 610)) : 0; }
int stationSearch(const String &, FoundStation *o, int) {
  static const char *n[] = {"101 SMOOTH JAZZ", "Jazz Radio Soul", "Jazz24 - KNKX Seattle, Washington", "Radio Swiss Jazz"};
  for (int i = 0; i < 4; i++) { o[i].name = n[i]; o[i].url = String("http://x/") + i; }
  return 4;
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
  while (scanf("%d %d %d %127s", &x, &y, &h, name) == 4) script.push_back({x, y, name[0] == '-' ? "" : name, h});
  setup();
  for (;;) loop();
}
