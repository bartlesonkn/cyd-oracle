// ESP32-S3 music player  //  cyber edition
//
// Plays MP3, M4A/AAC, FLAC, OGG Vorbis, Opus and WAV from the SD card, plays internet radio
// (your own list plus every station on radio-browser.info), and records radio to the SD card
// split per track, with the title and artist saved in the file name, an ID3 tag and a track list.
//
// Controls (EC11 encoder + K0 key):
//   Everywhere:   turn = move, PUSH = select, K0 = back
//   Home:         hold PUSH on the Now Playing card = stop
//   Now playing:  turn = volume
//     music:      PUSH = pause / play, hold PUSH = next track, hold K0 = previous track
//     radio:      PUSH = start / stop recording, hold PUSH = next station, hold K0 = previous station
//   Station list: PUSH = play, hold PUSH = add to / remove from My Stations
//   WiFi:         PUSH = join, hold PUSH = forget a saved network
//   Keyboard:     PUSH = type, K0 = delete, hold PUSH = done, hold K0 = cancel

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <U8g2lib.h>   // fonts (extended Latin); Arduino_GFX enables u8g2 fonts when this is present
#include <SD.h>
#include <WiFi.h>
#include <algorithm>
#include <vector>
#include "pins.h"
#include "storage.h"
#include "player.h"
#include "recorder.h"
#include "radiodir.h"

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

// ================================================================ display
static const int W = 240, H = 320;
Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCLK, PIN_TFT_MOSI,
                                            GFX_NOT_DEFINED, FSPI);
// RES tied to 3.3V (software reset). This panel needs colour inversion off (ips = false).
Arduino_ST7789 *panel = new Arduino_ST7789(bus, GFX_NOT_DEFINED, 0, false /* ips */, W, H);
Arduino_Canvas *gfx = new Arduino_Canvas(W, H, panel);

// ================================================================ cyber theme
#define F_TINY u8g2_font_t0_11_te
#define F_SMALL u8g2_font_t0_12_te
#define F_SMALLB u8g2_font_t0_12b_te
#define F_ITEM u8g2_font_t0_14_te
#define F_ITEMB u8g2_font_t0_14b_te
#define F_TITLE u8g2_font_t0_17b_te
#define F_BIG u8g2_font_t0_22b_te

struct RGB { uint8_t r, g, b; };
static const RGB N_CYAN = {0, 240, 255}, N_MAGENTA = {255, 40, 190}, N_YELLOW = {250, 230, 40},
                 N_GREEN = {60, 255, 150}, N_RED = {255, 50, 80}, N_VIOLET = {160, 90, 255}, N_ORANGE = {255, 150, 20};
static const uint16_t C_BG = RGB565(3, 4, 10);
static const uint16_t C_GRID = RGB565(10, 22, 34);
static const uint16_t C_PANEL = RGB565(9, 14, 26);
static const uint16_t C_PANEL2 = RGB565(18, 26, 44);
static const uint16_t C_TEXT = RGB565(225, 250, 255);
static const uint16_t C_SOFT = RGB565(150, 200, 215);
static const uint16_t C_DIM = RGB565(80, 120, 140);
static const uint16_t C_REC = RGB565(255, 40, 70);
static const uint16_t C_OK = RGB565(60, 255, 150);
static const uint16_t C_WARN = RGB565(250, 230, 40);

uint16_t c565(RGB c) { return RGB565(c.r, c.g, c.b); }
RGB mix(RGB a, RGB b, float t) {
  return {(uint8_t)(a.r + (b.r - a.r) * t), (uint8_t)(a.g + (b.g - a.g) * t), (uint8_t)(a.b + (b.b - a.b) * t)};
}
RGB dark(RGB c, float k) { return {(uint8_t)(c.r * k), (uint8_t)(c.g * k), (uint8_t)(c.b * k)}; }

RGB colorFor(const char *s) {   // stable neon colour per title / station
  static const RGB pal[] = {N_CYAN, N_MAGENTA, N_YELLOW, N_GREEN, N_VIOLET, N_ORANGE};
  uint32_t h = 5381;
  while (*s) h = h * 33 + (uint8_t)*s++;
  return pal[h % 6];
}

// Panel with the top-left and bottom-right corners cut off
void fillCut(int x, int y, int w, int h, int cut, uint16_t c) {
  gfx->fillRect(x + cut, y, w - cut, h - cut, c);
  gfx->fillRect(x, y + cut, cut, h - cut, c);
  gfx->fillRect(x + cut, y + h - cut, w - 2 * cut, cut, c);
  gfx->fillTriangle(x, y + cut, x + cut, y, x + cut, y + cut, c);
  gfx->fillTriangle(x + w - cut, y + h - cut, x + w - 1, y + h - cut, x + w - cut, y + h - 1, c);
}
void drawCut(int x, int y, int w, int h, int cut, uint16_t c) {
  int r = x + w - 1, b = y + h - 1;
  gfx->drawLine(x + cut, y, r, y, c);
  gfx->drawLine(r, y, r, b - cut, c);
  gfx->drawLine(r, b - cut, r - cut, b, c);
  gfx->drawLine(r - cut, b, x, b, c);
  gfx->drawLine(x, b, x, y + cut, c);
  gfx->drawLine(x, y + cut, x + cut, y, c);
}
// Neon frame: bright line + faint glow line outside it
void neonCut(int x, int y, int w, int h, int cut, RGB c) {
  drawCut(x - 1, y - 1, w + 2, h + 2, cut + 1, c565(dark(c, 0.35f)));
  drawCut(x, y, w, h, cut, c565(c));
}

// ================================================================ input
volatile int32_t encSteps = 0;
volatile uint8_t encState = 0;

void IRAM_ATTR encISR() {
  static const int8_t table[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t s = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  encState = ((encState << 2) | s) & 0x0F;
  encSteps += table[encState];
}

int takeEncoder() {   // clicks since last call (4 steps per click)
  static int32_t last = 0;
  int32_t now = encSteps / 4;
  int d = now - last;
  last = now;
  return d;
}

struct Key {
  uint8_t pin;
  bool down = false, lastRaw = false, longFired = false;
  bool shortEvent = false, longEvent = false;
  uint32_t changedAt = 0, pressedAt = 0;
};
Key keyPush{PIN_ENC_PUSH}, keyBack{PIN_KEY_K0};

void pollKey(Key &k) {
  uint32_t now = millis();
  bool raw = digitalRead(k.pin) == LOW;
  if (raw != k.lastRaw) { k.lastRaw = raw; k.changedAt = now; }
  if (now - k.changedAt > 25 && raw != k.down) {
    k.down = raw;
    if (raw) { k.pressedAt = now; k.longFired = false; }
    else if (!k.longFired) k.shortEvent = true;
  }
  if (k.down && !k.longFired && now - k.pressedAt > 600) { k.longFired = true; k.longEvent = true; }
}
bool takeShort(Key &k) { bool e = k.shortEvent; k.shortEvent = false; return e; }
bool takeLong(Key &k) { bool e = k.longEvent; k.longEvent = false; return e; }

// ================================================================ battery / backlight
float battVolts = 0;
uint32_t lowBattSince = 0;

void readBattery() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_BATT);
  float v = (mv / 16) * BATT_DIVIDER / 1000.0f;
  battVolts = battVolts == 0 ? v : battVolts * 0.9f + v * 0.1f;
}

int battPercent() {
  static const float pts[][2] = {{4.20f, 100}, {4.10f, 90}, {4.00f, 80}, {3.90f, 65}, {3.80f, 50},
                                 {3.70f, 30},  {3.60f, 15}, {3.50f, 7},  {3.40f, 3},  {3.30f, 0}};
  float v = battVolts;
  if (v >= pts[0][0]) return 100;
  for (int i = 1; i < 10; i++)
    if (v >= pts[i][0])
      return pts[i][1] + (v - pts[i][0]) / (pts[i - 1][0] - pts[i][0]) * (pts[i - 1][1] - pts[i][1]);
  return 0;
}

bool usbPowered() { return battVolts > 4.35f || battVolts < 2.5f; }   // no battery / charging rail

void setBacklight(uint8_t percent) { ledcWrite(PIN_TFT_BL, percent * 255 / 100); }

// ================================================================ text helpers
int textWidth(const char *s) {
  int16_t x1, y1;
  uint16_t w, h;
  gfx->getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
  return w;
}

String fit(const char *s, int maxW) {   // cut a UTF-8 string to maxW pixels, adding "..."
  if (textWidth(s) <= maxW) return s;
  String t(s);
  while (t.length() > 0) {
    int n = t.length() - 1;
    while (n > 0 && ((uint8_t)t[n] & 0xC0) == 0x80) n--;
    t.remove(n);
    String test = t + "..";
    if (textWidth(test.c_str()) <= maxW) return test;
  }
  return "..";
}

String upper(const String &s) {
  String u = s;
  u.toUpperCase();
  return u;
}

void text(const char *s, int x, int baseline, const uint8_t *font, uint16_t color, int maxW = W) {
  gfx->setFont(font);
  gfx->setTextColor(color);
  String f = fit(s, maxW);
  gfx->setCursor(x, baseline);
  gfx->print(f);
}

int textRight(const char *s, int xRight, int baseline, const uint8_t *font, uint16_t color) {
  gfx->setFont(font);
  int w = textWidth(s);
  gfx->setTextColor(color);
  gfx->setCursor(xRight - w, baseline);
  gfx->print(s);
  return w;
}

void textCenter(const char *s, int baseline, const uint8_t *font, uint16_t color, int maxW = W - 20, int cx = W / 2) {
  gfx->setFont(font);
  String f = fit(s, maxW);
  int w = textWidth(f.c_str());
  gfx->setTextColor(color);
  gfx->setCursor(cx - w / 2, baseline);
  gfx->print(f);
}

// Long text scrolls sideways (pausing at the start), short text is centred.
void textMarquee(const char *s, int baseline, const uint8_t *font, uint16_t color, uint32_t startMs) {
  gfx->setFont(font);
  int w = textWidth(s), avail = W - 24;
  gfx->setTextColor(color);
  if (w <= avail) { gfx->setCursor((W - w) / 2, baseline); gfx->print(s); return; }
  int gap = 50, cycle = w + gap;
  int32_t t = (int32_t)(millis() - startMs) - 1500;
  int off = t <= 0 ? 0 : (t / 30) % cycle;
  gfx->setCursor(12 - off, baseline);
  gfx->print(s);
  gfx->setCursor(12 - off + cycle, baseline);
  gfx->print(s);
}

String mmss(uint32_t sec) {
  char b[16];
  if (sec >= 3600) snprintf(b, sizeof b, "%u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60);
  else snprintf(b, sizeof b, "%02u:%02u", sec / 60, sec % 60);
  return b;
}

// ================================================================ icons (neon line style)
void iconNote(int cx, int cy, int s, uint16_t c) {
  int r = s / 5;
  gfx->fillCircle(cx - s / 4, cy + s / 3, r, c);
  gfx->fillCircle(cx + s / 4 + 1, cy + s / 4, r, c);
  gfx->fillRect(cx - s / 4 + r - 2, cy - s / 2, 3, s / 3 + s / 2, c);
  gfx->fillRect(cx + s / 4 + r - 1, cy - s / 2 + 3, 3, s / 4 + s / 2 - 3, c);
  for (int i = 0; i < 4; i++) gfx->drawLine(cx - s / 4 + r - 2, cy - s / 2 + i, cx + s / 4 + r + 1, cy - s / 2 + 3 + i, c);
}

void iconRadioWaves(int cx, int cy, int s, uint16_t c) {   // antenna with waves
  gfx->fillCircle(cx, cy, s / 8 + 1, c);
  for (int i = 1; i <= 3; i++) {
    int r = i * s / 6 + 3;
    gfx->fillArc(cx, cy, r, r - 2, 300, 359.9, c);
    gfx->fillArc(cx, cy, r, r - 2, 0, 60, c);
    gfx->fillArc(cx, cy, r, r - 2, 120, 240, c);
  }
  gfx->fillTriangle(cx, cy, cx - s / 5, cy + s / 2, cx + s / 5, cy + s / 2, c);
}

void iconRec(int cx, int cy, int s, uint16_t c) {
  gfx->drawCircle(cx, cy, s / 2, c);
  gfx->drawCircle(cx, cy, s / 2 - 1, c);
  gfx->fillCircle(cx, cy, s / 3, c);
}

void iconChip(int cx, int cy, int s, uint16_t c, uint16_t bg) {   // settings = a CPU chip
  int h = s / 2;
  gfx->fillRect(cx - h + 3, cy - h + 3, s - 6, s - 6, c);
  gfx->fillRect(cx - h + 7, cy - h + 7, s - 14, s - 14, bg);
  gfx->drawRect(cx - h + 10, cy - h + 10, s - 20, s - 20, c);
  for (int i = 0; i < 4; i++) {
    int o = -h + 7 + i * (s - 14) / 3;
    gfx->fillRect(cx + o - 1, cy - h, 3, 3, c);
    gfx->fillRect(cx + o - 1, cy + h - 3, 3, 3, c);
    gfx->fillRect(cx - h, cy + o - 1, 3, 3, c);
    gfx->fillRect(cx + h - 3, cy + o - 1, 3, 3, c);
  }
}

void iconFolder(int x, int y, int s, uint16_t c) {   // x,y top-left, outline style
  gfx->drawLine(x, y, x + s * 2 / 5, y, c);
  gfx->drawLine(x + s * 2 / 5, y, x + s / 2, y + s / 6, c);
  gfx->drawRect(x, y + s / 6, s, s * 2 / 3, c);
  gfx->drawRect(x + 1, y + s / 6 + 1, s - 2, s * 2 / 3 - 2, c);
}

void iconWifi(int cx, int cy, int s, int bars, uint16_t on, uint16_t off) {   // cy = bottom dot
  gfx->fillCircle(cx, cy, 2, bars > 0 ? on : off);
  for (int i = 1; i <= 3; i++) {
    int r = i * s / 3;
    gfx->fillArc(cx, cy, r, r - 2, 225, 315, bars > i ? on : off);
  }
}

void iconLock(int x, int y, uint16_t c) {
  gfx->drawRoundRect(x + 1, y, 6, 7, 3, c);
  gfx->fillRect(x, y + 4, 8, 6, c);
}

void iconStar(int cx, int cy, int r, uint16_t c) {
  float pts[10][2];
  for (int i = 0; i < 10; i++) {
    float a = -PI / 2 + i * PI / 5, rr = i % 2 ? r * 0.45f : r;
    pts[i][0] = cx + rr * cosf(a);
    pts[i][1] = cy + rr * sinf(a);
  }
  for (int i = 0; i < 10; i++) gfx->fillTriangle(cx, cy, pts[i][0], pts[i][1], pts[(i + 1) % 10][0], pts[(i + 1) % 10][1], c);
}

void iconSearch(int cx, int cy, int s, uint16_t c) {
  gfx->drawCircle(cx - 2, cy - 2, s / 3, c);
  gfx->drawCircle(cx - 2, cy - 2, s / 3 - 1, c);
  for (int i = 0; i < 3; i++) gfx->drawLine(cx + s / 5 + i - 1, cy + s / 5, cx + s / 2 + i - 1, cy + s / 2, c);
}

void iconGlobe(int cx, int cy, int s, uint16_t c) {
  gfx->drawCircle(cx, cy, s / 2, c);
  gfx->drawEllipse(cx, cy, s / 5, s / 2, c);
  gfx->drawFastHLine(cx - s / 2, cy, s, c);
  gfx->drawFastHLine(cx - s / 2 + 3, cy - s / 4, s - 6, c);
  gfx->drawFastHLine(cx - s / 2 + 3, cy + s / 4, s - 6, c);
}

void iconTag(int cx, int cy, int s, uint16_t c) {   // genre = equalizer bars
  for (int i = 0; i < 4; i++) {
    int h = s / 3 + ((i * 7) % 4) * s / 6;
    gfx->fillRect(cx - s / 2 + i * (s / 4) + 1, cy + s / 2 - h, s / 4 - 2, h, c);
  }
}

void iconFire(int cx, int cy, int s, uint16_t c) {   // top stations
  gfx->fillTriangle(cx, cy - s / 2, cx - s / 3, cy + s / 4, cx + s / 3, cy + s / 4, c);
  gfx->fillCircle(cx, cy + s / 5, s / 3, c);
  gfx->fillCircle(cx, cy + s / 4, s / 7, C_BG);
}

void iconPlay(int cx, int cy, int s, uint16_t c) { gfx->fillTriangle(cx - s / 3, cy - s / 2, cx - s / 3, cy + s / 2, cx + s / 2, cy, c); }
void iconPause(int cx, int cy, int s, uint16_t c) {
  gfx->fillRect(cx - s / 2, cy - s / 2, s / 3, s, c);
  gfx->fillRect(cx + s / 6, cy - s / 2, s / 3, s, c);
}
void iconSkip(int cx, int cy, int s, bool fwd, uint16_t c) {
  int d = fwd ? 1 : -1;
  gfx->fillTriangle(cx - d * s / 2, cy - s / 3, cx - d * s / 2, cy + s / 3, cx, cy, c);
  gfx->fillTriangle(cx, cy - s / 3, cx, cy + s / 3, cx + d * s / 2, cy, c);
  gfx->fillRect(fwd ? cx + s / 2 : cx - s / 2 - 2, cy - s / 3, 3, s * 2 / 3 + 1, c);
}

// ================================================================ app state
enum class Screen { Home, Browser, Radio, Stations, Categories, Now, Settings, Wifi, Keyboard, About };
Screen screen = Screen::Home;
bool dirty = true;
uint32_t lastInput = 0;
bool asleep = false;
String toastMsg;
uint32_t toastUntil = 0;
uint32_t volumeShownAt = 0;
uint32_t titleStartMs = 0;
uint32_t lastPlayerVersion = 0;

void toast(const String &m) {
  toastMsg = m;
  toastUntil = millis() + 2500;
  dirty = true;
  Serial.println("toast: " + m);
}

struct ListPos { int sel = 0, top = 0; };

// home
ListPos homePos;
// file browser
struct Entry { String name; bool dir; };
std::vector<Entry> entries;
String curDir = "/";
String browseRoot = "/";
ListPos browsePos;
// music playlist
std::vector<String> playlist;
std::vector<int> order;
int orderPos = 0;
// radio
ListPos radioMenuPos;
std::vector<DirStation> listStations;   // the station list on screen
String listTitle;
bool listIsMine = false;
bool listWaiting = false;               // waiting for the directory
ListPos stationsPos;
Screen stationsBack = Screen::Radio;
std::vector<DirCategory> cats;
bool catsAreCountries = false;
bool catsWaiting = false;
ListPos catsPos;
std::vector<Station> nowList;           // stations next / previous step through
int nowIdx = -1;
bool pendingRadio = false;              // waiting for WiFi before tuning in
// settings
ListPos setPos;
bool editing = false;
uint32_t settingsDirtyAt = 0;
// wifi
ListPos wifiPos;
std::vector<ScanResult> scan;
bool wifiWasConnecting = false;
String joiningSsid;
// keyboard
enum class KbFor { WifiPassword, Search };
KbFor kbFor = KbFor::WifiPassword;
String kbSsid, kbText;
int kbSel = 0, kbSet = 0;

// ================================================================ browser / playlist
void loadDir(const String &dir) {
  entries.clear();
  curDir = dir;
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) { toast("Can't open " + dir); return; }
  File f;
  while ((f = d.openNextFile())) {
    String n = f.name();
    bool skip = n.startsWith(".") || n == "System Volume Information";
    if (!skip && f.isDirectory()) entries.push_back({n, true});
    else if (!skip && isAudioFile(n.c_str())) entries.push_back({n, false});
    f.close();
  }
  d.close();
  std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
    if (a.dir != b.dir) return a.dir;
    return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
  });
  browsePos = ListPos();
  dirty = true;
}

String joinPath(const String &dir, const String &name) { return dir.endsWith("/") ? dir + name : dir + "/" + name; }
String parentDir(const String &dir) {
  int s = dir.lastIndexOf('/');
  return s <= 0 ? "/" : dir.substring(0, s);
}

void buildOrder(int first) {
  order.clear();
  for (int i = 0; i < (int)playlist.size(); i++) order.push_back(i);
  if (settings.shuffle) {
    for (int i = order.size() - 1; i > 0; i--) std::swap(order[i], order[esp_random() % (i + 1)]);
    auto it = std::find(order.begin(), order.end(), first);
    std::swap(*order.begin(), *it);
    orderPos = 0;
  } else {
    orderPos = first;
  }
}

void playCurrent() {
  if (!order.empty()) playerPlayFile(playlist[order[orderPos]].c_str());
}

void nextTrack(int dir, bool fromEof) {
  if (order.empty()) return;
  int n = orderPos + dir;
  if (n >= (int)order.size()) {
    if (!settings.repeatAll && fromEof) { playerStop(); toast("End of playlist"); return; }
    n = 0;
  }
  if (n < 0) n = order.size() - 1;
  orderPos = n;
  playCurrent();
}

void openEntry() {
  if (entries.empty()) return;
  Entry &e = entries[browsePos.sel];
  if (e.dir) { loadDir(joinPath(curDir, e.name)); return; }
  if (recorderActive()) recorderStop();
  playlist.clear();
  int first = 0;
  for (auto &x : entries)
    if (!x.dir) {
      if (&x == &e) first = playlist.size();
      playlist.push_back(joinPath(curDir, x.name));
    }
  buildOrder(first);
  nowList.clear();
  nowIdx = -1;
  pendingRadio = false;
  playCurrent();
  screen = Screen::Now;
}

// ================================================================ radio / wifi
void openWifiScreen() {
  screen = Screen::Wifi;
  wifiPos = ListPos();
  scan.clear();
  wifiScanStart();
}

void openKeyboard(KbFor purpose, const String &label) {
  kbFor = purpose;
  kbSsid = label;
  kbText = "";
  kbSel = 0;
  kbSet = 0;
  screen = Screen::Keyboard;
}

void showMyStations() {
  listStations.clear();
  for (auto &s : stations) listStations.push_back({s, ""});
  listTitle = "My stations";
  listIsMine = true;
  listWaiting = false;
  stationsPos = ListPos();
  stationsBack = Screen::Radio;
  screen = Screen::Stations;
}

void showDirStations(DirQuery q, const String &arg, const String &title, Screen back) {
  if (!wifiConnected()) {
    if (wifiNets.empty()) { toast("Set up WiFi first"); openWifiScreen(); return; }
    wifiStart();
    toast("Connecting to WiFi...");
    return;
  }
  listStations.clear();
  listTitle = title;
  listIsMine = false;
  listWaiting = true;
  stationsPos = ListPos();
  stationsBack = back;
  dirFetch(q, arg);
  screen = Screen::Stations;
}

void showCategories(bool countries) {
  if (!wifiConnected()) {
    if (wifiNets.empty()) { toast("Set up WiFi first"); openWifiScreen(); return; }
    wifiStart();
    toast("Connecting to WiFi...");
    return;
  }
  cats.clear();
  catsAreCountries = countries;
  catsWaiting = true;
  catsPos = ListPos();
  dirFetch(countries ? DirQuery::CountryList : DirQuery::TagList);
  screen = Screen::Categories;
}

void tuneNow() {
  if (nowIdx < 0 || nowIdx >= (int)nowList.size()) return;
  if (recorderActive()) recorderStop();
  order.clear();
  Station &s = nowList[nowIdx];
  if (!wifiConnected()) {
    if (wifiNets.empty()) { toast("Set up WiFi first"); openWifiScreen(); return; }
    pendingRadio = true;
    wifiStart();
  } else {
    pendingRadio = false;
    playerPlayUrl(s.url.c_str(), s.name.c_str());
  }
  titleStartMs = millis();
  screen = Screen::Now;
}

void playFromList(int i) {
  nowList.clear();
  for (auto &d : listStations) nowList.push_back(d.st);
  nowIdx = i;
  tuneNow();
}

void stepStation(int d) {
  if (nowList.empty()) return;
  nowIdx = ((nowIdx + d) % (int)nowList.size() + nowList.size()) % nowList.size();
  tuneNow();
}

// ================================================================ common drawing
void drawGridBg(RGB accent) {
  gfx->fillScreen(C_BG);
  for (int y = 28; y < H; y += 16) gfx->drawFastHLine(0, y, W, C_GRID);
  for (int x = 8; x < W; x += 16) gfx->drawFastVLine(x, 28, H - 28, C_GRID);
  // accent glow along the top
  for (int i = 0; i < 26; i++) gfx->drawFastHLine(0, i, W, c565(mix({3, 4, 10}, dark(accent, 0.22f), 1.0f - i / 26.0f)));
}

void drawStatusIcons(int xRight) {
  int x = xRight;
  int pct = battPercent();
  bool usb = usbPowered();
  uint16_t bc = usb ? c565(N_CYAN) : pct < 15 ? C_REC : pct < 35 ? C_WARN : C_OK;
  x -= 24;
  gfx->drawRect(x, 7, 21, 11, bc);
  gfx->fillRect(x + 21, 10, 2, 5, bc);
  if (usb) {
    gfx->fillTriangle(x + 12, 8, x + 7, 13, x + 11, 13, bc);
    gfx->fillTriangle(x + 10, 17, x + 15, 12, x + 11, 12, bc);
  } else {
    for (int i = 0; i < 4; i++)
      if (pct > i * 25) gfx->fillRect(x + 2 + i * 5, 9, 4, 7, bc);
    char b[8];
    snprintf(b, sizeof b, "%d%%", pct);
    x -= textRight(b, x - 3, 17, F_TINY, C_SOFT) + 5;
  }
  if (wifiConnected() || wifiConnecting()) {
    x -= 15;
    int bars = wifiConnected() ? (WiFi.RSSI() > -60 ? 4 : WiFi.RSSI() > -70 ? 3 : 2) : (millis() / 300) % 5;
    iconWifi(x + 6, 18, 12, bars, c565(N_CYAN), RGB565(20, 50, 60));
  }
  if (recorderActive()) {
    x -= 13;
    gfx->fillCircle(x + 5, 12, 4, (millis() / 500) % 2 ? C_REC : RGB565(90, 10, 20));
  }
}

void drawHeader(const char *title, RGB accent) {
  String t = "> " + upper(title);
  text(t.c_str(), 6, 17, F_ITEMB, c565(accent), 140);
  if ((millis() / 530) % 2) {   // blinking block cursor
    gfx->setFont(F_ITEMB);
    int w = textWidth(fit(t.c_str(), 140).c_str());
    gfx->fillRect(8 + w, 6, 7, 12, c565(accent));
  }
  drawStatusIcons(W - 4);
  // header rule with a notch
  gfx->drawFastHLine(0, 25, W, c565(dark(accent, 0.5f)));
  gfx->fillRect(0, 24, 60, 3, c565(accent));
  gfx->drawLine(60, 24, 64, 26, c565(accent));
}

// Bottom key hints: [KEY] action
void drawHints(std::initializer_list<std::pair<const char *, const char *>> hints) {
  int x = 4, y = H - 18;
  gfx->drawFastHLine(0, y - 4, W, C_GRID);
  for (auto &h : hints) {
    gfx->setFont(F_TINY);
    int kw = textWidth(h.first) + 6, aw = textWidth(h.second);
    if (x + kw + aw + 6 > W) break;
    gfx->drawRect(x, y, kw, 13, c565(N_CYAN));
    text(h.first, x + 3, y + 10, F_TINY, c565(N_CYAN));
    text(h.second, x + kw + 3, y + 10, F_TINY, C_DIM);
    x += kw + aw + 10;
  }
}

const int ROW_H = 32, LIST_TOP = 32, LIST_BOTTOM = H - 26;

void drawRow(int y, bool sel, RGB accent) {
  if (sel) {
    fillCut(6, y + 1, W - 16, ROW_H - 4, 7, c565(dark(accent, 0.28f)));
    neonCut(6, y + 1, W - 16, ROW_H - 4, 7, accent);
    gfx->fillRect(6, y + 8, 3, ROW_H - 18, c565(accent));
  } else {
    fillCut(6, y + 1, W - 16, ROW_H - 4, 7, C_PANEL);
    drawCut(6, y + 1, W - 16, ROW_H - 4, 7, C_PANEL2);
  }
}

void drawList(ListPos &p, int count, RGB accent, std::function<void(int, int, bool)> rowFn, int top = LIST_TOP) {
  int rows = (LIST_BOTTOM - top) / ROW_H;
  if (p.sel < p.top) p.top = p.sel;
  if (p.sel >= p.top + rows) p.top = p.sel - rows + 1;
  if (p.top > max(0, count - rows)) p.top = max(0, count - rows);
  for (int r = 0; r < rows && p.top + r < count; r++) {
    int i = p.top + r, y = top + r * ROW_H;
    drawRow(y, i == p.sel, accent);
    rowFn(i, y + ROW_H / 2 - 1, i == p.sel);   // vertical centre of the row
  }
  if (count > rows) {
    int trackH = LIST_BOTTOM - top - 4;
    int barH = max(14, trackH * rows / count);
    int barY = top + 2 + (trackH - barH) * p.top / max(1, count - rows);
    gfx->drawFastVLine(W - 5, top + 2, trackH, C_PANEL2);
    gfx->fillRect(W - 6, barY, 3, barH, c565(accent));
  }
}

void drawEmpty(const char *title, const char *line1, const char *line2, RGB accent) {
  fillCut(14, 96, W - 28, 110, 12, C_PANEL);
  neonCut(14, 96, W - 28, 110, 12, accent);
  textCenter(upper(title).c_str(), 132, F_ITEMB, c565(accent));
  textCenter(line1, 162, F_SMALL, C_SOFT);
  textCenter(line2, 180, F_SMALL, C_SOFT);
}

void drawLoading(const char *what, RGB accent) {
  fillCut(30, 120, W - 60, 70, 10, C_PANEL);
  neonCut(30, 120, W - 60, 70, 10, accent);
  float a = fmodf(millis() / 2.5f, 360);
  gfx->fillArc(W / 2, 146, 12, 9, a, fmodf(a + 100, 360), c565(accent));
  gfx->fillArc(W / 2, 146, 12, 9, fmodf(a + 180, 360), fmodf(a + 280, 360), c565(dark(accent, 0.5f)));
  textCenter(what, 180, F_SMALL, C_SOFT);
}

void drawEqualizer(int x, int y, int w, int h, RGB c, const uint8_t *bands, bool live) {   // y = bottom
  int bars = 6, bw = w / bars - 1;
  for (int i = 0; i < bars; i++) {
    float v = live ? (bands ? bands[1 + i * 2] / 255.0f : 0.4f + 0.6f * fabsf(sinf(millis() / 180.0f * (0.7f + i * 0.23f) + i))) : 0.15f;
    int bh = max(2, (int)(h * v));
    for (int yy = 0; yy < bh; yy += 3) gfx->fillRect(x + i * (bw + 1), y - yy - 2, bw, 2, c565(mix(c, N_MAGENTA, (float)yy / h)));
  }
}

// ================================================================ home
bool homeHasNow() {
  PlayerState ps = playerGet();
  return ps.mode != PlayMode::Idle || pendingRadio;
}

void drawHome() {
  drawGridBg(N_CYAN);
  drawHeader("Music_Player", N_CYAN);
  bool hasNow = homeHasNow();
  homePos.sel = constrain(homePos.sel, 0, hasNow ? 4 : 3);
  int top = 32;

  if (hasNow) {
    PlayerState ps = playerGet();
    bool radio = ps.mode == PlayMode::Radio || pendingRadio;
    bool sel = homePos.sel == 0;
    RGB accent = radio ? N_CYAN : N_MAGENTA;
    fillCut(8, top, W - 16, 60, 10, sel ? c565(dark(accent, 0.25f)) : C_PANEL);
    if (sel) neonCut(8, top, W - 16, 60, 10, accent);
    else drawCut(8, top, W - 16, 60, 10, C_PANEL2);
    drawEqualizer(18, top + 48, 36, 34, accent, ps.spectrum, ps.running && !ps.paused);
    String t = radio ? String(ps.station[0] ? ps.station : "Radio") : String(ps.title[0] ? ps.title : "Now playing");
    String sub = radio ? String(ps.streamTitle[0] ? ps.streamTitle : (ps.connecting || pendingRadio ? "Connecting..." : "Live"))
                       : String(ps.artist[0] ? ps.artist : (ps.paused ? "Paused" : "Playing"));
    text(radio ? "// ON AIR" : "// NOW PLAYING", 62, top + 15, F_TINY, c565(accent));
    text(t.c_str(), 62, top + 33, F_ITEMB, C_TEXT, W - 78);
    text(sub.c_str(), 62, top + 49, F_SMALL, C_SOFT, W - 78);
    if (recorderActive()) { gfx->fillCircle(W - 22, top + 11, 4, (millis() / 500) % 2 ? C_REC : RGB565(90, 10, 20)); }
    top += 68;
  }

  struct Tile { const char *name; RGB accent; };
  static const Tile tiles[4] = {{"MUSIC", N_MAGENTA}, {"RADIO", N_CYAN}, {"RECORDS", N_RED}, {"SYSTEM", N_GREEN}};
  int gap = 8, tw = (W - 16 - gap) / 2, th = (H - 28 - top - gap) / 2;
  for (int i = 0; i < 4; i++) {
    int x = 8 + (i % 2) * (tw + gap), y = top + (i / 2) * (th + gap);
    bool sel = homePos.sel == i + (hasNow ? 1 : 0);
    RGB a = tiles[i].accent;
    fillCut(x, y, tw, th, 14, sel ? c565(dark(a, 0.22f)) : C_PANEL);
    if (sel) {
      neonCut(x, y, tw, th, 14, a);
      // scanlines inside the selected tile
      for (int yy = y + 4; yy < y + th - 4; yy += 4) gfx->drawFastHLine(x + 4, yy, tw - 8, c565(dark(a, 0.32f)));
    } else {
      drawCut(x, y, tw, th, 14, c565(dark(a, 0.45f)));
    }
    char idx[4];
    snprintf(idx, sizeof idx, "0%d", i + 1);
    text(idx, x + tw - 20, y + 13, F_TINY, sel ? c565(a) : C_DIM);
    uint16_t ic = sel ? C_TEXT : c565(a);
    uint16_t ibg = sel ? c565(dark(a, 0.22f)) : C_PANEL;
    int icy = y + th / 2 - 8, isz = min(th / 2, 38);
    if (i == 0) iconNote(x + tw / 2, icy, isz, ic);
    else if (i == 1) iconRadioWaves(x + tw / 2, icy - 2, isz, ic);
    else if (i == 2) iconRec(x + tw / 2, icy, isz - 4, ic);
    else iconChip(x + tw / 2, icy, isz - 4, ic, ibg);
    textCenter(tiles[i].name, y + th - 10, F_ITEMB, sel ? c565(a) : C_SOFT, tw - 8, x + tw / 2);
  }
  if (!sdMounted()) textCenter("!! NO SD CARD", H - 30, F_SMALLB, C_WARN);
  if (hasNow && homePos.sel == 0) drawHints({{"PUSH", "open"}, {"HOLD", "stop"}});
  else drawHints({{"TURN", "move"}, {"PUSH", "open"}});
}

// ================================================================ music browser
void drawBrowser() {
  bool rec = browseRoot.startsWith("/Recordings");
  RGB accent = rec ? N_RED : N_MAGENTA;
  drawGridBg(accent);
  String title = curDir == "/" ? "Music" : curDir.substring(curDir.lastIndexOf('/') + 1);
  drawHeader(title.c_str(), accent);
  if (entries.empty()) {
    if (rec) drawEmpty("No recordings", "Tune in a station and", "press PUSH to record.", accent);
    else drawEmpty("No music here", "Copy mp3 m4a flac ogg", "opus or wav files here.", accent);
  }
  drawList(browsePos, entries.size(), accent, [&](int i, int cy, bool sel) {
    if (entries[i].dir) iconFolder(16, cy - 8, 18, sel ? c565(N_YELLOW) : c565(dark(N_YELLOW, 0.7f)));
    else iconNote(25, cy, 15, sel ? C_TEXT : c565(accent));
    String n = entries[i].name;
    if (!entries[i].dir) { int dot = n.lastIndexOf('.'); if (dot > 0) n = n.substring(0, dot); }
    text(n.c_str(), 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, W - 62);
  });
  drawHints({{"PUSH", "play"}, {"K0", "back"}});
}

// ================================================================ radio screens
enum RadioItem { R_MINE, R_TOP, R_SEARCH, R_GENRES, R_COUNTRIES, R_COUNT };

void drawRadioMenu() {
  static const char *names[] = {"My stations", "Top stations", "Search", "Genres", "Countries"};
  static const char *subs[] = {"", "most played worldwide", "find a station by name", "jazz, rock, news...", "stations by country"};
  drawGridBg(N_CYAN);
  drawHeader("Radio", N_CYAN);
  drawList(radioMenuPos, R_COUNT, N_CYAN, [&](int i, int cy, bool sel) {
    uint16_t ic = sel ? C_TEXT : c565(N_CYAN);
    switch (i) {
      case R_MINE: iconStar(25, cy, 9, sel ? c565(N_YELLOW) : c565(dark(N_YELLOW, 0.7f))); break;
      case R_TOP: iconFire(25, cy, 16, sel ? c565(N_ORANGE) : c565(dark(N_ORANGE, 0.7f))); break;
      case R_SEARCH: iconSearch(25, cy, 18, ic); break;
      case R_GENRES: iconTag(25, cy, 16, ic); break;
      default: iconGlobe(25, cy, 18, ic); break;
    }
    text(upper(names[i]).c_str(), 44, cy + 1, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, W - 62);
    String sub = i == R_MINE ? String(stations.size()) + " saved" : String(subs[i]);
    text(sub.c_str(), 44, cy + 13, F_TINY, sel ? c565(N_CYAN) : C_DIM, W - 62);
  });
  int y = LIST_TOP + R_COUNT * ROW_H + 18;
  String net = wifiConnected() ? "NET: " + WiFi.SSID() : wifiConnecting() ? String("NET: connecting...") : String("NET: offline");
  textCenter(net.c_str(), y, F_SMALL, wifiConnected() ? C_OK : C_DIM);
  textCenter("directory: radio-browser.info", y + 16, F_TINY, C_DIM);
  drawHints({{"PUSH", "open"}, {"K0", "back"}});
}

void drawStations() {
  drawGridBg(N_CYAN);
  drawHeader(listTitle.c_str(), N_CYAN);
  if (listWaiting) {
    if (dirBusy()) { drawLoading("searching the airwaves...", N_CYAN); drawHints({{"K0", "back"}}); return; }
    listWaiting = false;
    listStations = dirStations();
    if (listStations.empty()) toast(dirError().length() ? dirError() : String("No stations found"));
  }
  if (listStations.empty()) {
    if (listIsMine) drawEmpty("No stations saved", "Hold PUSH on any station", "to add it here.", N_CYAN);
    else drawEmpty("Nothing found", "Try another search", "or genre.", N_CYAN);
  }
  bool playingRadio = playerGet().mode == PlayMode::Radio;
  String playingUrl = nowIdx >= 0 && nowIdx < (int)nowList.size() ? nowList[nowIdx].url : String("");
  drawList(stationsPos, listStations.size(), N_CYAN, [&](int i, int cy, bool sel) {
    auto &d = listStations[i];
    bool on = playingRadio && d.st.url == playingUrl;
    bool fav = listIsMine || isFavorite(d.st.url);
    RGB c = colorFor(d.st.name.c_str());
    if (fav) iconStar(24, cy, 9, c565(sel ? N_YELLOW : dark(N_YELLOW, 0.7f)));
    else { gfx->drawRect(17, cy - 7, 15, 15, c565(sel ? c : dark(c, 0.6f))); gfx->fillRect(21, cy - 3, 7, 7, c565(sel ? c : dark(c, 0.6f))); }
    int maxW = W - (on ? 84 : 62);
    if (d.info.length()) {
      text(d.st.name.c_str(), 44, cy + 1, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, maxW);
      text(d.info.c_str(), 44, cy + 13, F_TINY, sel ? c565(N_CYAN) : C_DIM, maxW);
    } else {
      text(d.st.name.c_str(), 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, maxW);
    }
    if (on) drawEqualizer(W - 40, cy + 8, 22, 16, N_CYAN, playerGet().spectrum, true);
  });
  bool fav = !listStations.empty() && (listIsMine || isFavorite(listStations[stationsPos.sel].st.url));
  drawHints({{"PUSH", "play"}, {"HOLD", fav ? "unsave" : "save"}, {"K0", "back"}});
}

void drawCategories() {
  drawGridBg(N_CYAN);
  drawHeader(catsAreCountries ? "Countries" : "Genres", N_CYAN);
  if (catsWaiting) {
    if (dirBusy()) { drawLoading("loading directory...", N_CYAN); drawHints({{"K0", "back"}}); return; }
    catsWaiting = false;
    cats = dirCategories();
    if (cats.empty()) toast(dirError().length() ? dirError() : String("Nothing found"));
  }
  drawList(catsPos, cats.size(), N_CYAN, [&](int i, int cy, bool sel) {
    auto &c = cats[i];
    if (catsAreCountries) {
      gfx->drawRect(14, cy - 7, 22, 15, sel ? c565(N_CYAN) : C_DIM);
      textCenter(c.code.c_str(), cy + 4, F_TINY, sel ? C_TEXT : C_SOFT, 22, 25);
    } else {
      iconTag(25, cy, 14, sel ? C_TEXT : c565(N_CYAN));
    }
    char n[12];
    snprintf(n, sizeof n, "%u", c.count);
    int w = textRight(n, W - 22, cy + 5, F_SMALL, sel ? c565(N_CYAN) : C_DIM);
    String name = catsAreCountries ? c.name : upper(c.name);
    text(name.c_str(), 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, W - 74 - w);
  });
  drawHints({{"PUSH", "open"}, {"K0", "back"}});
}

// ================================================================ now playing
// Circular neon spectrum analyzer: 16 bands mirrored into 32 rays around a core.
void drawReactor(int cx, int cy, RGB theme, const PlayerState &ps, bool live) {
  static float spin = 0;
  if (live) spin += 0.04f;
  int r0 = 34;
  for (int i = 0; i < 32; i++) {
    int band = i < 16 ? i : 31 - i;
    float v = live ? ps.spectrum[band] / 255.0f : 0.06f;
    float a = spin + i * (2 * PI / 32);
    int len = 4 + v * 40;
    RGB c = mix(N_CYAN, N_MAGENTA, band / 15.0f);
    float ca = cosf(a), sa = sinf(a);
    for (int k = -1; k <= 1; k++) {   // 3 px wide ray
      float ox = -sa * k, oy = ca * k;
      gfx->drawLine(cx + r0 * ca + ox, cy + r0 * sa + oy, cx + (r0 + len) * ca + ox, cy + (r0 + len) * sa + oy, c565(c));
    }
    if (live) {   // peak dot
      int pl = 4 + ps.peaks[band] / 255.0f * 40 + 3;
      gfx->fillRect(cx + (r0 + pl) * ca - 1, cy + (r0 + pl) * sa - 1, 2, 2, C_TEXT);
    }
  }
  // core: dashed rotating rings
  gfx->fillCircle(cx, cy, r0 - 3, C_BG);
  for (int k = 0; k < 6; k++) {
    float a0 = fmodf(-spin * 57.3f * 1.5f + k * 60, 360);
    if (a0 < 0) a0 += 360;
    gfx->fillArc(cx, cy, r0 - 4, r0 - 7, a0, fmodf(a0 + 38, 360), c565(theme));
  }
  for (int k = 0; k < 3; k++) {
    float a0 = fmodf(spin * 57.3f * 2 + k * 120, 360);
    gfx->fillArc(cx, cy, r0 - 11, r0 - 13, a0, fmodf(a0 + 70, 360), c565(dark(theme, 0.6f)));
  }
  gfx->fillCircle(cx, cy, 14, c565(dark(theme, 0.25f)));
  gfx->drawCircle(cx, cy, 14, c565(theme));
  if (ps.paused) iconPause(cx, cy, 12, C_TEXT);
  else if (live) iconPlay(cx + 2, cy, 12, c565(theme));
  else gfx->fillRect(cx - 5, cy - 5, 10, 10, C_DIM);
}

// Synthwave horizon grid
void drawHorizon(int y0, int y1, RGB c) {
  int hx = W / 2;
  float scroll = fmodf(millis() / 600.0f, 1.0f);
  for (int i = -8; i <= 8; i++) gfx->drawLine(hx + i * 8, y0, hx + i * 40, y1, c565(dark(c, 0.45f)));
  for (int k = 0; k < 6; k++) {
    float t = (k + scroll) / 6.0f;
    int y = y0 + (int)((y1 - y0) * t * t);
    gfx->drawFastHLine(0, y, W, c565(dark(c, 0.25f + 0.4f * t)));
  }
  gfx->drawFastHLine(0, y0, W, c565(c));
}

void drawVolumePopup(uint8_t vol) {
  int w = 170, h = 70, x = (W - w) / 2, y = 120;
  fillCut(x, y, w, h, 12, C_PANEL);
  neonCut(x, y, w, h, 12, N_CYAN);
  text("// VOLUME", x + 12, y + 18, F_SMALLB, c565(N_CYAN));
  char b[8];
  snprintf(b, sizeof b, "%02d", vol);
  textRight(b, x + w - 12, y + 20, F_BIG, C_TEXT);
  int segs = 21, sw = (w - 24) / segs;
  for (int i = 0; i < segs; i++) {
    RGB c = mix(N_CYAN, N_MAGENTA, i / 20.0f);
    uint16_t col = i < vol ? c565(c) : C_PANEL2;
    int sh = 8 + i * 12 / 20;
    gfx->fillRect(x + 12 + i * sw, y + h - 12 - sh, sw - 2, sh, col);
  }
}

void drawNow() {
  PlayerState ps = playerGet();
  RecorderState rec = recorderGet();
  bool radio = ps.mode == PlayMode::Radio || pendingRadio;
  const char *stationName = ps.station[0] ? ps.station : nowIdx >= 0 && nowIdx < (int)nowList.size() ? nowList[nowIdx].name.c_str() : "Radio";
  RGB theme = radio ? colorFor(stationName) : colorFor(ps.title[0] ? ps.title : "x");
  bool live = ps.running && !ps.paused;
  drawGridBg(theme);
  drawHeader(radio ? "On_Air" : "Now_Playing", radio ? N_CYAN : N_MAGENTA);

  drawHorizon(150, 176, N_MAGENTA);
  drawReactor(W / 2, 100, theme, ps, live);

  if (radio && rec.active) {   // REC badge
    bool blink = (millis() / 500) % 2;
    fillCut(6, 32, 78, 20, 6, blink ? C_REC : RGB565(110, 10, 30));
    gfx->fillCircle(16, 42, 4, C_TEXT);
    String t = "REC " + mmss((millis() - rec.startedMs) / 1000);
    text(t.c_str(), 24, 46, F_SMALLB, C_TEXT);
    char b[24];
    snprintf(b, sizeof b, "%.1fMB", rec.bytes / 1048576.0f);
    textRight(b, W - 6, 44, F_SMALLB, c565(N_RED));
    snprintf(b, sizeof b, "%u TRK", rec.tracks);
    textRight(b, W - 6, 58, F_TINY, C_SOFT);
  }

  int y = 196;
  if (radio) {
    textMarquee(upper(stationName).c_str(), y, F_TITLE, c565(theme), titleStartMs);
    String line;
    uint16_t lc = C_TEXT;
    if (pendingRadio) { line = wifiConnecting() ? "linking to WiFi..." : wifiStatusText(); lc = C_WARN; }
    else if (ps.connecting) { line = "tuning in..."; lc = C_WARN; }
    else if (ps.error[0]) { line = ps.error; lc = C_WARN; }
    else line = ps.streamTitle[0] ? ps.streamTitle : "live transmission";
    textMarquee(line.c_str(), y + 20, F_ITEM, lc, titleStartMs);
    char b[40];
    if (ps.bitrate) snprintf(b, sizeof b, "%u KBPS // %s", (unsigned)(ps.bitrate / 1000), ps.codec);
    else snprintf(b, sizeof b, "%s", ps.codec);
    gfx->setFont(F_TINY);
    int bw = textWidth(b), total = 36 + 6 + bw, x0 = (W - total) / 2;
    gfx->fillRect(x0, y + 28, 36, 13, C_REC);
    textCenter("LIVE", y + 38, F_TINY, C_TEXT, 36, x0 + 18);
    text(b, x0 + 42, y + 38, F_TINY, C_DIM);
  } else {
    textMarquee(ps.title[0] ? ps.title : "Nothing playing", y, F_TITLE, c565(theme), titleStartMs);
    String sub = ps.artist[0] ? String(ps.artist) : String("");
    if (ps.album[0]) sub += sub.length() ? String(" // ") + ps.album : String(ps.album);
    if (ps.error[0]) textCenter(ps.error, y + 19, F_SMALL, C_WARN);
    else textMarquee(sub.c_str(), y + 19, F_SMALL, C_SOFT, titleStartMs);
    // segmented progress bar
    int py = y + 28, px = 12, segs = 36, sw = (W - 24) / segs;
    int filled = ps.dur ? segs * min(ps.pos, ps.dur) / ps.dur : 0;
    for (int i = 0; i < segs; i++) gfx->fillRect(px + i * sw, py, sw - 1, 6, i < filled ? c565(mix(theme, N_MAGENTA, (float)i / segs)) : C_PANEL2);
    text(mmss(ps.pos).c_str(), px, py + 18, F_TINY, C_SOFT);
    String d = ps.dur ? "-" + mmss(ps.dur - min(ps.pos, ps.dur)) : String("--:--");
    textRight(d.c_str(), W - px, py + 18, F_TINY, C_SOFT);
    if (!order.empty()) {
      char b[24];
      snprintf(b, sizeof b, "%03d/%03d%s", orderPos + 1, (int)order.size(), settings.shuffle ? " SHUF" : "");
      textCenter(b, py + 18, F_TINY, C_DIM, 120);
    }
  }

  // transport row: hold K0 / PUSH / hold PUSH
  int ty = H - 50;
  RGB mid = radio ? N_RED : theme;
  fillCut(W / 2 - 22, ty - 16, 44, 32, 7, rec.active ? C_REC : c565(dark(mid, 0.3f)));
  neonCut(W / 2 - 22, ty - 16, 44, 32, 7, mid);
  if (radio) gfx->fillCircle(W / 2, ty, rec.active ? 5 : 7, rec.active ? C_TEXT : C_REC);
  else if (ps.paused || !ps.running) iconPlay(W / 2 + 2, ty, 14, C_TEXT);
  else iconPause(W / 2, ty, 12, C_TEXT);
  for (int s = -1; s <= 1; s += 2) {
    int bx = W / 2 + s * 66;
    drawCut(bx - 18, ty - 12, 36, 24, 5, c565(dark(N_CYAN, 0.6f)));
    iconSkip(bx, ty, 13, s > 0, c565(N_CYAN));
  }
  textCenter("HOLD K0", ty + 26, F_TINY, C_DIM, 60, W / 2 - 66);
  textCenter(radio ? (rec.active ? "STOP REC" : "REC") : "PUSH", ty + 26, F_TINY, C_DIM, 60);
  textCenter("HOLD PUSH", ty + 26, F_TINY, C_DIM, 64, W / 2 + 66);

  // volume ticks at the very bottom, popup while turning
  for (int i = 0; i < 21; i++) gfx->fillRect(2 + i * 11, H - 4, 9, 3, i < ps.volume ? c565(mix(N_CYAN, N_MAGENTA, i / 20.0f)) : C_PANEL2);
  if (millis() - volumeShownAt < 1200) drawVolumePopup(ps.volume);
}

// ================================================================ settings / about
enum SetItem { S_WIFI, S_BRIGHT, S_SLEEP, S_SHUFFLE, S_REPEAT, S_RELOAD, S_ABOUT, S_COUNT };

String settingValue(int i) {
  switch (i) {
    case S_WIFI: return wifiConnected() ? WiFi.SSID() : wifiConnecting() ? String("JOINING") : wifiNets.empty() ? String("SET UP") : String("OFF");
    case S_BRIGHT: return String(settings.brightness) + "%";
    case S_SLEEP: {
      uint16_t s = SLEEP_OPTIONS[settings.sleepIndex];
      return s == 0 ? String("NEVER") : s < 60 ? String(s) + "S" : String(s / 60) + "MIN";
    }
    case S_SHUFFLE: return settings.shuffle ? "ON" : "OFF";
    case S_REPEAT: return settings.repeatAll ? "ALL" : "OFF";
  }
  return "";
}

void drawSettings() {
  static const char *names[] = {"WiFi", "Brightness", "Screen off", "Shuffle", "Repeat", "Reload SD", "About"};
  drawGridBg(N_GREEN);
  drawHeader("System", N_GREEN);
  drawList(setPos, S_COUNT, N_GREEN, [&](int i, int cy, bool sel) {
    char idx[4];
    snprintf(idx, sizeof idx, "%02d", i + 1);
    text(idx, 16, cy + 5, F_SMALL, sel ? c565(N_GREEN) : C_DIM);
    text(upper(names[i]).c_str(), 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, 100);
    String v = settingValue(i);
    if (v.length()) {
      gfx->setFont(F_SMALLB);
      String vf = fit(v.c_str(), 80);
      int w = textWidth(vf.c_str());
      bool ed = sel && editing;
      int bx = W - 22 - w - 8;
      if (ed) fillCut(bx, cy - 9, w + 14, 18, 4, c565(N_GREEN));
      else drawCut(bx, cy - 9, w + 14, 18, 4, sel ? c565(N_GREEN) : C_PANEL2);
      text(vf.c_str(), bx + 7, cy + 4, F_SMALLB, ed ? C_BG : sel ? C_TEXT : C_SOFT);
    } else {
      text(">>", W - 34, cy + 5, F_ITEMB, sel ? c565(N_GREEN) : C_DIM);
    }
  });
  if (editing) drawHints({{"TURN", "change"}, {"PUSH", "done"}});
  else drawHints({{"PUSH", "select"}, {"K0", "back"}});
}

void drawAbout() {
  drawGridBg(N_GREEN);
  drawHeader("About", N_GREEN);
  fillCut(8, 36, W - 16, 236, 14, C_PANEL);
  neonCut(8, 36, W - 16, 236, 14, N_GREEN);
  char b[64];
  int y = 60;
  auto row = [&](const char *k, const String &v) {
    text(k, 20, y, F_SMALL, C_DIM);
    gfx->setFont(F_SMALLB);
    String vf = fit(v.c_str(), 120);
    textRight(vf.c_str(), W - 20, y, F_SMALLB, C_TEXT);
    gfx->drawFastHLine(20, y + 7, W - 40, C_PANEL2);
    y += 26;
  };
  snprintf(b, sizeof b, "%.2fV %d%%", battVolts, battPercent());
  row("BATTERY", usbPowered() ? String("USB") : String(b));
  if (sdMounted()) snprintf(b, sizeof b, "%llu MB", SD.cardSize() / 1048576);
  row("SD CARD", sdMounted() ? String(b) : String("NOT FOUND"));
  row("WIFI", wifiConnected() ? WiFi.SSID() : String("OFFLINE"));
  row("IP", wifiConnected() ? WiFi.localIP().toString() : String("-"));
  row("MY STATIONS", String(stations.size()));
  row("SAVED WIFI", String(wifiNets.size()));
  row("FREE PSRAM", String(ESP.getFreePsram() / 1024) + " KB");
  row("FIRMWARE", FW_VERSION);
  drawHints({{"K0", "back"}});
}

// ================================================================ wifi
void drawWifi() {
  drawGridBg(N_GREEN);
  drawHeader("WiFi", N_GREEN);
  fillCut(8, 32, W - 16, 40, 8, C_PANEL);
  drawCut(8, 32, W - 16, 40, 8, c565(dark(N_GREEN, 0.6f)));
  String l1, l2;
  uint16_t c1;
  if (wifiConnecting()) { l1 = "JOINING " + upper(joiningSsid.length() ? joiningSsid : String("WiFi")); l2 = "handshake in progress..."; c1 = C_WARN; }
  else if (wifiConnected()) { l1 = "LINKED: " + WiFi.SSID(); l2 = WiFi.localIP().toString(); c1 = C_OK; }
  else { l1 = "OFFLINE"; l2 = "pick your network below"; c1 = C_SOFT; }
  iconWifi(28, 62, 18, wifiConnected() ? 4 : 0, c565(N_GREEN), RGB565(20, 50, 40));
  text(l1.c_str(), 48, 49, F_SMALLB, c1, W - 64);
  text(l2.c_str(), 48, 64, F_TINY, C_DIM, W - 64);

  bool scanningNow = wifiScanning();
  if (!scanningNow && scan.empty()) scan = wifiScanResults();
  int count = scan.size() + 1;
  wifiPos.sel = constrain(wifiPos.sel, 0, count - 1);

  drawList(wifiPos, count, N_GREEN, [&](int i, int cy, bool sel) {
    uint16_t ic = sel ? C_TEXT : c565(N_GREEN);
    if (i == (int)scan.size()) {
      text(scanningNow ? "SCANNING..." : "SCAN AGAIN", 44, cy + 5, F_ITEM, sel ? C_TEXT : C_SOFT);
      float a = fmodf(millis() / 3.0f, 360);
      if (scanningNow) gfx->fillArc(24, cy, 8, 5, a, fmodf(a + 120, 360), ic);
      else iconSearch(25, cy, 16, ic);
      return;
    }
    auto &n = scan[i];
    int bars = n.rssi > -55 ? 4 : n.rssi > -67 ? 3 : n.rssi > -78 ? 2 : 1;
    iconWifi(24, cy + 6, 14, bars, ic, RGB565(20, 50, 40));
    bool current = wifiConnected() && WiFi.SSID() == n.ssid;
    int right = W - 22;
    if (!n.open) { iconLock(right - 8, cy - 5, C_DIM); right -= 14; }
    if (current || n.known) {
      const char *tag = current ? "ON" : "SAVED";
      gfx->setFont(F_TINY);
      int w = textWidth(tag) + 8;
      if (current) gfx->fillRect(right - w, cy - 6, w, 13, C_OK);
      else gfx->drawRect(right - w, cy - 6, w, 13, C_SOFT);
      text(tag, right - w + 4, cy + 4, F_TINY, current ? C_BG : C_SOFT);
      right -= w + 4;
    }
    text(n.ssid.c_str(), 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, right - 48);
  }, 78);
  bool onKnown = wifiPos.sel < (int)scan.size() && scan[wifiPos.sel].known;
  if (onKnown) drawHints({{"PUSH", "join"}, {"HOLD", "forget"}, {"K0", "back"}});
  else drawHints({{"PUSH", "join"}, {"K0", "back"}});
}

// ================================================================ keyboard
static const char *KB_SETS[3] = {"abcdefghijklmnopqrstuvwxyz0123456789",
                                 "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789",
                                 "!@#$%^&*()-_=+[]{};:'\",.<>/?\\|`~"};
static const int KB_COLS = 9;

int kbChars() { return strlen(KB_SETS[kbSet]); }
int kbKeys() { return kbChars() + 5; }

void drawKeyboard() {
  bool search = kbFor == KbFor::Search;
  RGB acc = search ? N_CYAN : N_GREEN;
  drawGridBg(acc);
  drawHeader(search ? "Search" : "Password", acc);
  text(search ? "station name" : ("for " + kbSsid).c_str(), 10, 43, F_SMALL, C_DIM, W - 20);
  fillCut(8, 50, W - 16, 34, 8, C_PANEL);
  neonCut(8, 50, W - 16, 34, 8, acc);
  gfx->setFont(F_ITEMB);
  String shown = kbText;
  while (shown.length() && textWidth(shown.c_str()) > W - 44) shown.remove(0, 1);
  text(shown.c_str(), 18, 72, F_ITEMB, C_TEXT);
  int cx = 18 + (shown.length() ? textWidth(shown.c_str()) : 0) + 2;
  if ((millis() / 500) % 2) gfx->fillRect(cx, 59, 8, 16, c565(acc));
  char n[16];
  snprintf(n, sizeof n, "%02d", kbText.length());
  textRight(n, W - 12, 97, F_TINY, C_DIM);

  int count = kbChars(), kw = 25, kh = 27, gx = (W - KB_COLS * kw) / 2, gy = 102;
  for (int i = 0; i < count; i++) {
    int x = gx + (i % KB_COLS) * kw, y = gy + (i / KB_COLS) * kh;
    bool sel = i == kbSel;
    if (sel) fillCut(x + 1, y + 1, kw - 2, kh - 2, 4, c565(acc));
    else drawCut(x + 1, y + 1, kw - 2, kh - 2, 4, C_PANEL2);
    char s[2] = {KB_SETS[kbSet][i], 0};
    textCenter(s, y + 18, F_ITEMB, sel ? C_BG : C_TEXT, kw, x + kw / 2);
  }
  int ay = gy + ((count + KB_COLS - 1) / KB_COLS) * kh + 6;
  static const int aw[5] = {36, 36, 62, 42, 46};
  int x = (W - (36 + 36 + 62 + 42 + 46 + 16)) / 2;
  for (int a = 0; a < 5; a++) {
    bool sel = kbSel == count + a;
    const char *label = a == 0 ? (kbSet == 1 ? "abc" : "ABC") : a == 1 ? (kbSet == 2 ? "abc" : "#+=") : a == 2 ? "SPACE" : a == 3 ? "DEL" : (search ? "FIND" : "JOIN");
    if (sel) fillCut(x, ay, aw[a], 26, 6, c565(acc));
    else if (a == 4) { fillCut(x, ay, aw[a], 26, 6, c565(dark(acc, 0.3f))); drawCut(x, ay, aw[a], 26, 6, c565(acc)); }
    else drawCut(x, ay, aw[a], 26, 6, C_SOFT);
    textCenter(label, ay + 17, F_SMALLB, sel ? C_BG : C_TEXT, aw[a], x + aw[a] / 2);
    x += aw[a] + 4;
  }
  drawHints({{"PUSH", "type"}, {"K0", "del"}, {"HOLD", search ? "find" : "join"}});
}

void kbSubmit() {
  if (kbFor == KbFor::Search) {
    String q = kbText;
    q.trim();
    if (!q.length()) { toast("Type a name first"); return; }
    showDirStations(DirQuery::Search, q, "\"" + q + "\"", Screen::Radio);
  } else {
    joiningSsid = kbSsid;
    wifiConnectTo(kbSsid, kbText);
    screen = Screen::Wifi;
  }
}

void kbPress() {
  int n = kbChars();
  if (kbSel < n) { if (kbText.length() < 63) kbText += KB_SETS[kbSet][kbSel]; return; }
  int action = kbSel - n;
  switch (action) {
    case 0: kbSet = kbSet == 1 ? 0 : 1; break;
    case 1: kbSet = kbSet == 2 ? 0 : 2; break;
    case 2: if (kbText.length() < 63) kbText += ' '; break;
    case 3: if (kbText.length()) kbText.remove(kbText.length() - 1); break;
    case 4: kbSubmit(); return;
  }
  kbSel = kbChars() + action;   // stay on the same action key after switching sets
}

// ================================================================ toast / render
void drawToast() {
  if (millis() > toastUntil) return;
  gfx->setFont(F_SMALLB);
  String m = fit(toastMsg.c_str(), W - 44);
  int w = textWidth(m.c_str()) + 28, x = (W - w) / 2, y = H - 74;
  fillCut(x, y, w, 28, 8, RGB565(10, 30, 40));
  neonCut(x, y, w, 28, 8, N_CYAN);
  textCenter(m.c_str(), y + 18, F_SMALLB, C_TEXT, W - 40);
}

void render() {
  switch (screen) {
    case Screen::Home: drawHome(); break;
    case Screen::Browser: drawBrowser(); break;
    case Screen::Radio: drawRadioMenu(); break;
    case Screen::Stations: drawStations(); break;
    case Screen::Categories: drawCategories(); break;
    case Screen::Now: drawNow(); break;
    case Screen::Settings: drawSettings(); break;
    case Screen::Wifi: drawWifi(); break;
    case Screen::Keyboard: drawKeyboard(); break;
    case Screen::About: drawAbout(); break;
  }
  drawToast();
  gfx->flush();
}

// ================================================================ input handling
void changeSetting(int i, int d) {
  switch (i) {
    case S_BRIGHT: settings.brightness = constrain((int)settings.brightness + d * 5, 5, 100); setBacklight(settings.brightness); break;
    case S_SLEEP: settings.sleepIndex = (settings.sleepIndex + d + SLEEP_COUNT) % SLEEP_COUNT; break;
    case S_SHUFFLE: settings.shuffle = !settings.shuffle; break;
    case S_REPEAT: settings.repeatAll = !settings.repeatAll; break;
  }
  settingsDirtyAt = millis();
}

void moveSel(ListPos &p, int d, int count) {
  if (count > 0) p.sel = constrain(p.sel + d, 0, count - 1);
}

void onTurn(int d) {
  switch (screen) {
    case Screen::Home: homePos.sel = constrain(homePos.sel + d, 0, homeHasNow() ? 4 : 3); break;
    case Screen::Browser: moveSel(browsePos, d, entries.size()); break;
    case Screen::Radio: moveSel(radioMenuPos, d, R_COUNT); break;
    case Screen::Stations: moveSel(stationsPos, d, listStations.size()); break;
    case Screen::Categories: moveSel(catsPos, d, cats.size()); break;
    case Screen::Now:
      settings.volume = constrain((int)settings.volume + d, 0, 21);
      playerSetVolume(settings.volume);
      settingsDirtyAt = millis();
      volumeShownAt = millis();
      break;
    case Screen::Settings:
      if (editing) changeSetting(setPos.sel, d);
      else moveSel(setPos, d, S_COUNT);
      break;
    case Screen::Wifi: moveSel(wifiPos, d, scan.size() + 1); break;
    case Screen::Keyboard: kbSel = ((kbSel + d) % kbKeys() + kbKeys()) % kbKeys(); break;
    case Screen::About: break;
  }
}

void openTile(int t) {
  switch (t) {
    case 0:
      if (!sdMounted()) { toast("No SD card"); break; }
      browseRoot = "/";
      loadDir(curDir.startsWith("/Recordings") ? "/" : curDir);
      screen = Screen::Browser;
      break;
    case 1:
      if (!wifiNets.empty()) wifiStart();
      screen = Screen::Radio;
      break;
    case 2:
      if (!sdMounted()) { toast("No SD card"); break; }
      browseRoot = "/Recordings";
      loadDir("/Recordings");
      screen = Screen::Browser;
      break;
    case 3: screen = Screen::Settings; editing = false; break;
  }
}

void onPush() {
  switch (screen) {
    case Screen::Home: {
      bool hasNow = homeHasNow();
      if (hasNow && homePos.sel == 0) { screen = Screen::Now; titleStartMs = millis(); }
      else openTile(homePos.sel - (hasNow ? 1 : 0));
      break;
    }
    case Screen::Browser: openEntry(); titleStartMs = millis(); break;
    case Screen::Radio:
      switch (radioMenuPos.sel) {
        case R_MINE: showMyStations(); break;
        case R_TOP: showDirStations(DirQuery::Top, "", "Top stations", Screen::Radio); break;
        case R_SEARCH:
          if (!wifiConnected() && wifiNets.empty()) { toast("Set up WiFi first"); openWifiScreen(); break; }
          openKeyboard(KbFor::Search, "");
          break;
        case R_GENRES: showCategories(false); break;
        case R_COUNTRIES: showCategories(true); break;
      }
      break;
    case Screen::Stations:
      if (!listStations.empty() && !listWaiting) playFromList(stationsPos.sel);
      break;
    case Screen::Categories:
      if (!cats.empty() && !catsWaiting) {
        auto &c = cats[catsPos.sel];
        showDirStations(catsAreCountries ? DirQuery::ByCountry : DirQuery::ByTag, c.code, c.name, Screen::Categories);
      }
      break;
    case Screen::Now: {
      PlayerState ps = playerGet();
      if (ps.mode == PlayMode::Radio) {
        if (recorderActive()) { recorderStop(); toast("Recording saved"); }
        else if (!sdMounted()) toast("No SD card");
        else if (!ps.running) toast("Wait for the station");
        else if (recorderStart(ps.source, ps.station[0] ? ps.station : "Radio")) toast("Recording...");
        else toast(recorderGet().error);
      } else if (ps.mode == PlayMode::File) {
        playerPauseResume();
      }
      break;
    }
    case Screen::Settings:
      switch (setPos.sel) {
        case S_WIFI: openWifiScreen(); break;
        case S_SHUFFLE: case S_REPEAT: changeSetting(setPos.sel, 1); break;
        case S_RELOAD: sdBegin(); loadConfig(); toast(sdMounted() ? "SD card reloaded" : "No SD card"); break;
        case S_ABOUT: screen = Screen::About; break;
        default: editing = !editing; break;
      }
      break;
    case Screen::Wifi: {
      if (wifiPos.sel >= (int)scan.size()) { scan.clear(); wifiScanStart(); break; }
      ScanResult n = scan[wifiPos.sel];
      if (wifiConnected() && WiFi.SSID() == n.ssid) { toast("Already connected"); break; }
      if (wifiConnecting()) { toast("Please wait..."); break; }
      if (n.known) {
        for (auto &k : wifiNets)
          if (k.ssid == n.ssid) { joiningSsid = n.ssid; wifiConnectTo(k.ssid, k.pass); break; }
      } else if (n.open) {
        joiningSsid = n.ssid;
        wifiConnectTo(n.ssid, "");
      } else {
        openKeyboard(KbFor::WifiPassword, n.ssid);
      }
      break;
    }
    case Screen::Keyboard: kbPress(); break;
    case Screen::About: break;
  }
}

void onBack() {
  switch (screen) {
    case Screen::Home: break;
    case Screen::Browser:
      if (curDir == browseRoot || curDir == "/") screen = Screen::Home;
      else {
        String child = curDir.substring(curDir.lastIndexOf('/') + 1);
        loadDir(parentDir(curDir));
        for (int i = 0; i < (int)entries.size(); i++)
          if (entries[i].name == child) browsePos.sel = i;
      }
      break;
    case Screen::Stations: screen = stationsBack; break;
    case Screen::Categories: screen = Screen::Radio; break;
    case Screen::Settings:
      if (editing) editing = false;
      else screen = Screen::Home;
      break;
    case Screen::Wifi: case Screen::About: screen = Screen::Settings; break;
    case Screen::Keyboard:
      if (kbText.length()) kbText.remove(kbText.length() - 1);
      break;
    default: screen = Screen::Home; break;
  }
}

void onLongPush() {
  PlayerState ps = playerGet();
  switch (screen) {
    case Screen::Home:
      if (homeHasNow() && homePos.sel == 0) {
        if (recorderActive()) recorderStop();
        playerStop();
        pendingRadio = false;
        nowList.clear();
        nowIdx = -1;
        order.clear();
        toast("Stopped");
      }
      break;
    case Screen::Stations:
      if (!listStations.empty() && !listWaiting) {
        Station s = listStations[stationsPos.sel].st;
        if (listIsMine || isFavorite(s.url)) {
          removeFavorite(s.url);
          toast("Removed from My stations");
          if (listIsMine) {
            listStations.erase(listStations.begin() + stationsPos.sel);
            stationsPos.sel = max(0, min(stationsPos.sel, (int)listStations.size() - 1));
          }
        } else {
          toast(addFavorite(s) ? "Saved to My stations" : "Can't save (SD card?)");
        }
      }
      break;
    case Screen::Now:
      titleStartMs = millis();
      if (ps.mode == PlayMode::Radio || pendingRadio) stepStation(1);
      else if (ps.mode == PlayMode::File) nextTrack(1, false);
      break;
    case Screen::Wifi:
      if (wifiPos.sel < (int)scan.size() && scan[wifiPos.sel].known) {
        wifiForget(scan[wifiPos.sel].ssid);
        toast("Forgot " + scan[wifiPos.sel].ssid);
        scan[wifiPos.sel].known = false;
      }
      break;
    case Screen::Keyboard: kbSubmit(); break;
    default: break;
  }
}

void onLongBack() {
  PlayerState ps = playerGet();
  switch (screen) {
    case Screen::Now:
      titleStartMs = millis();
      if (ps.mode == PlayMode::Radio || pendingRadio) stepStation(-1);
      else if (ps.mode == PlayMode::File) {
        if (ps.pos > 5) playCurrent();   // restart the song, like most players
        else nextTrack(-1, false);
      }
      break;
    case Screen::Keyboard: screen = kbFor == KbFor::Search ? Screen::Radio : Screen::Wifi; break;   // cancel
    default: screen = Screen::Home; break;
  }
}

// ================================================================ boot screen
void bootScreen() {
  static const char *lines[] = {"> init display ......... OK", "> mount sd card ........", "> load config ..........",
                                "> audio engine .........", "> ready_"};
  drawGridBg(N_CYAN);
  textCenter("MUSIC//PLAYER", 120, F_BIG, c565(N_CYAN));
  textCenter("cyber deck " FW_VERSION, 140, F_SMALL, c565(N_MAGENTA));
  for (int i = 0; i < 5; i++) text(lines[i], 20, 186 + i * 16, F_SMALL, i == 4 ? c565(N_GREEN) : C_SOFT);
  gfx->flush();
}

// ================================================================ setup / loop
void setup() {
  Serial.begin(115200);
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  pinMode(PIN_ENC_PUSH, INPUT_PULLUP);
  pinMode(PIN_KEY_K0, INPUT_PULLUP);
  attachInterrupt(PIN_ENC_A, encISR, CHANGE);
  attachInterrupt(PIN_ENC_B, encISR, CHANGE);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_BATT, ADC_11db);
  ledcAttach(PIN_TFT_BL, 5000, 8);
  setBacklight(0);
  delay(200);
  Serial.printf("\n=== ESP32-S3 music player %s ===\nPSRAM %u bytes\n", FW_VERSION, ESP.getPsramSize());

  loadSettings();
  if (!gfx->begin(40000000)) Serial.println("Display init failed");
  gfx->setUTF8Print(true);
  gfx->setTextWrap(false);
  bootScreen();
  setBacklight(settings.brightness);

  sdBegin();
  loadConfig();
  playerBegin(settings.volume);
  readBattery();
  if (!wifiNets.empty()) wifiStart();   // connect early so radio is ready
  lastInput = millis();
}

void loop() {
  pollKey(keyPush);
  pollKey(keyBack);
  int turn = takeEncoder();
  bool sp = takeShort(keyPush), lp = takeLong(keyPush), sb = takeShort(keyBack), lb = takeLong(keyBack);
  bool anyInput = turn || sp || lp || sb || lb || keyPush.down || keyBack.down;

  if (anyInput) {
    lastInput = millis();
    if (asleep) {   // the first input only wakes the screen
      if (!keyPush.down && !keyBack.down) {
        asleep = false;
        setBacklight(settings.brightness);
        dirty = true;
      }
      return;
    }
    if (turn) onTurn(turn);
    if (sp) onPush();
    if (sb) onBack();
    if (lp) onLongPush();
    if (lb) onLongBack();
    dirty = true;
  }

  uint16_t sleepSec = SLEEP_OPTIONS[settings.sleepIndex];
  if (!asleep && sleepSec && screen != Screen::Keyboard && millis() - lastInput > sleepSec * 1000UL) {
    asleep = true;
    setBacklight(0);
  }

  if (playerTakeEof() && !order.empty()) nextTrack(1, true);

  // radio: tune in once WiFi is up
  if (pendingRadio) {
    if (wifiConnected()) {
      pendingRadio = false;
      if (nowIdx >= 0 && nowIdx < (int)nowList.size()) playerPlayUrl(nowList[nowIdx].url.c_str(), nowList[nowIdx].name.c_str());
    } else if (!wifiConnecting()) {
      pendingRadio = false;
      toast(wifiStatusText());
    }
  }

  // a WiFi join finished
  bool joining = wifiConnecting();
  if (wifiWasConnecting && !joining) {
    if (wifiConnected()) toast("Linked: " + WiFi.SSID());
    else if (screen == Screen::Wifi) toast(wifiLastFailed() ? "Couldn't join. Wrong password?" : "WiFi failed");
    joiningSsid = "";
    if (screen == Screen::Wifi) { scan.clear(); wifiScanStart(); }
  }
  wifiWasConnecting = joining;

  // the recorder stopped on its own (stream lost, SD full...)
  static bool wasRecording = false;
  bool rec = recorderActive();
  if (wasRecording && !rec) {
    RecorderState r = recorderGet();
    if (r.error[0]) toast(String("Recording stopped: ") + r.error);
  }
  wasRecording = rec;

  // battery: save the recording when the battery is nearly empty
  static uint32_t battAt = 0;
  if (millis() - battAt > 1000) {
    battAt = millis();
    readBattery();
    if (battVolts > 2.5f && battVolts < 3.30f) {
      if (!lowBattSince) lowBattSince = millis();
      if (millis() - lowBattSince > 10000 && recorderActive()) {
        recorderStop();
        toast("Battery low: recording saved");
      }
    } else {
      lowBattSince = 0;
    }
  }

  if (settingsDirtyAt && millis() - settingsDirtyAt > 3000) {
    settingsDirtyAt = 0;
    saveSettings();
  }

  // redraw on input, on player changes, and regularly while something moves
  static uint32_t drawAt = 0;
  PlayerState ps = playerGet();
  if (ps.version != lastPlayerVersion) { lastPlayerVersion = ps.version; titleStartMs = millis(); dirty = true; }
  bool animating = (screen == Screen::Now) || (ps.running && !ps.paused) || screen == Screen::Wifi ||
                   screen == Screen::Keyboard || listWaiting || catsWaiting || millis() < toastUntil ||
                   millis() - volumeShownAt < 1300 || recorderActive();
  uint32_t period = animating ? 50 : 500;   // the header cursor blinks even when idle
  if (millis() - drawAt > period) dirty = true;
  if (dirty && !asleep) {
    dirty = false;
    drawAt = millis();
    render();
  }
  delay(3);
}
