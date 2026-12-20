// ESP32-S3 music player
//
// Plays MP3, M4A/AAC, FLAC, OGG Vorbis, Opus and WAV from the SD card, plays internet radio,
// and records radio to the SD card split per track, with the title and artist saved in the
// file name, an ID3 tag and a track list.
//
// Controls (EC11 encoder + K0 key):
//   Lists:        turn = move, PUSH = open / play, K0 = back
//   Now playing:  turn = volume
//     music:      PUSH = pause / play, hold PUSH = next track, hold K0 = previous track
//     radio:      PUSH = start / stop recording, hold PUSH = next station, hold K0 = previous station
//                 K0 = back to the menu (playback continues)
//   Settings:     PUSH = change the item, turn = adjust, PUSH or K0 = done

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <SD.h>
#include <algorithm>
#include <vector>
#include "pins.h"
#include <U8g2lib.h>   // fonts (extended Latin); Arduino_GFX enables u8g2 fonts when this is present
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

// colours
static const uint16_t C_BG = RGB565(8, 10, 16);
static const uint16_t C_PANEL = RGB565(28, 32, 44);
static const uint16_t C_TEXT = RGB565_WHITE;
static const uint16_t C_DIM = RGB565(140, 146, 160);
static const uint16_t C_ACCENT = RGB565(64, 196, 255);
static const uint16_t C_SEL = RGB565(30, 90, 140);
static const uint16_t C_REC = RGB565(240, 50, 50);
static const uint16_t C_OK = RGB565(80, 220, 110);
static const uint16_t C_WARN = RGB565(255, 190, 40);

// ================================================================ input
volatile int32_t encSteps = 0;
volatile uint8_t encState = 0;

void IRAM_ATTR encISR() {
  static const int8_t table[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t s = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  encState = ((encState << 2) | s) & 0x0F;
  encSteps += table[encState];
}

int takeEncoder() {   // detents since last call (4 steps per click)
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

// Cut a UTF-8 string so it fits in maxW pixels, adding "..."
String fit(const char *s, int maxW) {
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

void textCenter(const char *s, int baseline, const uint8_t *font, uint16_t color, int maxW = W - 16) {
  gfx->setFont(font);
  String f = fit(s, maxW);
  int w = textWidth(f.c_str());
  gfx->setTextColor(color);
  gfx->setCursor((W - w) / 2, baseline);
  gfx->print(f);
}

// Word-wrap into up to 2 centred lines
void textCenter2(const char *s, int baseline, int lineH, const uint8_t *font, uint16_t color) {
  gfx->setFont(font);
  int maxW = W - 16;
  if (textWidth(s) <= maxW) { textCenter(s, baseline, font, color); return; }
  String all(s);
  int cut = -1;
  for (int i = 0; i < (int)all.length(); i++)
    if (all[i] == ' ' && textWidth(all.substring(0, i).c_str()) <= maxW) cut = i;
  if (cut < 0) { textCenter(s, baseline, font, color); return; }
  textCenter(all.substring(0, cut).c_str(), baseline, font, color);
  textCenter(all.substring(cut + 1).c_str(), baseline + lineH, font, color);
}

String mmss(uint32_t sec) {
  char b[16];
  if (sec >= 3600) snprintf(b, sizeof b, "%u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60);
  else snprintf(b, sizeof b, "%u:%02u", sec / 60, sec % 60);
  return b;
}

// ================================================================ app state
enum class Screen { Home, Browser, Radio, Now, Settings };
Screen screen = Screen::Home;
bool dirty = true;
uint32_t lastInput = 0;
bool asleep = false;
String toastMsg;
uint32_t toastUntil = 0;

void toast(const String &m) {
  toastMsg = m;
  toastUntil = millis() + 2500;
  dirty = true;
  Serial.println("toast: " + m);
}

struct ListPos { int sel = 0, top = 0; };

// ---------------- home menu
enum HomeItem { H_NOW, H_MUSIC, H_RADIO, H_RECORDINGS, H_SETTINGS, H_STOP };
std::vector<HomeItem> homeItems;
ListPos homePos;

// ---------------- file browser
struct Entry { String name; bool dir; };
std::vector<Entry> entries;
String curDir = "/";
String browseRoot = "/";
ListPos browsePos;

// ---------------- playlist (music)
std::vector<String> playlist;
std::vector<int> order;   // play order (shuffled or straight)
int orderPos = 0;

// ---------------- radio
ListPos radioPos;
int currentStation = -1;
int pendingStation = -1;   // waiting for WiFi

// ---------------- settings
ListPos setPos;
bool editing = false;
uint32_t settingsDirtyAt = 0;

// ================================================================ browser
void loadDir(const String &dir) {
  entries.clear();
  curDir = dir;
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) { toast("Can't open " + dir); return; }
  File f;
  while ((f = d.openNextFile())) {
    String n = f.name();
    if (n.startsWith(".") || n == "System Volume Information") { f.close(); continue; }
    if (f.isDirectory()) entries.push_back({n, true});
    else if (isAudioFile(n.c_str())) entries.push_back({n, false});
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

String joinPath(const String &dir, const String &name) {
  return dir.endsWith("/") ? dir + name : dir + "/" + name;
}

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
  if (order.empty()) return;
  playerPlayFile(playlist[order[orderPos]].c_str());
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
  playCurrent();
  screen = Screen::Now;
  dirty = true;
}

// ================================================================ radio
void playStation(int i) {
  if (stations.empty()) return;
  i = (i + stations.size()) % stations.size();
  if (recorderActive()) recorderStop();
  currentStation = i;
  settings.lastStation = i;
  settingsDirtyAt = millis();
  if (!wifiConnected()) {
    pendingStation = i;
    wifiStart();
  } else {
    pendingStation = -1;
    playerPlayUrl(stations[i].url.c_str(), stations[i].name.c_str());
  }
  screen = Screen::Now;
  dirty = true;
}

// ================================================================ drawing
void drawWifiIcon(int x, int y, uint16_t c) {   // x,y = bottom-left, 4 bars
  for (int i = 0; i < 4; i++) gfx->fillRect(x + i * 4, y - 3 - i * 3, 3, 3 + i * 3, c);
}

void drawBattery(int x, int y) {   // x,y top-left of 26x12 icon
  int pct = battPercent();
  bool usb = usbPowered();
  uint16_t c = usb ? C_ACCENT : pct < 15 ? C_REC : pct < 35 ? C_WARN : C_OK;
  gfx->drawRoundRect(x, y, 24, 12, 2, C_DIM);
  gfx->fillRect(x + 24, y + 3, 2, 6, C_DIM);
  if (usb) {   // lightning bolt for USB power
    gfx->fillTriangle(x + 13, y + 2, x + 8, y + 7, x + 12, y + 7, c);
    gfx->fillTriangle(x + 11, y + 10, x + 16, y + 5, x + 12, y + 5, c);
  } else {
    gfx->fillRect(x + 2, y + 2, pct * 20 / 100, 8, c);
  }
}

void drawStatusBar(const char *titleText) {
  gfx->fillRect(0, 0, W, 22, C_PANEL);
  text(titleText, 6, 16, u8g2_font_helvB10_te, C_TEXT, 120);
  int x = W - 30;
  drawBattery(x, 5);
  char b[8];
  if (!usbPowered()) {
    snprintf(b, sizeof b, "%d%%", battPercent());
    gfx->setFont(u8g2_font_helvR10_te);
    x -= textWidth(b) + 4;
    text(b, x, 16, u8g2_font_helvR10_te, C_DIM);
  }
  if (wifiConnected() || wifiConnecting()) {
    x -= 20;
    drawWifiIcon(x, 17, wifiConnected() ? C_TEXT : C_DIM);
  }
  if (recorderActive()) {
    x -= 14;
    gfx->fillCircle(x + 5, 11, 5, (millis() / 500) % 2 ? C_REC : RGB565(120, 20, 20));
  }
  if (timeValid()) {
    time_t t = time(nullptr);
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(b, sizeof b, "%d:%02d", tm.tm_hour, tm.tm_min);
    gfx->setFont(u8g2_font_helvR10_te);
    x -= textWidth(b) + 8;
    if (x > 110) text(b, x, 16, u8g2_font_helvR10_te, C_DIM);
  }
}

void drawHints(const char *s) {
  gfx->fillRect(0, H - 20, W, 20, C_PANEL);
  textCenter(s, H - 6, u8g2_font_helvR10_te, C_DIM);
}

// Generic scrolling list. rowFn draws row i at baseline y with the given colour.
const int ROW_H = 30, LIST_TOP = 26, LIST_BOTTOM = H - 22;
void drawList(ListPos &p, int count, std::function<void(int, int, bool)> rowFn) {
  int rows = (LIST_BOTTOM - LIST_TOP) / ROW_H;
  if (p.sel < p.top) p.top = p.sel;
  if (p.sel >= p.top + rows) p.top = p.sel - rows + 1;
  for (int r = 0; r < rows && p.top + r < count; r++) {
    int i = p.top + r, y = LIST_TOP + r * ROW_H;
    bool sel = i == p.sel;
    if (sel) gfx->fillRoundRect(4, y, W - 12, ROW_H - 2, 6, C_SEL);
    rowFn(i, y + 20, sel);
  }
  if (count > rows) {   // scroll bar
    int barH = (LIST_BOTTOM - LIST_TOP) * rows / count;
    int barY = LIST_TOP + (LIST_BOTTOM - LIST_TOP - barH) * p.top / (count - rows);
    gfx->fillRect(W - 5, barY, 3, barH, C_DIM);
  }
}

void drawFolderIcon(int x, int y, uint16_t c) {   // y = baseline
  gfx->fillRect(x, y - 12, 7, 3, c);
  gfx->fillRect(x, y - 10, 16, 11, c);
}

void drawNoteIcon(int x, int y, uint16_t c) {
  gfx->fillCircle(x + 4, y - 2, 3, c);
  gfx->fillRect(x + 6, y - 13, 2, 11, c);
  gfx->fillRect(x + 6, y - 13, 7, 2, c);
}

void drawRadioIcon(int x, int y, uint16_t c) {
  gfx->drawRoundRect(x, y - 10, 16, 11, 2, c);
  gfx->fillCircle(x + 5, y - 4, 3, c);
  gfx->drawLine(x + 3, y - 10, x + 12, y - 15, c);
}

void drawHome() {
  homeItems.clear();
  PlayerState ps = playerGet();
  if (ps.mode != PlayMode::Idle || pendingStation >= 0) homeItems.push_back(H_NOW);
  homeItems.push_back(H_MUSIC);
  homeItems.push_back(H_RADIO);
  homeItems.push_back(H_RECORDINGS);
  homeItems.push_back(H_SETTINGS);
  if (ps.mode != PlayMode::Idle) homeItems.push_back(H_STOP);
  if (homePos.sel >= (int)homeItems.size()) homePos.sel = homeItems.size() - 1;

  drawStatusBar("Music Player");
  drawList(homePos, homeItems.size(), [&](int i, int y, bool sel) {
    static const char *names[] = {"Now Playing", "Music", "Radio", "Recordings", "Settings", "Stop"};
    uint16_t c = sel ? C_TEXT : C_DIM;
    HomeItem it = homeItems[i];
    if (it == H_MUSIC) drawNoteIcon(14, y, c);
    else if (it == H_RADIO) drawRadioIcon(12, y, c);
    else if (it == H_RECORDINGS) gfx->fillCircle(20, y - 5, 6, sel ? C_REC : RGB565(140, 40, 40));
    else if (it == H_SETTINGS) { gfx->drawCircle(20, y - 5, 6, c); gfx->fillCircle(20, y - 5, 2, c); }
    else if (it == H_NOW) gfx->fillTriangle(15, y - 12, 15, y + 1, 26, y - 5, C_ACCENT);
    else if (it == H_STOP) gfx->fillRect(15, y - 11, 11, 11, c);
    String label = names[it];
    if (it == H_NOW) {
      if (ps.mode == PlayMode::Radio || pendingStation >= 0) label = ps.station[0] ? ps.station : "Radio";
      else label = ps.title[0] ? ps.title : "Now Playing";
    }
    text(label.c_str(), 38, y, u8g2_font_helvB12_te, sel ? C_TEXT : RGB565(200, 205, 215), W - 50);
  });
  if (!sdMounted()) textCenter("No SD card found", H - 34, u8g2_font_helvB10_te, C_WARN);
  drawHints("Turn: move   Push: open");
}

void drawBrowser() {
  String title = curDir == "/" ? "SD card" : curDir.substring(curDir.lastIndexOf('/') + 1);
  drawStatusBar(title.c_str());
  if (entries.empty()) {
    textCenter("No music here", 120, u8g2_font_helvB12_te, C_DIM);
    textCenter("Copy files to the SD card:", 150, u8g2_font_helvR10_te, C_DIM);
    textCenter("mp3 m4a aac flac ogg opus wav", 168, u8g2_font_helvR10_te, C_DIM);
  }
  drawList(browsePos, entries.size(), [&](int i, int y, bool sel) {
    uint16_t c = sel ? C_TEXT : C_DIM;
    if (entries[i].dir) drawFolderIcon(10, y, sel ? C_WARN : RGB565(170, 140, 60));
    else drawNoteIcon(12, y, c);
    String n = entries[i].name;
    if (!entries[i].dir) { int dot = n.lastIndexOf('.'); if (dot > 0) n = n.substring(0, dot); }
    text(n.c_str(), 34, y, u8g2_font_helvR12_te, sel ? C_TEXT : RGB565(210, 214, 222), W - 46);
  });
  drawHints("Push: open/play   K0: back");
}

void drawRadio() {
  drawStatusBar("Radio");
  if (stations.empty()) {
    textCenter("No stations", 120, u8g2_font_helvB12_te, C_DIM);
    textCenter("Add them to stations.txt", 150, u8g2_font_helvR10_te, C_DIM);
  }
  drawList(radioPos, stations.size(), [&](int i, int y, bool sel) {
    drawRadioIcon(10, y, i == currentStation ? C_ACCENT : sel ? C_TEXT : C_DIM);
    text(stations[i].name.c_str(), 34, y, u8g2_font_helvR12_te, sel ? C_TEXT : RGB565(210, 214, 222), W - 46);
  });
  gfx->fillRect(0, H - 40, W, 20, C_BG);
  textCenter(wifiStatusText().c_str(), H - 26, u8g2_font_helvR10_te,
             wifiConnected() ? C_OK : wifiConnecting() ? C_WARN : C_DIM);
  drawHints("Push: play   K0: back");
}

void drawDisc(int cx, int cy, int r, bool spinning) {
  static float angle = 0;
  if (spinning) angle += 0.12f;
  gfx->fillCircle(cx, cy, r, RGB565(20, 20, 24));
  for (int g = r - 6; g > r / 3; g -= 7) gfx->drawCircle(cx, cy, g, RGB565(44, 44, 52));
  // light reflection that turns with the record
  for (int k = 0; k < 2; k++) {
    float a = angle + k * PI;
    gfx->drawLine(cx + (r / 3 + 2) * cosf(a), cy + (r / 3 + 2) * sinf(a), cx + (r - 4) * cosf(a),
                  cy + (r - 4) * sinf(a), RGB565(90, 90, 104));
  }
  gfx->fillCircle(cx, cy, r / 3, C_ACCENT);
  gfx->fillCircle(cx, cy, 4, C_BG);
}

void drawVolume(int y, uint8_t vol) {
  // speaker icon
  gfx->fillRect(14, y - 4, 4, 8, C_DIM);
  gfx->fillTriangle(17, y, 24, y - 7, 24, y + 7, C_DIM);
  int x0 = 32, w = W - 48;
  gfx->fillRoundRect(x0, y - 3, w, 6, 3, C_PANEL);
  gfx->fillRoundRect(x0, y - 3, w * vol / 21, 6, 3, C_ACCENT);
}

void drawNow() {
  PlayerState ps = playerGet();
  RecorderState rec = recorderGet();
  bool radio = ps.mode == PlayMode::Radio || pendingStation >= 0;
  drawStatusBar(radio ? "Radio" : "Now Playing");

  bool spinning = ps.running && !ps.paused;
  drawDisc(W / 2, 92, 62, spinning);
  if (ps.paused) {   // pause badge
    gfx->fillRoundRect(W / 2 - 16, 76, 32, 32, 6, RGB565(0, 0, 0));
    gfx->fillRect(W / 2 - 8, 83, 5, 18, C_TEXT);
    gfx->fillRect(W / 2 + 3, 83, 5, 18, C_TEXT);
  }

  int y = 178;
  if (radio) {
    const char *name = ps.station[0] ? ps.station
                       : currentStation >= 0 && currentStation < (int)stations.size() ? stations[currentStation].name.c_str()
                                                                                         : "Radio";
    textCenter(name, y, u8g2_font_helvB14_te, C_TEXT);
    String line;
    if (pendingStation >= 0) line = wifiConnecting() ? "Connecting to WiFi..." : wifiStatusText();
    else if (ps.connecting) line = "Connecting...";
    else if (ps.error[0]) line = ps.error;
    else line = ps.streamTitle[0] ? ps.streamTitle : "Live";
    textCenter2(line.c_str(), y + 24, 18, u8g2_font_helvR12_te, ps.error[0] ? C_WARN : RGB565(210, 214, 222));
    char b[48];
    if (ps.bitrate) snprintf(b, sizeof b, "LIVE  %u kbps %s", (unsigned)(ps.bitrate / 1000), ps.codec);
    else snprintf(b, sizeof b, "LIVE  %s", ps.codec);
    textCenter(b, y + 64, u8g2_font_helvR10_te, C_DIM);
  } else {
    textCenter2(ps.title[0] ? ps.title : "Nothing playing", y, 20, u8g2_font_helvB14_te, C_TEXT);
    textCenter(ps.artist[0] ? ps.artist : "", y + 42, u8g2_font_helvR12_te, RGB565(210, 214, 222));
    if (ps.error[0]) textCenter(ps.error, y + 60, u8g2_font_helvR10_te, C_WARN);
    else if (ps.album[0]) textCenter(ps.album, y + 60, u8g2_font_helvR10_te, C_DIM);
    // progress
    int py = y + 74;
    gfx->fillRoundRect(14, py, W - 28, 5, 2, C_PANEL);
    if (ps.dur) gfx->fillRoundRect(14, py, (W - 28) * min(ps.pos, ps.dur) / ps.dur, 5, 2, C_ACCENT);
    text(mmss(ps.pos).c_str(), 14, py + 18, u8g2_font_helvR10_te, C_DIM);
    String d = ps.dur ? mmss(ps.dur) : String("");
    gfx->setFont(u8g2_font_helvR10_te);
    text(d.c_str(), W - 14 - textWidth(d.c_str()), py + 18, u8g2_font_helvR10_te, C_DIM);
    if (!order.empty()) {
      char b[24];
      snprintf(b, sizeof b, "%d / %d%s", orderPos + 1, (int)order.size(), settings.shuffle ? "  shuffle" : "");
      textCenter(b, py + 18, u8g2_font_helvR10_te, C_DIM, 110);
    }
  }

  // recording panel (radio)
  if (radio && (rec.active || rec.error[0])) {
    int ry = 30;
    if (rec.active) {
      gfx->fillRoundRect(6, ry, 72, 20, 5, C_REC);
      uint32_t secs = (millis() - rec.startedMs) / 1000;
      String t = "REC " + mmss(secs);
      text(t.c_str(), 12, ry + 15, u8g2_font_helvB10_te, C_TEXT);
      char b[24];
      snprintf(b, sizeof b, "%.1f MB", rec.bytes / 1048576.0f);
      text(b, W - 6 - 60, ry + 15, u8g2_font_helvR10_te, C_TEXT);
      snprintf(b, sizeof b, "%u track%s", rec.tracks, rec.tracks == 1 ? "" : "s");
      text(b, W - 6 - 60, ry + 31, u8g2_font_helvR10_te, C_DIM);
    }
  }

  drawVolume(H - 32, ps.volume);
  if (radio) drawHints(rec.active ? "Push: stop rec   Hold: next" : "Push: record   Hold: next");
  else drawHints(ps.paused ? "Push: play   Hold: next" : "Push: pause   Hold: next");
}

String settingValue(int i) {
  switch (i) {
    case 0: return String(settings.brightness) + "%";
    case 1: return SLEEP_OPTIONS[settings.sleepIndex] == 0 ? String("Never")
                   : SLEEP_OPTIONS[settings.sleepIndex] < 60 ? String(SLEEP_OPTIONS[settings.sleepIndex]) + " s"
                                                              : String(SLEEP_OPTIONS[settings.sleepIndex] / 60) + " min";
    case 2: return settings.shuffle ? "On" : "Off";
    case 3: return settings.repeatAll ? "All" : "Off";
    case 4: return wifiConnected() ? "Connected" : wifiConnecting() ? "..." : "Connect";
    case 5: return "Reload";
  }
  return "";
}
static const char *SETTING_NAMES[] = {"Brightness", "Screen off", "Shuffle", "Repeat", "WiFi", "SD card"};
static const int SETTING_COUNT = 6;

void drawSettings() {
  drawStatusBar("Settings");
  drawList(setPos, SETTING_COUNT, [&](int i, int y, bool sel) {
    text(SETTING_NAMES[i], 14, y, u8g2_font_helvR12_te, sel ? C_TEXT : RGB565(210, 214, 222));
    String v = settingValue(i);
    gfx->setFont(u8g2_font_helvB12_te);
    int w = textWidth(v.c_str());
    if (sel && editing) gfx->fillRoundRect(W - 22 - w - 8, y - 17, w + 16, 24, 5, C_ACCENT);
    text(v.c_str(), W - 22 - w, y, u8g2_font_helvB12_te, sel && editing ? C_BG : C_ACCENT);
  });
  // info block
  int y = LIST_TOP + SETTING_COUNT * ROW_H + 18;
  char b[64];
  snprintf(b, sizeof b, "Battery %.2f V  (%d%%)", battVolts, battPercent());
  textCenter(b, y, u8g2_font_helvR10_te, C_DIM);
  if (sdMounted()) snprintf(b, sizeof b, "SD %llu MB", SD.cardSize() / 1048576);
  else snprintf(b, sizeof b, "No SD card");
  textCenter(b, y + 16, u8g2_font_helvR10_te, C_DIM);
  textCenter(wifiStatusText().c_str(), y + 32, u8g2_font_helvR10_te, C_DIM);
  snprintf(b, sizeof b, "Firmware %s", FW_VERSION);
  textCenter(b, y + 48, u8g2_font_helvR10_te, C_DIM);
  drawHints(editing ? "Turn: change   Push: done" : "Push: change   K0: back");
}

void drawToast() {
  if (millis() > toastUntil) return;
  gfx->setFont(u8g2_font_helvB10_te);
  String m = fit(toastMsg.c_str(), W - 40);
  int w = textWidth(m.c_str()) + 24;
  gfx->fillRoundRect((W - w) / 2, H - 64, w, 28, 8, RGB565(60, 64, 80));
  textCenter(m.c_str(), H - 45, u8g2_font_helvB10_te, C_TEXT);
}

void render() {
  gfx->fillScreen(C_BG);
  switch (screen) {
    case Screen::Home: drawHome(); break;
    case Screen::Browser: drawBrowser(); break;
    case Screen::Radio: drawRadio(); break;
    case Screen::Now: drawNow(); break;
    case Screen::Settings: drawSettings(); break;
  }
  drawToast();
  gfx->flush();
}

// ================================================================ input handling
void changeSetting(int i, int d) {
  switch (i) {
    case 0: settings.brightness = constrain((int)settings.brightness + d * 5, 5, 100); setBacklight(settings.brightness); break;
    case 1: settings.sleepIndex = (settings.sleepIndex + d + SLEEP_COUNT) % SLEEP_COUNT; break;
    case 2: settings.shuffle = !settings.shuffle; break;
    case 3: settings.repeatAll = !settings.repeatAll; break;
  }
  settingsDirtyAt = millis();
}

void onTurn(int d) {
  switch (screen) {
    case Screen::Home: homePos.sel = constrain(homePos.sel + d, 0, (int)homeItems.size() - 1); break;
    case Screen::Browser: if (!entries.empty()) browsePos.sel = constrain(browsePos.sel + d, 0, (int)entries.size() - 1); break;
    case Screen::Radio: if (!stations.empty()) radioPos.sel = constrain(radioPos.sel + d, 0, (int)stations.size() - 1); break;
    case Screen::Now:
      settings.volume = constrain((int)settings.volume + d, 0, 21);
      playerSetVolume(settings.volume);
      settingsDirtyAt = millis();
      break;
    case Screen::Settings:
      if (editing) changeSetting(setPos.sel, d);
      else setPos.sel = constrain(setPos.sel + d, 0, SETTING_COUNT - 1);
      break;
  }
}

void onPush() {
  switch (screen) {
    case Screen::Home:
      switch (homeItems[homePos.sel]) {
        case H_NOW: screen = Screen::Now; break;
        case H_MUSIC:
          if (!sdMounted()) { toast("No SD card"); break; }
          browseRoot = "/";
          loadDir(curDir.startsWith("/Recordings") ? "/" : curDir);   // reopen the last folder
          screen = Screen::Browser;
          break;
        case H_RADIO:
          wifiStart();
          if (currentStation >= 0) radioPos.sel = currentStation;
          else radioPos.sel = constrain((int)settings.lastStation, 0, max(0, (int)stations.size() - 1));
          screen = Screen::Radio;
          break;
        case H_RECORDINGS:
          if (!sdMounted()) { toast("No SD card"); break; }
          browseRoot = "/Recordings";
          loadDir("/Recordings");
          screen = Screen::Browser;
          break;
        case H_SETTINGS: screen = Screen::Settings; editing = false; break;
        case H_STOP:
          if (recorderActive()) recorderStop();
          playerStop();
          pendingStation = -1;
          currentStation = -1;
          order.clear();
          homePos.sel = 0;
          break;
      }
      break;
    case Screen::Browser: openEntry(); break;
    case Screen::Radio: if (!stations.empty()) playStation(radioPos.sel); break;
    case Screen::Now: {
      PlayerState ps = playerGet();
      if (ps.mode == PlayMode::Radio) {
        if (recorderActive()) { recorderStop(); toast("Recording saved"); }
        else if (!sdMounted()) toast("No SD card");
        else if (!ps.running) toast("Not playing");
        else if (recorderStart(ps.source, ps.station[0] ? ps.station : "Radio")) toast("Recording to SD");
        else toast(recorderGet().error);
      } else if (ps.mode == PlayMode::File) {
        playerPauseResume();
      }
      break;
    }
    case Screen::Settings:
      if (setPos.sel == 4) { wifiStart(); break; }
      if (setPos.sel == 5) { sdBegin(); loadConfig(); toast(sdMounted() ? "SD card reloaded" : "No SD card"); break; }
      if (setPos.sel == 2 || setPos.sel == 3) { changeSetting(setPos.sel, 1); break; }
      editing = !editing;
      break;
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
    default: screen = Screen::Home; break;
  }
}

void onLongPush() {
  if (screen != Screen::Now) return;
  PlayerState ps = playerGet();
  if (ps.mode == PlayMode::Radio || pendingStation >= 0) playStation(currentStation + 1);
  else if (ps.mode == PlayMode::File) nextTrack(1, false);
}

void onLongBack() {
  if (screen != Screen::Now) { screen = Screen::Home; return; }
  PlayerState ps = playerGet();
  if (ps.mode == PlayMode::Radio || pendingStation >= 0) playStation(currentStation - 1);
  else if (ps.mode == PlayMode::File) {
    if (ps.pos > 5) playCurrent();   // restart the track, like most players
    else nextTrack(-1, false);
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
  gfx->fillScreen(C_BG);
  drawDisc(W / 2, 120, 62, false);
  textCenter("Music Player", 220, u8g2_font_helvB14_te, C_TEXT);
  textCenter("Starting...", 244, u8g2_font_helvR10_te, C_DIM);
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
    if (asleep) {   // first input only wakes the screen
      asleep = false;
      setBacklight(settings.brightness);
      dirty = true;
      return;
    }
    if (turn) onTurn(turn);
    if (sp) onPush();
    if (sb) onBack();
    if (lp) onLongPush();
    if (lb) onLongBack();
    dirty = true;
  }

  // screen off after inactivity
  uint16_t sleepSec = SLEEP_OPTIONS[settings.sleepIndex];
  if (!asleep && sleepSec && millis() - lastInput > sleepSec * 1000UL) {
    asleep = true;
    setBacklight(0);
  }

  // music: move to the next file when one ends
  if (playerTakeEof() && !order.empty()) nextTrack(1, true);

  // radio: start the station once WiFi is up
  if (pendingStation >= 0) {
    if (wifiConnected()) {
      int s = pendingStation;
      pendingStation = -1;
      playerPlayUrl(stations[s].url.c_str(), stations[s].name.c_str());
    } else if (!wifiConnecting()) {
      static uint32_t failAt = 0;
      if (!failAt) failAt = millis();
      if (millis() - failAt > 3000) { pendingStation = -1; failAt = 0; toast(wifiStatusText()); }
    }
  }

  // recorder stopped on its own (stream lost, SD full...)
  static bool wasRecording = false;
  bool rec = recorderActive();
  if (wasRecording && !rec) {
    RecorderState r = recorderGet();
    if (r.error[0]) toast(String("Recording stopped: ") + r.error);
  }
  wasRecording = rec;

  // battery: protect recordings when the battery is nearly empty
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

  // save settings a few seconds after the last change
  if (settingsDirtyAt && millis() - settingsDirtyAt > 3000) {
    settingsDirtyAt = 0;
    saveSettings();
  }

  // redraw: on input, on player changes, and regularly for clocks / animation
  static uint32_t lastVersion = 0, drawAt = 0;
  PlayerState ps = playerGet();
  if (ps.version != lastVersion) { lastVersion = ps.version; dirty = true; }
  uint32_t period = screen == Screen::Now && ps.running && !ps.paused ? 80 : 1000;
  if (millis() - drawAt > period) dirty = true;
  if (dirty && !asleep) {
    dirty = false;
    drawAt = millis();
    render();
  }
  delay(5);
}
