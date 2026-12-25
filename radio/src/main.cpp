// CYD Radio: internet radio and speaker test for the ESP32-2432S028.
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include "config.h"
#include "hw.h"
#include "player.h"
#include "stations.h"
#include "ui.h"

// ---------------------------------------------------------------------------
// Stations: the built-in ones, then the last few picked from SEARCH
// ---------------------------------------------------------------------------
static const int MAX_FOUND = 8;
static FoundStation found[MAX_FOUND];
static int foundCount = 0;

static int station = 0;          // position on the dial
static int volume = VOLUME_DEFAULT;
static bool playing = false;     // what the listener asked for
static uint32_t saveAt = 0;      // settings are written a moment after the last change

static int stationCount() { return BUILTIN_COUNT + foundCount; }
static String stationName(int i) { return i < BUILTIN_COUNT ? String(BUILTIN[i].name) : found[i - BUILTIN_COUNT].name; }
static String stationGenre(int i) { return i < BUILTIN_COUNT ? String(BUILTIN[i].genre) : String("From search"); }
static String stationUrl(int i) { return i < BUILTIN_COUNT ? String(BUILTIN[i].url) : found[i - BUILTIN_COUNT].url; }

static void loadSettings() {
  Preferences p;
  p.begin("radio", true);
  volume = constrain(p.getInt("vol", VOLUME_DEFAULT), 0, VOLUME_STEPS);
  station = p.getInt("station", 0);
  foundCount = constrain(p.getInt("found", 0), 0, MAX_FOUND);
  for (int i = 0; i < foundCount; i++) {
    found[i].name = p.getString((String("n") + i).c_str(), "");
    found[i].url = p.getString((String("u") + i).c_str(), "");
  }
  p.end();
  if (station < 0 || station >= stationCount()) station = 0;
}

static void saveSoon() { saveAt = millis() + 2500; }

static void saveIfDue() {
  if (!saveAt || (int32_t)(millis() - saveAt) < 0) return;
  saveAt = 0;
  Preferences p;
  p.begin("radio", false);
  p.putInt("vol", volume);
  p.putInt("station", station);
  p.end();
}

static int addFound(const FoundStation &s) {
  for (int i = 0; i < stationCount(); i++) if (stationUrl(i) == s.url) return i;
  if (foundCount == MAX_FOUND) {
    for (int i = 1; i < MAX_FOUND; i++) found[i - 1] = found[i];
    foundCount--;
  }
  found[foundCount++] = s;
  Preferences p;
  p.begin("radio", false);
  p.putInt("found", foundCount);
  for (int i = 0; i < foundCount; i++) {
    p.putString((String("n") + i).c_str(), found[i].name);
    p.putString((String("u") + i).c_str(), found[i].url);
  }
  p.end();
  return stationCount() - 1;
}

static void tune(int i) {
  station = (i + stationCount()) % stationCount();
  playing = true;
  playerPlay(stationUrl(station));
  saveSoon();
}

static void setVolume(int v) {
  volume = constrain(v, 0, VOLUME_STEPS);
  playerVolume(volume);
  saveSoon();
}

// ---------------------------------------------------------------------------
// WiFi (the network name and password are stored where the Oracle keeps them)
// ---------------------------------------------------------------------------
static String wifiSsid, wifiPass;

static void wifiLoad() {
  Preferences p;
  p.begin("wifi", true);
  wifiSsid = p.getString("ssid", DEFAULT_WIFI_SSID);
  wifiPass = p.getString("pass", DEFAULT_WIFI_PASS);
  p.end();
}

static void wifiJoin() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);            // power saving makes streams stutter
  WiFi.setAutoReconnect(true);
  if (wifiSsid.length()) WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
}

// Asks again every 20 s while the network is away.
static void wifiKeep() {
  static uint32_t last = 0;
  if (WiFi.status() == WL_CONNECTED || !wifiSsid.length()) { last = millis(); return; }
  if (millis() - last < 20000) return;
  last = millis();
  WiFi.disconnect();
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
}

static void message(const String &a, const String &b, uint16_t c = C_AMBER) {
  tft.fillScreen(C_BG);
  textMid(a, 160, 96, c, 2);
  textMid(b, 160, 126, C_DIM, 1);
}

static bool wifiSetup() {
  playerStop();
  message("LOOKING FOR WIFI", "The board only sees 2.4 GHz networks");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();               // a scan can't run while the board is trying to connect
  delay(200);
  int n = WiFi.scanNetworks();
  static const int MAXN = 30;
  String names[MAXN + 1];
  int k = 0;
  for (int i = 0; i < n && k < MAXN; i++) {
    String s = WiFi.SSID(i);
    bool dup = !s.length();
    for (int j = 0; j < k; j++) if (names[j] == s) dup = true;
    if (!dup) names[k++] = s;
  }
  WiFi.scanDelete();
  names[k] = "OTHER...";           // hidden networks, or a scan that missed yours
  int c = listScreen(k ? "CHOOSE YOUR WIFI" : "NO NETWORKS FOUND", names, k + 1);
  if (c < 0) { wifiJoin(); return false; }
  String ssid = names[c], pass;
  if (c == k) { ssid = ""; if (!keyboard("NETWORK NAME", ssid, 32) || !ssid.length()) { wifiJoin(); return false; } }
  if (ssid == wifiSsid) pass = wifiPass;
  while (true) {
    if (!keyboard("PASSWORD", pass, 63, "JOIN")) { wifiJoin(); return false; }
    message("JOINING", ssid);
    WiFi.disconnect();
    delay(100);
    WiFi.setSleep(false);
    WiFi.begin(ssid.c_str(), pass.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(50);
    if (WiFi.status() == WL_CONNECTED) break;
    message("COULD NOT JOIN", "Check the password and try again", C_RED);
    delay(2200);
  }
  wifiSsid = ssid; wifiPass = pass;
  Preferences p;
  p.begin("wifi", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
  message("CONNECTED", ssid, C_GREEN);
  delay(900);
  return true;
}

// ---------------------------------------------------------------------------
// Volume bar, shared by the radio and the speaker test
// ---------------------------------------------------------------------------
static const int VX = 46, VSEG = 11, VH = 22;

static void drawVolume(int y) {
  button(4, y, 36, VH, "-");
  button(280, y, 36, VH, "+");
  for (int i = 0; i < VOLUME_STEPS; i++) {
    bool on = i < volume, red = i + 1 >= VOLUME_RED;
    int h = 6 + i * 16 / (VOLUME_STEPS - 1);
    tft.fillRect(VX + i * VSEG + 3, y + VH - h, VSEG - 3, h, on ? (red ? C_RED : C_AMBER) : (red ? 0x5082 : C_BROWN));
  }
}

static bool volumeTap(int x, int y, int vy) {
  if (y < vy - 4 || y >= vy + VH + 3) return false;
  if (x < 44) setVolume(volume - 1);
  else if (x >= 276) setVolume(volume + 1);
  else setVolume((x - VX) / VSEG + 1);
  drawVolume(vy);
  return true;
}

// ---------------------------------------------------------------------------
// Speaker test
// ---------------------------------------------------------------------------
static void speakerTest() {
  static const char *const LABELS[] = {"200 Hz", "440 Hz", "1 kHz", "3 kHz", "SWEEP", "MELODY"};
  playerStop();
  header("SPEAKER TEST");
  Tone cur = TONE_NONE;
  auto drawButtons = [&]() {
    for (int i = 0; i < 6; i++) button(4 + (i % 3) * 105, 42 + (i / 3) * 40, 102, 36, LABELS[i], cur == i + 1);
  };
  drawButtons();
  const int vy = 172;
  drawVolume(vy);
  text("Tap a sound to start it, again to stop.", 4, 204, C_DIM);
  text("Buzzing or rattling? Turn it down.", 4, 215, C_DIM);
  text("Silent? Check the wires in the SPEAK socket.", 4, 226, C_DIM);
  flushTouch();
  uint32_t lastDraw = 0;
  int drawnHz = 0;
  while (true) {
    int x, y;
    if (pollTap(x, y)) {
      if (headerBack(x, y)) break;
      if (!volumeTap(x, y, vy) && y >= 40 && y < 122) {
        Tone t = (Tone)(1 + min(2, x / 105) + (y >= 81 ? 3 : 0));
        cur = t == cur ? TONE_NONE : t;
        if (cur == TONE_NONE) playerStop(); else playerTone(cur);
        drawButtons();
      }
    }
    if (millis() - lastDraw > 120) {
      lastDraw = millis();
      int hz = cur == TONE_NONE ? 0 : playerInfo().toneHz;
      if (hz != drawnHz) {           // every redraw is faintly audible, so only when needed
        drawnHz = hz;
        char b[16];
        if (hz) snprintf(b, sizeof b, "%5d Hz", hz); else snprintf(b, sizeof b, "        ");
        textMid(b, 160, 134, C_AMBER, 3);
      }
    }
    saveIfDue();
    delay(5);
  }
  playerStop();
}

// ---------------------------------------------------------------------------
// Station search
// ---------------------------------------------------------------------------
// Returns the dial position of the picked station, or -1.
static int searchStations() {
  static FoundStation hits[40];
  static String names[40];
  String words;
  while (true) {
    if (!keyboard("STATION NAME", words, 30, "SEARCH")) return -1;
    words.trim();
    if (!words.length()) continue;
    if (WiFi.status() != WL_CONNECTED) { message("NO WIFI", "Search needs an internet connection", C_RED); delay(1800); return -1; }
    message("SEARCHING", words);
    int n = stationSearch(words, hits, 40);
    if (n <= 0) {
      message(n ? "SEARCH IS DOWN" : "NOTHING FOUND", n ? "Could not reach radio-browser.info" : "Try a shorter name, a city or a style", C_RED);
      delay(1800);
      continue;
    }
    for (int i = 0; i < n; i++) names[i] = hits[i].name;
    int c = listScreen(String(n) + " FOUND", names, n);
    if (c >= 0) return addFound(hits[c]);
  }
}

// ---------------------------------------------------------------------------
// The radio
// ---------------------------------------------------------------------------
static const int DIAL_Y = 22, DIAL_H = 48, WAVE_Y = 134, WAVE_H = 36, VOL_Y = 174, BTN_Y = 204;
static const int COLS = 39;
static uint8_t wave[COLS];
static float needleX = -1;
static int drawnNeedle = -1;
static String lastTitle, lastStatus;
static uint32_t titleAt = 0;
static int titlePos = 0;

static int dialX(int i) { return 16 + i * 288 / max(1, stationCount() - 1); }

// Repaints a vertical slice of the dial (used to erase the needle).
static void drawDial(int x0, int x1) {
  x0 = max(x0, 4); x1 = min(x1, 315);
  tft.fillRect(x0, DIAL_Y, x1 - x0 + 1, DIAL_H, C_CREAM);
  if (x1 >= 16 && x0 <= 304) {
    int a = max(x0, 16), b = min(x1, 304);
    tft.drawFastHLine(a, DIAL_Y + 28, b - a + 1, C_INK);
  }
  int n = stationCount(), every = n > 21 ? 3 : 2;
  for (int i = 0; i < n; i++) {
    int x = dialX(i);
    if (x + 7 < x0 || x - 7 > x1) continue;
    int h = i % every == 0 ? 12 : 7;
    if (x >= x0 && x <= x1) tft.drawFastVLine(x, DIAL_Y + 28 - h, h, C_INK);
    if (i % every == 0) textMid(String(i + 1), x + 1, DIAL_Y + 34, C_INK, 1, C_CREAM);
  }
}

static void drawNeedle(int x) {
  if (x == drawnNeedle) return;
  if (drawnNeedle >= 0) drawDial(drawnNeedle - 1, drawnNeedle + 1);
  tft.fillRect(x - 1, DIAL_Y + 3, 3, DIAL_H - 6, C_RED);
  drawnNeedle = x;
}

static void drawStation() {
  tft.fillRect(0, 74, 320, 56, C_BG);
  String n = stationName(station);
  int size = n.length() <= 17 ? 3 : 2;
  if (n.length() > 26) n = n.substring(0, 25) + ".";
  text(n, 6, size == 3 ? 76 : 80, C_CREAM, size);
  text(stationGenre(station).substring(0, 52), 6, 102, C_DIM);
  lastTitle = "\x01";                // force a redraw
}

static void drawPlayButton() { button(56, BTN_Y, 82, 32, playing ? "STOP" : "PLAY", playing); }

static void drawRadio() {
  tft.fillScreen(C_BG);
  drawnNeedle = -1;
  if (needleX < 0) needleX = dialX(station);
  drawDial(4, 315);
  drawNeedle((int)needleX);
  drawStation();
  memset(wave, 0, sizeof wave);
  tft.drawFastHLine(4, WAVE_Y + WAVE_H / 2, 312, C_BROWN);
  drawVolume(VOL_Y);
  button(4, BTN_Y, 48, 32, "<<");
  drawPlayButton();
  button(142, BTN_Y, 48, 32, ">>");
  button(194, BTN_Y, 59, 32, "LIST");
  button(257, BTN_Y, 59, 32, "MENU");
  lastStatus = "\x01";
}

static void drawStatus(const PlayInfo &p) {
  bool wifi = WiFi.status() == WL_CONNECTED;
  String left, right;
  uint16_t c = C_DIM;
  switch (p.state) {
    case ST_PLAYING:    left = "ON AIR"; c = C_RED; break;
    case ST_BUFFERING:  left = String("BUFFERING ") + p.bufferPct + "%"; c = C_AMBER; break;
    case ST_CONNECTING: left = "TUNING IN"; c = C_AMBER; break;
    case ST_NO_WIFI:    left = wifiSsid.length() ? "WAITING FOR WIFI" : "NO WIFI YET: TAP MENU"; c = C_AMBER; break;
    case ST_RETRY:      left = p.error + ", retrying"; c = C_AMBER; break;
    default:            left = "OFF"; break;
  }
  if (p.state == ST_PLAYING && p.kbps) right = String(p.kbps) + "k  ";
  right += wifi ? "WIFI" : "NO WIFI";
  String key = left + "|" + right;
  if (key == lastStatus) return;
  lastStatus = key;
  tft.fillRect(0, 0, 320, 20, C_BG);
  tft.fillCircle(10, 10, 4, c);
  text(left, 20, 7, c == C_DIM ? C_DIM : C_CREAM);
  text(right, 316 - (int)right.length() * 6, 7, C_DIM);
}

// Song title, stepping one letter at a time when it's too long for the screen.
static void drawTitle(const PlayInfo &p) {
  const int fit = 25;
  if (p.title != lastTitle) { lastTitle = p.title; titlePos = 0; titleAt = 0; }
  if (titleAt && (lastTitle.length() <= fit || millis() - titleAt < (titlePos ? 220u : 2000u))) return;
  if (titleAt) titlePos++;
  titleAt = millis();
  String s = lastTitle;
  if (s.length() > fit) {
    s += "   *   ";
    int n = s.length();
    titlePos %= n;
    s = (s + s).substring(titlePos, titlePos + fit);
  }
  while (s.length() < fit) s += ' ';
  text(s, 6, 114, C_AMBER, 2);
}

// Loudness over the last second or so.
static void drawWave(float level) {
  float db = level > 0.0005f ? 20 * log10f(level) : -66;
  int h = constrain((int)((db + 36) * (WAVE_H / 2 - 1) / 36), 0, WAVE_H / 2 - 1);
  const int mid = WAVE_Y + WAVE_H / 2;
  for (int i = 0; i < COLS; i++) {
    int was = wave[i], now = i < COLS - 1 ? wave[i + 1] : h;
    wave[i] = now;
    if (was == now) continue;
    int x = 4 + i * 8;
    if (now < was) {
      tft.fillRect(x, mid - was, 6, was - now, C_BG);
      tft.fillRect(x, mid + now + 1, 6, was - now, C_BG);
    } else {
      tft.fillRect(x, mid - now, 6, now - was, C_AMBER);
      tft.fillRect(x, mid + was + 1, 6, now - was, C_AMBER);
    }
  }
}

static void menu() {
  static const String ITEMS[] = {"SPEAKER TEST", "FIND A STATION", "WIFI SETUP", "CALIBRATE TOUCH"};
  while (true) {
    int c = listScreen("MENU", ITEMS, 4);
    if (c < 0) return;
    if (c == 0) speakerTest();
    if (c == 1) { int s = searchStations(); if (s >= 0) { tune(s); return; } }
    if (c == 2 && wifiSetup()) { playing = true; return; }
    if (c == 3) { playerStop(); runTouchCalibration(); }
  }
}

static void stationList() {
  static String names[BUILTIN_COUNT + MAX_FOUND + 1];
  names[0] = "FIND A STATION...";
  for (int i = 0; i < stationCount(); i++) names[i + 1] = String(i + 1) + " " + stationName(i);
  int c = listScreen("STATIONS", names, stationCount() + 1, station + 1);
  if (c == 0) c = searchStations() + 1;
  if (c > 0) tune(c - 1);
}

void setup() {
  Serial.begin(115200);
  bool sound = playerBegin();      // before the touch panel: they share a pin otherwise
  hwBegin();
  if (!sound) { message("SOUND FAILED TO START", "Unplug the board and try again", C_RED); while (true) delay(1000); }
  // Say so if the board restarted by itself, since from the outside that just looks like flicker.
  esp_reset_reason_t why = esp_reset_reason();
  if (why == ESP_RST_BROWNOUT) { message("POWER DIPPED", "The board restarted. Try another cable or charger.", C_RED); delay(4000); }
  else if (why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT) { message("THE APP CRASHED", String("It restarted. Code ") + (int)why, C_RED); delay(4000); }
  bool force = touchHeldAtBoot();
  if (force || !touchCalibrated()) runTouchCalibration();
  loadSettings();
  playerVolume(volume);
  wifiLoad();
  if (!wifiSsid.length()) {
    static const String FIRST[] = {"SET UP WIFI", "TEST THE SPEAKER"};
    while (!wifiSsid.length()) {
      int c = listScreen("WELCOME", FIRST, 2);
      if (c < 0) break;
      if (c == 0) wifiSetup(); else speakerTest();
    }
  } else {
    wifiJoin();
  }
  if (wifiSsid.length()) tune(station);
  drawRadio();
  flushTouch();
}

void loop() {
  static uint32_t lastFrame = 0;
  int x, y;
  if (pollTap(x, y)) {
    int before = station;
    if (y >= DIAL_Y - 2 && y < DIAL_Y + DIAL_H + 2) {
      int best = 0;
      for (int i = 1; i < stationCount(); i++) if (abs(dialX(i) - x) < abs(dialX(best) - x)) best = i;
      tune(best);
    } else if (volumeTap(x, y, VOL_Y)) {
    } else if (y >= BTN_Y - 3) {
      if (x < 54) tune(station - 1);
      else if (x < 140) {
        if (playing) { playing = false; playerStop(); } else tune(station);
        drawPlayButton();
      }
      else if (x < 192) tune(station + 1);
      else {
        if (x < 255) stationList();
        else {
          menu();
          if (playing) { PlayInfo p = playerInfo(); if (p.state == ST_STOPPED) tune(station); }
        }
        drawRadio();
        flushTouch();
        before = station;
      }
    }
    if (station != before) { drawStation(); drawPlayButton(); }
    else if (y < DIAL_Y + DIAL_H + 2) drawPlayButton();
  }
  if (millis() - lastFrame >= 40) {
    lastFrame = millis();
    float to = dialX(station);
    needleX += (to - needleX) * 0.22f;
    if (fabsf(to - needleX) < 0.6f) needleX = to;
    drawNeedle((int)(needleX + 0.5f));
    PlayInfo p = playerInfo();
    drawStatus(p);
    drawTitle(p);
    drawWave(playerLevel());
    saveIfDue();
    wifiKeep();
  }
  delay(4);
}
