// ESP32-S3 music player
//
// Plays MP3, M4A/AAC, FLAC, OGG Vorbis, Opus and WAV from the SD card, plays internet radio,
// and records radio to the SD card split per track, with the title and artist saved in the
// file name, an ID3 tag and a track list.
//
// Controls (EC11 encoder + K0 key):
//   Everywhere:   turn = move, PUSH = select, K0 = back
//   Home:         hold PUSH on the Now Playing card = stop
//   Now playing:  turn = volume
//     music:      PUSH = pause / play, hold PUSH = next track, hold K0 = previous track
//     radio:      PUSH = start / stop recording, hold PUSH = next station, hold K0 = previous station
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

// ================================================================ theme
#define F_SMALL u8g2_font_helvR08_te
#define F_BODY u8g2_font_helvR10_te
#define F_BODYB u8g2_font_helvB10_te
#define F_ITEM u8g2_font_helvR12_te
#define F_ITEMB u8g2_font_helvB12_te
#define F_TITLE u8g2_font_helvB14_te
#define F_BIG u8g2_font_helvB18_te

struct RGB { uint8_t r, g, b; };
static const RGB BG_TOP = {18, 20, 34}, BG_BOT = {6, 7, 12};
static const uint16_t C_BG = RGB565(10, 11, 18);
static const uint16_t C_CARD = RGB565(30, 33, 50);
static const uint16_t C_CARD2 = RGB565(42, 46, 68);
static const uint16_t C_TEXT = RGB565(245, 246, 250);
static const uint16_t C_SOFT = RGB565(196, 200, 214);
static const uint16_t C_DIM = RGB565(128, 134, 156);
static const uint16_t C_REC = RGB565(255, 64, 80);
static const uint16_t C_OK = RGB565(70, 220, 130);
static const uint16_t C_WARN = RGB565(255, 196, 60);

// section accents
static const RGB A_MUSIC = {168, 92, 255}, A_RADIO = {255, 140, 50}, A_REC = {255, 70, 90}, A_SET = {40, 200, 190},
                 A_NOW = {70, 170, 255};
uint16_t c565(RGB c) { return RGB565(c.r, c.g, c.b); }
RGB mix(RGB a, RGB b, float t) {
  return {(uint8_t)(a.r + (b.r - a.r) * t), (uint8_t)(a.g + (b.g - a.g) * t), (uint8_t)(a.b + (b.b - a.b) * t)};
}
RGB dark(RGB c, float k) { return {(uint8_t)(c.r * k), (uint8_t)(c.g * k), (uint8_t)(c.b * k)}; }

RGB hueColor(float h) {   // soft bright colour from a hue 0..360
  float x = 1 - fabsf(fmodf(h / 60.0f, 2) - 1);
  float r = 0, g = 0, b = 0;
  if (h < 60) { r = 1; g = x; } else if (h < 120) { r = x; g = 1; } else if (h < 180) { g = 1; b = x; }
  else if (h < 240) { g = x; b = 1; } else if (h < 300) { r = x; b = 1; } else { r = 1; b = x; }
  return {(uint8_t)(80 + r * 175), (uint8_t)(80 + g * 175), (uint8_t)(80 + b * 175)};
}

RGB colorFor(const char *s) {   // stable colour per title / station
  uint32_t h = 5381;
  while (*s) h = h * 33 + (uint8_t)*s++;
  return hueColor(h % 360);
}

void vGradient(int x, int y, int w, int h, RGB top, RGB bot) {
  for (int i = 0; i < h; i++) gfx->drawFastHLine(x, y + i, w, c565(mix(top, bot, (float)i / h)));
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
    String test = t + "...";
    if (textWidth(test.c_str()) <= maxW) return test;
  }
  return "...";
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
  int32_t t = (int32_t)(millis() - startMs) - 1500;   // hold still for 1.5 s
  int off = t <= 0 ? 0 : (t / 30) % cycle;
  gfx->setCursor(12 - off, baseline);
  gfx->print(s);
  gfx->setCursor(12 - off + cycle, baseline);
  gfx->print(s);
}

String mmss(uint32_t sec) {
  char b[16];
  if (sec >= 3600) snprintf(b, sizeof b, "%u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60);
  else snprintf(b, sizeof b, "%u:%02u", sec / 60, sec % 60);
  return b;
}

// ================================================================ icons
void iconNote(int cx, int cy, int s, uint16_t c) {   // s ~ height
  int r = s / 5;
  gfx->fillCircle(cx - s / 4, cy + s / 3, r, c);
  gfx->fillCircle(cx + s / 4 + 1, cy + s / 4, r, c);
  gfx->fillRect(cx - s / 4 + r - 2, cy - s / 2, 3, s / 3 + s / 2, c);
  gfx->fillRect(cx + s / 4 + r - 1, cy - s / 2 + 3, 3, s / 4 + s / 2 - 3, c);
  for (int i = 0; i < 4; i++) gfx->drawLine(cx - s / 4 + r - 2, cy - s / 2 + i, cx + s / 4 + r + 1, cy - s / 2 + 3 + i, c);
}

void iconRadio(int cx, int cy, int s, uint16_t c, uint16_t bg) {
  int w = s, h = s * 2 / 3;
  gfx->fillRoundRect(cx - w / 2, cy - h / 2 + 3, w, h, 4, c);
  gfx->fillCircle(cx - w / 5, cy + 3, h / 4, bg);
  gfx->fillCircle(cx - w / 5, cy + 3, h / 8, c);
  for (int i = 0; i < 3; i++) gfx->drawFastHLine(cx + w / 10, cy - h / 6 + 3 + i * (h / 5), w / 3, bg);
  gfx->drawLine(cx - w / 3, cy - h / 2 + 3, cx + w / 4, cy - h / 2 - s / 5, c);
  gfx->drawLine(cx - w / 3 + 1, cy - h / 2 + 3, cx + w / 4 + 1, cy - h / 2 - s / 5, c);
}

void iconRec(int cx, int cy, int s, uint16_t c) {
  gfx->drawCircle(cx, cy, s / 2, c);
  gfx->drawCircle(cx, cy, s / 2 - 1, c);
  gfx->fillCircle(cx, cy, s / 3, c);
}

void iconGear(int cx, int cy, int s, uint16_t c, uint16_t bg) {
  int r = s / 2 - 3;
  for (int i = 0; i < 8; i++) {
    float a = i * PI / 4;
    gfx->fillCircle(cx + r * cosf(a), cy + r * sinf(a), s / 9 + 1, c);
  }
  gfx->fillCircle(cx, cy, r, c);
  gfx->fillCircle(cx, cy, r / 2, bg);
}

void iconFolder(int x, int y, int s, uint16_t c) {   // x,y top-left
  gfx->fillRoundRect(x, y, s * 2 / 5, s / 4, 2, c);
  gfx->fillRoundRect(x, y + s / 6, s, s * 2 / 3, 3, c);
}

void iconWifi(int cx, int cy, int s, int bars, uint16_t on, uint16_t off) {   // cy = bottom dot
  gfx->fillCircle(cx, cy, 2, bars > 0 ? on : off);
  for (int i = 1; i <= 3; i++) {
    int r = i * s / 3;
    gfx->fillArc(cx, cy, r, r - 2, 225, 315, bars > i ? on : off);
  }
}

void iconLock(int x, int y, uint16_t c) {   // x,y top-left, 8x10
  gfx->drawRoundRect(x + 1, y, 6, 7, 3, c);
  gfx->fillRect(x, y + 4, 8, 6, c);
}

void iconPlay(int cx, int cy, int s, uint16_t c) { gfx->fillTriangle(cx - s / 3, cy - s / 2, cx - s / 3, cy + s / 2, cx + s / 2, cy, c); }
void iconPause(int cx, int cy, int s, uint16_t c) {
  gfx->fillRoundRect(cx - s / 2, cy - s / 2, s / 3, s, 2, c);
  gfx->fillRoundRect(cx + s / 6, cy - s / 2, s / 3, s, 2, c);
}
void iconSkip(int cx, int cy, int s, bool fwd, uint16_t c) {
  int d = fwd ? 1 : -1;
  gfx->fillTriangle(cx - d * s / 2, cy - s / 3, cx - d * s / 2, cy + s / 3, cx, cy, c);
  gfx->fillTriangle(cx, cy - s / 3, cx, cy + s / 3, cx + d * s / 2, cy, c);
  gfx->fillRect(fwd ? cx + s / 2 : cx - s / 2 - 2, cy - s / 3, 3, s * 2 / 3 + 1, c);
}

// ================================================================ app state
enum class Screen { Home, Browser, Radio, Now, Settings, Wifi, Keyboard, About };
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
ListPos homePos;   // 0 = Now Playing card (if shown), then 4 tiles
// browser
struct Entry { String name; bool dir; };
std::vector<Entry> entries;
String curDir = "/";
String browseRoot = "/";
ListPos browsePos;
// playlist
std::vector<String> playlist;
std::vector<int> order;
int orderPos = 0;
// radio
ListPos radioPos;
int currentStation = -1;
int pendingStation = -1;   // waiting for WiFi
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
  currentStation = -1;
  pendingStation = -1;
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

void playStation(int i) {
  if (stations.empty()) return;
  i = (i + stations.size()) % stations.size();
  if (recorderActive()) recorderStop();
  currentStation = i;
  settings.lastStation = i;
  settingsDirtyAt = millis();
  order.clear();
  if (!wifiConnected()) {
    if (wifiNets.empty()) { toast("Set up WiFi first"); openWifiScreen(); return; }
    pendingStation = i;
    wifiStart();
  } else {
    pendingStation = -1;
    playerPlayUrl(stations[i].url.c_str(), stations[i].name.c_str());
  }
  screen = Screen::Now;
}

// ================================================================ common drawing
void drawBackground(RGB tint, float amount) { vGradient(0, 0, W, H, mix(BG_TOP, tint, amount), BG_BOT); }

void drawStatusIcons(int xRight) {
  int x = xRight;
  int pct = battPercent();
  bool usb = usbPowered();
  uint16_t bc = usb ? c565(A_NOW) : pct < 15 ? C_REC : pct < 35 ? C_WARN : C_OK;
  x -= 26;
  gfx->drawRoundRect(x, 9, 23, 12, 3, C_SOFT);
  gfx->fillRect(x + 23, 12, 2, 6, C_SOFT);
  if (usb) {
    gfx->fillTriangle(x + 13, 10, x + 8, 15, x + 12, 15, bc);
    gfx->fillTriangle(x + 11, 20, x + 16, 15, x + 12, 15, bc);
  } else {
    gfx->fillRoundRect(x + 2, 11, max(2, pct * 19 / 100), 8, 2, bc);
    char b[8];
    snprintf(b, sizeof b, "%d%%", pct);
    x -= textRight(b, x - 4, 19, F_SMALL, C_SOFT) + 6;
  }
  if (wifiConnected() || wifiConnecting()) {
    x -= 16;
    int bars = wifiConnected() ? (WiFi.RSSI() > -60 ? 4 : WiFi.RSSI() > -70 ? 3 : 2) : (millis() / 300) % 5;
    iconWifi(x + 6, 20, 12, bars, C_TEXT, RGB565(70, 74, 96));
  }
  if (recorderActive()) {
    x -= 14;
    gfx->fillCircle(x + 5, 15, 5, (millis() / 500) % 2 ? C_REC : RGB565(110, 24, 32));
  }
}

void drawHeader(const char *title, RGB accent) {
  gfx->fillRoundRect(8, 9, 4, 13, 2, c565(accent));
  text(title, 18, 21, F_ITEMB, C_TEXT, 130);
  drawStatusIcons(W - 6);
}

// Bottom hint chips: "KEY action" pairs
void drawHints(std::initializer_list<std::pair<const char *, const char *>> hints) {
  int x = 6, y = H - 22;
  for (auto &h : hints) {
    gfx->setFont(F_SMALL);
    int kw = textWidth(h.first) + 8, aw = textWidth(h.second);
    if (x + kw + aw + 6 > W) break;
    gfx->fillRoundRect(x, y, kw, 15, 4, C_CARD2);
    text(h.first, x + 4, y + 11, F_SMALL, C_TEXT);
    text(h.second, x + kw + 4, y + 11, F_SMALL, C_DIM);
    x += kw + aw + 12;
  }
}

const int ROW_H = 34, LIST_TOP = 34, LIST_BOTTOM = H - 28;

void drawRow(int y, bool sel, RGB accent) {
  if (sel) {
    gfx->fillRoundRect(6, y + 1, W - 16, ROW_H - 4, 9, c565(dark(accent, 0.45f)));
    gfx->drawRoundRect(6, y + 1, W - 16, ROW_H - 4, 9, c565(accent));
  } else {
    gfx->fillRoundRect(6, y + 1, W - 16, ROW_H - 4, 9, C_CARD);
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
    rowFn(i, y + ROW_H / 2 + 1, i == p.sel);   // vertical centre of the row
  }
  if (count > rows) {
    int trackH = LIST_BOTTOM - top - 4;
    int barH = max(14, trackH * rows / count);
    int barY = top + 2 + (trackH - barH) * p.top / max(1, count - rows);
    gfx->fillRoundRect(W - 6, top + 2, 3, trackH, 1, C_CARD);
    gfx->fillRoundRect(W - 6, barY, 3, barH, 1, c565(accent));
  }
}

void drawEmpty(const char *title, const char *line1, const char *line2, RGB accent) {
  gfx->fillRoundRect(16, 90, W - 32, 120, 14, C_CARD);
  textCenter(title, 128, F_TITLE, c565(accent));
  textCenter(line1, 158, F_BODY, C_SOFT);
  textCenter(line2, 178, F_BODY, C_SOFT);
}

void drawEqualizer(int x, int y, int w, int h, RGB c, bool live) {   // y = bottom
  int bars = 5, bw = w / bars - 2;
  for (int i = 0; i < bars; i++) {
    float t = millis() / 180.0f;
    float v = live ? 0.35f + 0.65f * fabsf(sinf(t * (0.7f + i * 0.23f) + i)) : 0.25f;
    int bh = max(3, (int)(h * v));
    gfx->fillRoundRect(x + i * (bw + 2), y - bh, bw, bh, 1, c565(c));
  }
}

// ================================================================ home
bool homeHasNow() {
  PlayerState ps = playerGet();
  return ps.mode != PlayMode::Idle || pendingStation >= 0;
}

void drawHome() {
  drawBackground(A_NOW, 0.12f);
  drawHeader("Music Player", A_NOW);
  bool hasNow = homeHasNow();
  homePos.sel = constrain(homePos.sel, 0, hasNow ? 4 : 3);
  int top = 34;

  if (hasNow) {
    PlayerState ps = playerGet();
    bool radio = ps.mode == PlayMode::Radio || pendingStation >= 0;
    bool sel = homePos.sel == 0;
    RGB accent = radio ? A_RADIO : A_MUSIC;
    gfx->fillRoundRect(8, top, W - 16, 62, 12, sel ? c565(dark(accent, 0.45f)) : C_CARD);
    if (sel) gfx->drawRoundRect(8, top, W - 16, 62, 12, c565(accent));
    drawEqualizer(20, top + 46, 30, 30, accent, ps.running && !ps.paused);
    String t = radio ? String(ps.station[0] ? ps.station : "Radio") : String(ps.title[0] ? ps.title : "Now Playing");
    String sub = radio ? String(ps.streamTitle[0] ? ps.streamTitle : (ps.connecting || pendingStation >= 0 ? "Connecting..." : "Live"))
                       : String(ps.artist[0] ? ps.artist : (ps.paused ? "Paused" : "Playing"));
    text("NOW PLAYING", 62, top + 16, F_SMALL, c565(accent));
    text(t.c_str(), 62, top + 34, F_ITEMB, C_TEXT, W - 80);
    text(sub.c_str(), 62, top + 51, F_BODY, C_SOFT, W - 80);
    if (!radio && ps.dur) {
      gfx->fillRoundRect(62, top + 56, W - 82, 2, 1, C_CARD2);
      gfx->fillRoundRect(62, top + 56, (W - 82) * min(ps.pos, ps.dur) / ps.dur, 2, 1, c565(accent));
    }
    if (recorderActive()) gfx->fillCircle(W - 22, top + 14, 4, (millis() / 500) % 2 ? C_REC : RGB565(110, 24, 32));
    top += 70;
  }

  // 2x2 tiles
  struct Tile { const char *name; RGB accent; };
  static const Tile tiles[4] = {{"Music", A_MUSIC}, {"Radio", A_RADIO}, {"Recordings", A_REC}, {"Settings", A_SET}};
  int gap = 8, tw = (W - 16 - gap) / 2, th = (H - 30 - top - gap) / 2;
  for (int i = 0; i < 4; i++) {
    int x = 8 + (i % 2) * (tw + gap), y = top + (i / 2) * (th + gap);
    bool sel = homePos.sel == i + (hasNow ? 1 : 0);
    RGB a = tiles[i].accent;
    if (sel) {
      gfx->fillRoundRect(x, y, tw, th, 14, c565(dark(a, 0.42f)));
      vGradient(x + 6, y + 3, tw - 12, th / 2, dark(a, 0.62f), dark(a, 0.42f));
      gfx->drawRoundRect(x, y, tw, th, 14, c565(a));
      gfx->drawRoundRect(x + 1, y + 1, tw - 2, th - 2, 13, c565(a));
    } else {
      gfx->fillRoundRect(x, y, tw, th, 14, C_CARD);
    }
    uint16_t ic = sel ? C_TEXT : c565(a);
    uint16_t ibg = sel ? c565(dark(a, 0.42f)) : C_CARD;
    int icy = y + th / 2 - 10, isz = min(th / 2, 40);
    if (i == 0) iconNote(x + tw / 2, icy, isz, ic);
    else if (i == 1) iconRadio(x + tw / 2, icy, isz, ic, ibg);
    else if (i == 2) iconRec(x + tw / 2, icy, isz - 4, ic);
    else iconGear(x + tw / 2, icy, isz - 2, ic, ibg);
    textCenter(tiles[i].name, y + th - 14, F_BODYB, sel ? C_TEXT : C_SOFT, tw - 8, x + tw / 2);
  }
  if (!sdMounted()) textCenter("No SD card found", H - 34, F_BODYB, C_WARN);
  if (hasNow && homePos.sel == 0) drawHints({{"PUSH", "open"}, {"HOLD", "stop"}});
  else drawHints({{"TURN", "move"}, {"PUSH", "open"}});
}

// ================================================================ lists
void drawBrowser() {
  bool rec = browseRoot.startsWith("/Recordings");
  RGB accent = rec ? A_REC : A_MUSIC;
  drawBackground(accent, 0.10f);
  String title = curDir == "/" ? "Music" : curDir.substring(curDir.lastIndexOf('/') + 1);
  drawHeader(title.c_str(), accent);
  if (entries.empty()) {
    if (rec) drawEmpty("No recordings yet", "Play a radio station and", "press PUSH to record.", accent);
    else drawEmpty("No music here", "Copy mp3, m4a, flac, ogg,", "opus or wav files to the card.", accent);
  }
  drawList(browsePos, entries.size(), accent, [&](int i, int cy, bool sel) {
    if (entries[i].dir) iconFolder(16, cy - 8, 18, sel ? C_WARN : RGB565(200, 160, 70));
    else iconNote(25, cy, 16, sel ? C_TEXT : c565(accent));
    String n = entries[i].name;
    if (!entries[i].dir) { int dot = n.lastIndexOf('.'); if (dot > 0) n = n.substring(0, dot); }
    text(n.c_str(), 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, W - 62);
  });
  drawHints({{"PUSH", "play"}, {"K0", "back"}});
}

void drawRadio() {
  drawBackground(A_RADIO, 0.10f);
  drawHeader("Radio", A_RADIO);
  if (stations.empty()) drawEmpty("No stations", "Add Name|URL lines to", "stations.txt on the card.", A_RADIO);
  bool playingRadio = playerGet().mode == PlayMode::Radio;
  drawList(radioPos, stations.size(), A_RADIO, [&](int i, int cy, bool sel) {
    bool on = i == currentStation && playingRadio;
    RGB c = colorFor(stations[i].name.c_str());
    gfx->fillCircle(26, cy, 11, c565(sel ? c : dark(c, 0.6f)));
    char ini[2] = {stations[i].name[0], 0};
    textCenter(ini, cy + 5, F_BODYB, C_BG, 20, 26);
    text(stations[i].name.c_str(), 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, W - (on ? 84 : 62));
    if (on) drawEqualizer(W - 40, cy + 7, 20, 14, A_RADIO, true);
  });
  drawHints({{"PUSH", "play"}, {"K0", "back"}});
}

// ================================================================ now playing
void drawDisc(int cx, int cy, int r, RGB label, bool spinning) {
  static float angle = 0;
  if (spinning) angle += 0.10f;
  gfx->fillCircle(cx + 3, cy + 5, r, RGB565(4, 4, 8));   // shadow
  gfx->fillCircle(cx, cy, r, RGB565(22, 22, 28));
  for (int g = r - 5; g > r * 2 / 5; g -= 5) gfx->drawCircle(cx, cy, g, RGB565(36, 36, 44));
  for (int k = 0; k < 2; k++) {   // sheen that turns with the record
    float a0 = angle * 57.3f + k * 180;
    gfx->fillArc(cx, cy, r - 4, r * 2 / 5 + 4, fmodf(a0, 360), fmodf(a0 + 28, 360), RGB565(58, 58, 72));
  }
  gfx->fillCircle(cx, cy, r * 2 / 5, c565(label));
  gfx->fillCircle(cx, cy, r * 2 / 5 - 4, c565(dark(label, 0.8f)));
  gfx->fillCircle(cx + (r / 4) * cosf(angle), cy + (r / 4) * sinf(angle), 3, c565(mix(label, {255, 255, 255}, 0.5f)));
  gfx->fillCircle(cx, cy, 4, C_BG);
}

void drawVolumePopup(uint8_t vol) {
  int w = 150, h = 74, x = (W - w) / 2, y = 120;
  gfx->fillRoundRect(x + 3, y + 4, w, h, 14, RGB565(0, 0, 0));
  gfx->fillRoundRect(x, y, w, h, 14, C_CARD2);
  gfx->fillRect(x + 16, y + 20, 7, 12, C_TEXT);
  gfx->fillTriangle(x + 22, y + 26, x + 32, y + 14, x + 32, y + 38, C_TEXT);
  if (vol > 0) gfx->fillArc(x + 32, y + 26, 11, 9, 300, 360, C_TEXT), gfx->fillArc(x + 32, y + 26, 11, 9, 0, 60, C_TEXT);
  if (vol > 10) gfx->fillArc(x + 32, y + 26, 16, 14, 300, 360, C_TEXT), gfx->fillArc(x + 32, y + 26, 16, 14, 0, 60, C_TEXT);
  char b[8];
  snprintf(b, sizeof b, "%d", vol * 100 / 21);
  text(b, x + 62, y + 38, F_BIG, C_TEXT);
  gfx->setFont(F_BIG);
  text("%", x + 66 + textWidth(b), y + 38, F_BODY, C_DIM);
  gfx->fillRoundRect(x + 14, y + 54, w - 28, 8, 4, C_CARD);
  gfx->fillRoundRect(x + 14, y + 54, max(8, (w - 28) * vol / 21), 8, 4, c565(A_NOW));
}

void drawNow() {
  PlayerState ps = playerGet();
  RecorderState rec = recorderGet();
  bool radio = ps.mode == PlayMode::Radio || pendingStation >= 0;
  const char *stationName = ps.station[0] ? ps.station
                            : currentStation >= 0 && currentStation < (int)stations.size() ? stations[currentStation].name.c_str()
                                                                                              : "Radio";
  RGB theme = radio ? colorFor(stationName) : colorFor(ps.title[0] ? ps.title : "x");
  drawBackground(theme, 0.38f);
  drawHeader(radio ? "Radio" : "Now Playing", radio ? A_RADIO : A_MUSIC);

  drawDisc(W / 2, 104, 64, theme, ps.running && !ps.paused);
  if (ps.paused) {
    gfx->fillCircle(W / 2, 104, 20, RGB565(0, 0, 0));
    iconPause(W / 2, 104, 16, C_TEXT);
  }

  if (radio && rec.active) {   // REC badge
    bool blink = (millis() / 500) % 2;
    gfx->fillRoundRect(8, 32, 70, 20, 10, blink ? C_REC : RGB565(150, 30, 40));
    gfx->fillCircle(19, 42, 4, C_TEXT);
    String t = mmss((millis() - rec.startedMs) / 1000);
    text(t.c_str(), 28, 47, F_BODYB, C_TEXT);
    char b[24];
    snprintf(b, sizeof b, "%.1f MB", rec.bytes / 1048576.0f);
    textRight(b, W - 8, 46, F_BODYB, C_TEXT);
    snprintf(b, sizeof b, "%u song%s", rec.tracks, rec.tracks == 1 ? "" : "s");
    textRight(b, W - 8, 60, F_SMALL, C_SOFT);
  }

  int y = 196;
  if (radio) {
    textMarquee(stationName, y, F_TITLE, C_TEXT, titleStartMs);
    String line;
    uint16_t lc = C_SOFT;
    if (pendingStation >= 0) { line = wifiConnecting() ? "Connecting to WiFi..." : wifiStatusText(); lc = C_WARN; }
    else if (ps.connecting) { line = "Tuning in..."; lc = C_WARN; }
    else if (ps.error[0]) { line = ps.error; lc = C_WARN; }
    else line = ps.streamTitle[0] ? ps.streamTitle : "Live radio";
    textMarquee(line.c_str(), y + 22, F_ITEM, lc, titleStartMs);
    char b[32];
    if (ps.bitrate) snprintf(b, sizeof b, "%u kbps %s", (unsigned)(ps.bitrate / 1000), ps.codec);
    else snprintf(b, sizeof b, "%s", ps.codec);
    gfx->setFont(F_BODY);
    int bw = textWidth(b), total = 38 + 6 + bw, x0 = (W - total) / 2;
    gfx->fillRoundRect(x0, y + 33, 38, 15, 7, C_REC);
    textCenter("LIVE", y + 44, F_SMALL, C_TEXT, 36, x0 + 19);
    text(b, x0 + 44, y + 45, F_BODY, C_DIM);
  } else {
    textMarquee(ps.title[0] ? ps.title : "Nothing playing", y, F_TITLE, C_TEXT, titleStartMs);
    String sub = ps.artist[0] ? String(ps.artist) : String("");
    if (ps.album[0]) sub += sub.length() ? String("  -  ") + ps.album : String(ps.album);
    if (ps.error[0]) textCenter(ps.error, y + 21, F_BODY, C_WARN);
    else textMarquee(sub.c_str(), y + 21, F_BODY, C_SOFT, titleStartMs);
    int py = y + 34, px = 16, pw = W - 32;
    gfx->fillRoundRect(px, py, pw, 4, 2, RGB565(50, 54, 72));
    int kx = ps.dur ? px + pw * min(ps.pos, ps.dur) / ps.dur : px;
    gfx->fillRoundRect(px, py, kx - px + 2, 4, 2, c565(theme));
    gfx->fillCircle(kx, py + 2, 5, C_TEXT);
    text(mmss(ps.pos).c_str(), px, py + 18, F_SMALL, C_DIM);
    String d = ps.dur ? "-" + mmss(ps.dur - min(ps.pos, ps.dur)) : String("");
    textRight(d.c_str(), px + pw, py + 18, F_SMALL, C_DIM);
    if (!order.empty()) {
      char b[24];
      snprintf(b, sizeof b, "%d of %d%s", orderPos + 1, (int)order.size(), settings.shuffle ? "  shuffle" : "");
      textCenter(b, py + 18, F_SMALL, C_DIM, 120);
    }
  }

  // transport row: hold K0 / PUSH / hold PUSH
  int ty = H - 52;
  iconSkip(W / 2 - 64, ty, 16, false, C_SOFT);
  gfx->fillCircle(W / 2, ty, 18, radio && rec.active ? C_REC : C_TEXT);
  if (radio) gfx->fillCircle(W / 2, ty, rec.active ? 6 : 8, rec.active ? C_TEXT : C_REC);
  else if (ps.paused || !ps.running) iconPlay(W / 2 + 2, ty, 16, C_BG);
  else iconPause(W / 2, ty, 14, C_BG);
  iconSkip(W / 2 + 64, ty, 16, true, C_SOFT);
  textCenter("hold K0", ty + 30, F_SMALL, C_DIM, 60, W / 2 - 64);
  textCenter(radio ? (rec.active ? "stop rec" : "record") : "push", ty + 30, F_SMALL, C_DIM, 60);
  textCenter("hold push", ty + 30, F_SMALL, C_DIM, 60, W / 2 + 64);

  // volume: thin bar at the very bottom, popup while turning
  gfx->fillRect(0, H - 3, W, 3, RGB565(30, 32, 46));
  gfx->fillRect(0, H - 3, W * ps.volume / 21, 3, c565(A_NOW));
  if (millis() - volumeShownAt < 1200) drawVolumePopup(ps.volume);
}

// ================================================================ settings / about
enum SetItem { S_WIFI, S_BRIGHT, S_SLEEP, S_SHUFFLE, S_REPEAT, S_RELOAD, S_ABOUT, S_COUNT };

String settingValue(int i) {
  switch (i) {
    case S_WIFI: return wifiConnected() ? WiFi.SSID() : wifiConnecting() ? String("Joining...") : wifiNets.empty() ? String("Set up") : String("Off");
    case S_BRIGHT: return String(settings.brightness) + "%";
    case S_SLEEP: {
      uint16_t s = SLEEP_OPTIONS[settings.sleepIndex];
      return s == 0 ? String("Never") : s < 60 ? String(s) + " s" : String(s / 60) + " min";
    }
    case S_SHUFFLE: return settings.shuffle ? "On" : "Off";
    case S_REPEAT: return settings.repeatAll ? "All" : "Off";
  }
  return "";
}

void drawSettings() {
  static const char *names[] = {"WiFi", "Brightness", "Screen off", "Shuffle", "Repeat", "Reload SD card", "About"};
  drawBackground(A_SET, 0.10f);
  drawHeader("Settings", A_SET);
  drawList(setPos, S_COUNT, A_SET, [&](int i, int cy, bool sel) {
    uint16_t ic = sel ? C_TEXT : c565(A_SET);
    uint16_t rowBg = sel ? c565(dark(A_SET, 0.45f)) : C_CARD;
    switch (i) {
      case S_WIFI: iconWifi(24, cy + 6, 14, 4, ic, ic); break;
      case S_BRIGHT:
        gfx->fillCircle(24, cy, 5, ic);
        for (int k = 0; k < 8; k++)
          gfx->drawLine(24 + 7 * cosf(k * PI / 4), cy + 7 * sinf(k * PI / 4), 24 + 9 * cosf(k * PI / 4), cy + 9 * sinf(k * PI / 4), ic);
        break;
      case S_SLEEP: gfx->fillCircle(24, cy, 8, ic); gfx->fillCircle(28, cy - 3, 7, rowBg); break;
      case S_SHUFFLE:
        gfx->drawLine(16, cy - 5, 31, cy + 5, ic); gfx->drawLine(16, cy + 5, 31, cy - 5, ic);
        gfx->fillTriangle(31, cy - 8, 31, cy - 2, 35, cy - 5, ic); gfx->fillTriangle(31, cy + 2, 31, cy + 8, 35, cy + 5, ic);
        break;
      case S_REPEAT: gfx->drawRoundRect(15, cy - 6, 19, 12, 5, ic); gfx->fillTriangle(26, cy - 9, 26, cy - 3, 31, cy - 6, ic); break;
      case S_RELOAD: gfx->fillRoundRect(17, cy - 9, 14, 18, 2, ic); gfx->fillRect(20, cy - 9, 8, 4, rowBg); break;
      default: gfx->fillCircle(24, cy, 9, ic); textCenter("i", cy + 5, F_BODYB, rowBg, 10, 24); break;
    }
    text(names[i], 44, cy + 5, sel ? F_ITEMB : F_ITEM, sel ? C_TEXT : C_SOFT, 110);
    String v = settingValue(i);
    if (v.length()) {
      gfx->setFont(F_BODYB);
      String vf = fit(v.c_str(), 76);
      int w = textWidth(vf.c_str());
      bool ed = sel && editing;
      gfx->fillRoundRect(W - 22 - w - 10, cy - 10, w + 16, 20, 10, ed ? c565(A_SET) : C_CARD2);
      text(vf.c_str(), W - 22 - w - 2, cy + 5, F_BODYB, ed ? C_BG : C_TEXT);
    } else {
      gfx->fillTriangle(W - 26, cy - 5, W - 26, cy + 5, W - 20, cy, C_DIM);   // chevron
    }
  });
  if (editing) drawHints({{"TURN", "change"}, {"PUSH", "done"}});
  else drawHints({{"PUSH", "select"}, {"K0", "back"}});
}

void drawAbout() {
  drawBackground(A_SET, 0.10f);
  drawHeader("About", A_SET);
  gfx->fillRoundRect(10, 40, W - 20, 230, 14, C_CARD);
  char b[64];
  int y = 66;
  auto row = [&](const char *k, const String &v) {
    text(k, 22, y, F_BODY, C_DIM);
    gfx->setFont(F_BODYB);
    String vf = fit(v.c_str(), 120);
    textRight(vf.c_str(), W - 22, y, F_BODYB, C_TEXT);
    y += 26;
  };
  snprintf(b, sizeof b, "%.2f V  (%d%%)", battVolts, battPercent());
  row("Battery", usbPowered() ? String("USB power") : String(b));
  if (sdMounted()) snprintf(b, sizeof b, "%llu MB", SD.cardSize() / 1048576);
  row("SD card", sdMounted() ? String(b) : String("not found"));
  row("WiFi", wifiConnected() ? WiFi.SSID() : String("not connected"));
  row("IP address", wifiConnected() ? WiFi.localIP().toString() : String("-"));
  row("Stations", String(stations.size()));
  row("Saved WiFi", String(wifiNets.size()));
  row("Free memory", String(ESP.getFreePsram() / 1024) + " KB");
  row("Firmware", FW_VERSION);
  drawHints({{"K0", "back"}});
}

// ================================================================ wifi screen
void drawWifi() {
  drawBackground(A_SET, 0.10f);
  drawHeader("WiFi", A_SET);
  gfx->fillRoundRect(8, 32, W - 16, 40, 10, C_CARD);
  String l1, l2;
  uint16_t c1;
  if (wifiConnecting()) { l1 = "Joining " + (joiningSsid.length() ? joiningSsid : String("WiFi")) + "..."; l2 = "This takes a few seconds"; c1 = C_WARN; }
  else if (wifiConnected()) { l1 = "Connected to " + WiFi.SSID(); l2 = WiFi.localIP().toString(); c1 = C_OK; }
  else { l1 = "Not connected"; l2 = "Pick your network below"; c1 = C_SOFT; }
  iconWifi(28, 62, 18, wifiConnected() ? 4 : 0, c565(A_SET), RGB565(70, 74, 96));
  text(l1.c_str(), 48, 50, F_BODYB, c1, W - 66);
  text(l2.c_str(), 48, 65, F_SMALL, C_DIM, W - 66);

  bool scanningNow = wifiScanning();
  if (!scanningNow && scan.empty()) scan = wifiScanResults();
  int count = scan.size() + 1;   // last row = search again
  wifiPos.sel = constrain(wifiPos.sel, 0, count - 1);

  drawList(wifiPos, count, A_SET, [&](int i, int cy, bool sel) {
    uint16_t ic = sel ? C_TEXT : c565(A_SET);
    if (i == (int)scan.size()) {
      text(scanningNow ? "Searching..." : "Search again", 44, cy + 5, F_ITEM, sel ? C_TEXT : C_SOFT);
      if (scanningNow) {
        float a = fmodf(millis() / 3.0f, 360);
        gfx->fillArc(24, cy, 8, 5, a, a + 90, ic);
        gfx->fillArc(24, cy, 8, 5, fmodf(a + 180, 360), fmodf(a + 270, 360), ic);
      } else {
        gfx->fillArc(24, cy, 8, 6, 40, 320, ic);
        gfx->fillTriangle(30, cy - 9, 30, cy - 2, 34, cy - 5, ic);
      }
      return;
    }
    auto &n = scan[i];
    int bars = n.rssi > -55 ? 4 : n.rssi > -67 ? 3 : n.rssi > -78 ? 2 : 1;
    iconWifi(24, cy + 6, 14, bars, ic, RGB565(70, 74, 96));
    bool current = wifiConnected() && WiFi.SSID() == n.ssid;
    int right = W - 22;
    if (!n.open) { iconLock(right - 8, cy - 5, C_DIM); right -= 14; }
    if (current || n.known) {
      const char *tag = current ? "on" : "saved";
      gfx->setFont(F_SMALL);
      int w = textWidth(tag) + 10;
      gfx->fillRoundRect(right - w, cy - 7, w, 14, 7, current ? C_OK : C_CARD2);
      text(tag, right - w + 5, cy + 4, F_SMALL, current ? C_BG : C_SOFT);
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
static const char *KB_ACTIONS[5] = {"aA", "#+", "space", "del", "OK"};
static const int KB_COLS = 9;

int kbChars() { return strlen(KB_SETS[kbSet]); }
int kbKeys() { return kbChars() + 5; }

void drawKeyboard() {
  drawBackground(A_SET, 0.10f);
  drawHeader("Password", A_SET);
  text(("for " + kbSsid).c_str(), 18, 44, F_BODY, C_DIM, W - 30);
  gfx->fillRoundRect(8, 52, W - 16, 34, 10, C_CARD);
  gfx->drawRoundRect(8, 52, W - 16, 34, 10, c565(A_SET));
  gfx->setFont(F_ITEMB);
  String shown = kbText;
  while (shown.length() && textWidth(shown.c_str()) > W - 44) shown.remove(0, 1);   // keep the end visible
  text(shown.c_str(), 18, 75, F_ITEMB, C_TEXT);
  int cx = 18 + (shown.length() ? textWidth(shown.c_str()) : 0) + 2;
  if ((millis() / 500) % 2) gfx->fillRect(cx, 59, 2, 20, c565(A_SET));
  char n[16];
  snprintf(n, sizeof n, "%d", kbText.length());
  textRight(n, W - 14, 100, F_SMALL, C_DIM);

  int count = kbChars(), kw = 25, kh = 27, gx = (W - KB_COLS * kw) / 2, gy = 106;
  for (int i = 0; i < count; i++) {
    int x = gx + (i % KB_COLS) * kw, y = gy + (i / KB_COLS) * kh;
    bool sel = i == kbSel;
    gfx->fillRoundRect(x + 1, y + 1, kw - 2, kh - 2, 6, sel ? c565(A_SET) : C_CARD);
    char s[2] = {KB_SETS[kbSet][i], 0};
    textCenter(s, y + 19, F_ITEMB, sel ? C_BG : C_TEXT, kw, x + kw / 2);
  }
  int ay = gy + ((count + KB_COLS - 1) / KB_COLS) * kh + 6;
  static const int aw[5] = {36, 36, 64, 42, 42};
  int x = (W - (36 + 36 + 64 + 42 + 42 + 16)) / 2;
  for (int a = 0; a < 5; a++) {
    bool sel = kbSel == count + a;
    uint16_t bg = sel ? c565(A_SET) : a == 4 ? c565(dark(A_SET, 0.55f)) : C_CARD2;
    gfx->fillRoundRect(x, ay, aw[a], 26, 8, bg);
    const char *label = a == 0 ? (kbSet == 1 ? "abc" : "ABC") : a == 1 ? (kbSet == 2 ? "abc" : "#+=") : KB_ACTIONS[a];
    textCenter(label, ay + 18, F_BODYB, sel ? C_BG : C_TEXT, aw[a], x + aw[a] / 2);
    x += aw[a] + 4;
  }
  drawHints({{"PUSH", "type"}, {"K0", "delete"}, {"HOLD", "join"}});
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
    case 4:
      joiningSsid = kbSsid;
      wifiConnectTo(kbSsid, kbText);
      screen = Screen::Wifi;
      return;
  }
  kbSel = kbChars() + action;   // stay on the same action key after switching sets
}

// ================================================================ toast / render
void drawToast() {
  if (millis() > toastUntil) return;
  gfx->setFont(F_BODYB);
  String m = fit(toastMsg.c_str(), W - 44);
  int w = textWidth(m.c_str()) + 28, x = (W - w) / 2, y = H - 76;
  gfx->fillRoundRect(x + 2, y + 3, w, 30, 15, RGB565(0, 0, 0));
  gfx->fillRoundRect(x, y, w, 30, 15, RGB565(235, 238, 245));
  textCenter(m.c_str(), y + 20, F_BODYB, C_BG, W - 40);
}

void render() {
  switch (screen) {
    case Screen::Home: drawHome(); break;
    case Screen::Browser: drawBrowser(); break;
    case Screen::Radio: drawRadio(); break;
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

void onTurn(int d) {
  switch (screen) {
    case Screen::Home: homePos.sel = constrain(homePos.sel + d, 0, homeHasNow() ? 4 : 3); break;
    case Screen::Browser: if (!entries.empty()) browsePos.sel = constrain(browsePos.sel + d, 0, (int)entries.size() - 1); break;
    case Screen::Radio: if (!stations.empty()) radioPos.sel = constrain(radioPos.sel + d, 0, (int)stations.size() - 1); break;
    case Screen::Now:
      settings.volume = constrain((int)settings.volume + d, 0, 21);
      playerSetVolume(settings.volume);
      settingsDirtyAt = millis();
      volumeShownAt = millis();
      break;
    case Screen::Settings:
      if (editing) changeSetting(setPos.sel, d);
      else setPos.sel = constrain(setPos.sel + d, 0, S_COUNT - 1);
      break;
    case Screen::Wifi: wifiPos.sel = constrain(wifiPos.sel + d, 0, (int)scan.size()); break;
    case Screen::Keyboard: kbSel = ((kbSel + d) % kbKeys() + kbKeys()) % kbKeys(); break;
    case Screen::About: break;
  }
}

void openTile(int t) {
  switch (t) {
    case 0:
      if (!sdMounted()) { toast("No SD card"); break; }
      browseRoot = "/";
      loadDir(curDir.startsWith("/Recordings") ? "/" : curDir);   // reopen the last music folder
      screen = Screen::Browser;
      break;
    case 1:
      if (wifiNets.empty()) { toast("Set up WiFi first"); openWifiScreen(); break; }
      wifiStart();
      if (currentStation >= 0) radioPos.sel = currentStation;
      else radioPos.sel = constrain((int)settings.lastStation, 0, max(0, (int)stations.size() - 1));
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
    case Screen::Radio: if (!stations.empty()) playStation(radioPos.sel); titleStartMs = millis(); break;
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
        kbSsid = n.ssid;
        kbText = "";
        kbSel = 0;
        kbSet = 0;
        screen = Screen::Keyboard;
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
        pendingStation = -1;
        currentStation = -1;
        order.clear();
        toast("Stopped");
      }
      break;
    case Screen::Now:
      titleStartMs = millis();
      if (ps.mode == PlayMode::Radio || pendingStation >= 0) playStation(currentStation + 1);
      else if (ps.mode == PlayMode::File) nextTrack(1, false);
      break;
    case Screen::Wifi:
      if (wifiPos.sel < (int)scan.size() && scan[wifiPos.sel].known) {
        wifiForget(scan[wifiPos.sel].ssid);
        toast("Forgot " + scan[wifiPos.sel].ssid);
        scan[wifiPos.sel].known = false;
      }
      break;
    case Screen::Keyboard:
      kbSel = kbChars() + 4;   // OK
      kbPress();
      break;
    default: break;
  }
}

void onLongBack() {
  PlayerState ps = playerGet();
  switch (screen) {
    case Screen::Now:
      titleStartMs = millis();
      if (ps.mode == PlayMode::Radio || pendingStation >= 0) playStation(currentStation - 1);
      else if (ps.mode == PlayMode::File) {
        if (ps.pos > 5) playCurrent();   // restart the song, like most players
        else nextTrack(-1, false);
      }
      break;
    case Screen::Keyboard: screen = Screen::Wifi; break;   // cancel
    default: screen = Screen::Home; break;
  }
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
  drawBackground(A_NOW, 0.3f);
  drawDisc(W / 2, 130, 70, A_MUSIC, false);
  textCenter("Music Player", 240, F_BIG, C_TEXT);
  textCenter("starting...", 262, F_BODY, C_DIM);
  gfx->flush();
  setBacklight(settings.brightness);

  sdBegin();
  loadConfig();
  playerBegin(settings.volume);
  readBattery();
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

  // radio: start the station once WiFi is up
  if (pendingStation >= 0) {
    if (wifiConnected()) {
      int s = pendingStation;
      pendingStation = -1;
      playerPlayUrl(stations[s].url.c_str(), stations[s].name.c_str());
    } else if (!wifiConnecting()) {
      pendingStation = -1;
      toast(wifiStatusText());
    }
  }

  // a WiFi join finished
  bool joining = wifiConnecting();
  if (wifiWasConnecting && !joining) {
    if (wifiConnected()) toast("Connected to " + WiFi.SSID());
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
  bool animating = (screen == Screen::Now && ps.running) || (screen == Screen::Home && ps.running && !ps.paused) ||
                   (screen == Screen::Radio && ps.running) || screen == Screen::Wifi || screen == Screen::Keyboard ||
                   millis() < toastUntil || millis() - volumeShownAt < 1300 || recorderActive();
  uint32_t period = animating ? 60 : 1000;
  if (millis() - drawAt > period) dirty = true;
  if (dirty && !asleep) {
    dirty = false;
    drawAt = millis();
    render();
  }
  delay(4);
}
