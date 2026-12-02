// The Oracle: a birth chart fortune teller for the ESP32 Cheap Yellow Display.
#include <Arduino.h>
#include <WiFi.h>
#include "hw.h"
#include "store.h"
#include "oracle.h"
#include "texts.h"
#include "chartview.h"
#include "tarot.h"

static int daysInMonth(int y, int m) {
  static const int D[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return (m == 2 && leap) ? 29 : D[m - 1];
}

static String fmtNum(float v) {
  String s = String(v, 2);
  while (s.indexOf('.') >= 0 && (s.endsWith("0") || s.endsWith("."))) {
    bool dot = s.endsWith(".");
    s.remove(s.length() - 1);
    if (dot) break;
  }
  return s;
}

// Ask for a number in [lo, hi] until it is valid. Returns false on skip.
static bool askNumber(const String &prompt, const String &hint, float lo, float hi, float &out,
                      bool allowNeg, bool allowDot, const char *skip, const String &initial) {
  String v = initial;
  while (true) {
    if (!keypadInput(prompt, hint, v, allowNeg, allowDot, skip)) return false;
    float f = v.toFloat();
    if (f >= lo && f <= hi) { out = f; return true; }
    tft.fillRect(0, 42, 320, 10, TFT_BLACK);
    text8("Must be between " + fmtNum(lo) + " and " + fmtNum(hi), 10, 42, 0xF800, 1);
    delay(1300);
    v = "";
  }
}

static void enterBirthData() {
  Profile p = profile;
  bool editing = profile.valid;

  String name = p.name;
  if (keyboardInput("What is your name?", name, 16, "SKIP")) {
    name.trim();
    strlcpy(p.name, name.c_str(), sizeof(p.name));
  }

  float f;
  askNumber("What YEAR were you born?", "e.g. 1990", 1900, 2099, f, false, false, nullptr,
            editing ? String(p.year) : "");
  p.year = (int)f;
  askNumber("Birth MONTH?", "1 = January ... 12 = December", 1, 12, f, false, false, nullptr,
            editing ? String(p.month) : "");
  p.month = (int)f;
  askNumber("Birth DAY of the month?", "1 - " + String(daysInMonth(p.year, p.month)), 1,
            daysInMonth(p.year, p.month), f, false, false, nullptr, editing ? String(p.day) : "");
  p.day = (int)f;

  // Birth time: always asked. It sets the Moon exactly and the rising sign.
  p.timeKnown = askNumber("What HOUR were you born? (0-23)",
                          "24h clock: 3 PM = 15. See your birth certificate.", 0, 23, f,
                          false, false, "I DON'T KNOW",
                          editing && p.timeKnown ? String(p.hour) : "");
  if (p.timeKnown) {
    p.hour = (int)f;
    askNumber("And the MINUTE? (0-59)", "e.g. 7:45 -> 45", 0, 59, f, false, false, nullptr,
              editing && p.timeKnown ? String(p.minute) : "");
    p.minute = (int)f;
  } else {
    p.hour = 12; p.minute = 0;
  }

  askNumber("UTC offset where you were BORN?",
            "NY -5 (summer -4), LA -8, London 0, India 5.5", -12, 14, f, true, true,
            nullptr, editing ? fmtNum(p.birthTz) : "");
  p.birthTz = f;

  p.placeKnown = askNumber("Birth place LATITUDE?", "North +, South -. e.g. New York 40.7", -90,
                           90, f, true, true, "SKIP PLACE",
                           editing && p.placeKnown ? fmtNum(p.lat) : "");
  if (p.placeKnown) {
    p.lat = f;
    askNumber("Birth place LONGITUDE?", "East +, West -. e.g. New York -74.0", -180, 180, f, true,
              true, nullptr, editing ? fmtNum(p.lon) : "");
    p.lon = f;
  }

  askNumber("UTC offset where you LIVE now?", "Used for today's date and readings", -12, 14, f,
            true, true, nullptr, fmtNum(editing ? p.homeTz : p.birthTz));
  p.homeTz = f;

  p.valid = true;
  profile = p;
  saveProfile();
}

static void enterDate() {
  int y = 2026, mo = 1, d = 1, h = 12, mi = 0, wd;
  if (clockValid()) localNow(y, mo, d, h, mi, wd);
  float f;
  askNumber("Today's YEAR?", "", 2024, 2099, f, false, false, nullptr, String(y)); y = (int)f;
  askNumber("Today's MONTH?", "1 - 12", 1, 12, f, false, false, nullptr, String(mo)); mo = (int)f;
  askNumber("Today's DAY?", "", 1, daysInMonth(y, mo), f, false, false, nullptr, String(d)); d = (int)f;
  askNumber("Current HOUR? (0-23)", "", 0, 23, f, false, false, nullptr, String(h)); h = (int)f;
  askNumber("Current MINUTE?", "", 0, 59, f, false, false, nullptr, String(mi)); mi = (int)f;
  setClockLocal(y, mo, d, h, mi);
}

static void showStatus(const String &msg) {
  tft.fillRect(6, 148, 308, 88, TFT_BLACK);
  text8(msg, 14, 160, COL_TEXT, 2);
  uint32_t t = millis();
  while (millis() - t < 600) faceTick();
}

static bool syncWithFace() {
  showStatus("Gazing at the cosmos...");
  bool ok = syncTimeOverWifi();
  return ok;
}

static void wifiSetup() {
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  text8c("Scanning WiFi...", 160, 110, COL_GOLD, 2);
  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks();
  const int MAXN = 5;
  static String names[MAXN];
  const char *opts[MAXN + 1];
  int k = 0;
  for (int i = 0; i < n && k < MAXN; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (int j = 0; j < k; j++) if (names[j] == s) dup = true;
    if (dup) continue;
    names[k] = s.length() > 22 ? s.substring(0, 22) : s;
    opts[k] = names[k].c_str();
    k++;
  }
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF);
  opts[k] = wifiHaveCreds() ? "FORGET SAVED WIFI" : "CANCEL";
  int choice = menuList(k ? "Choose your WiFi" : "No networks found", opts, k + 1);
  if (choice == k) {
    if (wifiHaveCreds()) wifiForget();
    return;
  }
  String pass;
  if (!keyboardInput(String("Password for ") + names[choice], pass, 63, "CANCEL")) return;
  wifiSaveCreds(names[choice], pass);
  oracleScreen();
  if (syncWithFace()) speak("The heavens answer. I know the date and time now.");
  else speak("I could not reach the stars over that WiFi. Check the password and try again.");
}

static void setupMenu() {
  while (true) {
    static const char *const opts[] = {"EDIT BIRTH DATA", "WIFI + TIME SYNC", "SET DATE AND TIME",
                                       "CALIBRATE TOUCH", "BACK"};
    int c = menuList("SETUP", opts, 5);
    if (c == 0) enterBirthData();
    else if (c == 1) wifiSetup();
    else if (c == 2) enterDate();
    else if (c == 3) runTouchCalibration();
    else return;
  }
}

static bool ensureClock() {
  while (!clockValid()) {
    oracleScreen();
    setMood(MOOD_SURPRISED);
    static const char *const opts[] = {"WIFI", "ENTER DATE", "LATER"};
    int c = ask("I cannot sense today's date. How shall I learn it?", opts, 3);
    setMood(MOOD_NORMAL);
    if (c == 0) wifiSetup();
    else if (c == 1) enterDate();
    else return false;
  }
  return true;
}

void setup() {
  Serial.begin(115200);
  hwBegin();
  loadProfile();
  oracleBegin();

  if (!touchCalibrated() || touchHeldAtBoot()) runTouchCalibration();

  oracleScreen();
  if (wifiHaveCreds()) syncWithFace();

  if (!profile.valid) {
    setMood(MOOD_HAPPY);
    speak("Greetings, seeker. I am the ^Oracle^. I read the sky as it was the moment you were born."
          "|To draw your chart I need your birthday, the time you were born, and where. Shall we begin?");
    setMood(MOOD_NORMAL);
    enterBirthData();
    Chart natal;
    natalChart(natal);
    oracleScreen();
    setMood(MOOD_HAPPY);
    String who = profile.name[0] ? String(profile.name) : String("seeker");
    String msg = "Thank you, ^" + who + "^. " + bigThree(natal);
    if (!profile.timeKnown) msg += " Without your birth time, your rising sign stays hidden.";
    speak(msg);
    setMood(MOOD_NORMAL);
  }
  ensureClock();
}

void loop() {
  oracleScreen();
  static const char *const GREET[] = {
    "Welcome back, %s. What shall I reveal?",
    "The stars are restless, %s. Choose.",
    "Ah, %s. The veil is thin today.",
    "I have been waiting, %s. Ask.",
  };
  char buf[96];
  String who = profile.name[0] ? String(profile.name) : String("seeker");
  snprintf(buf, sizeof(buf), GREET[random(4)], ("^" + who + "^").c_str());
  static const char *const MENU[] = {"CHART", "TODAY", "TAROT", "SETUP"};
  int c = ask(buf, MENU, 4);

  Chart natal, now;
  natalChart(natal);
  if (c == 0) {
    if (clockValid()) transitChart(now); else now = natal;
    showChart(natal, now);
  } else if (c == 1) {
    if (!ensureClock()) return;
    transitChart(now);
    oracleScreen();
    setMood(MOOD_MYSTIC);
    speak(dailyReading(natal, now));
    setMood(MOOD_NORMAL);
  } else if (c == 2) {
    if (!ensureClock()) return;
    transitChart(now);
    tarotDraw(natal, now);
  } else {
    setupMenu();
  }
}
