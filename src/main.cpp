// The Oracle: a birth chart fortune teller for the ESP32 Cheap Yellow Display.
#include <Arduino.h>
#include <WiFi.h>
#include "mail.h"
#include "hw.h"
#include "store.h"
#include "oracle.h"
#include "texts.h"
#include "chartview.h"
#include "tarot.h"
#include "moon.h"
#include "sky.h"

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

  // Where you live now, for tonight's sky map.
  p.homeKnown = askNumber("LATITUDE where you live now?", "For the sky map. North +, South -",
                          -90, 90, f, true, true, "SAME AS BIRTH",
                          editing && p.homeKnown ? fmtNum(p.homeLat) : "");
  if (p.homeKnown) {
    p.homeLat = f;
    askNumber("LONGITUDE where you live now?", "East +, West -", -180, 180, f, true, true, nullptr,
              editing && p.homeKnown ? fmtNum(p.homeLon) : "");
    p.homeLon = f;
  }
  {
    float lon = p.homeKnown ? p.homeLon : p.lon;
    if ((p.homeKnown || p.placeKnown) && tzLonMismatch(p.homeTz, lon)) {
      oracleScreen();
      speak("Hmm. Your longitude and UTC offset do not agree. In the Americas both are ^negative^, "
            "for example Chicago is -87.6 and -6. You can fix it under SETUP, EDIT BIRTH DATA.");
    }
  }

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

static String whoName() { return profile.name[0] ? String(profile.name) : String("seeker"); }

static void welcomeNewPerson() {
  Chart natal;
  natalChart(natal);
  oracleScreen();
  setMood(MOOD_HAPPY);
  String msg = "Thank you, ^" + whoName() + "^. I will remember you. " + bigThree(natal);
  if (!profile.timeKnown) msg += " Without your birth time, your rising sign stays hidden.";
  speak(msg);
  setMood(MOOD_NORMAL);
}

static void addPerson() {
  if (newPersonSlot() < 0) {
    oracleScreen();
    speak("My memory holds five souls at most. Forget someone first.");
    return;
  }
  oracleScreen();
  speak("A new seeker. Tell me the moment you were born.");
  enterBirthData();
  welcomeNewPerson();
}

// "Who seeks the Oracle?" Returns false if cancelled.
static bool pickPerson(const char *title, bool allowNew, bool allowCancel, int &chosen) {
  int slots[MAX_PEOPLE];
  int n = listPeople(slots);
  static String names[MAX_PEOPLE];
  const char *opts[MAX_PEOPLE + 2];
  int k = 0;
  for (int i = 0; i < n; i++) { names[i] = personName(slots[i]); opts[k++] = names[i].c_str(); }
  int newIdx = -1, cancelIdx = -1;
  if (allowNew && n < MAX_PEOPLE) { newIdx = k; opts[k++] = "SOMEONE NEW"; }
  if (allowCancel && k < 6) { cancelIdx = k; opts[k++] = "CANCEL"; }
  int c = menuList(title, opts, k);
  if (c == cancelIdx) return false;
  if (c == newIdx) { chosen = -1; return true; }
  chosen = slots[c];
  return true;
}

static void peopleMenu() {
  while (true) {
    static const char *const opts[] = {"SWITCH PERSON", "ADD PERSON", "FORGET A PERSON", "BACK"};
    int c = menuList("PEOPLE", opts, 4);
    int slot;
    if (c == 0) {
      if (pickPerson("Who seeks the Oracle?", true, true, slot)) {
        if (slot < 0) addPerson(); else selectPerson(slot);
        return;
      }
    } else if (c == 1) {
      addPerson();
      return;
    } else if (c == 2) {
      if (pickPerson("Forget whom?", false, true, slot)) {
        oracleScreen();
        static const char *const yn[] = {"FORGET", "KEEP"};
        String q = "Forget ^" + personName(slot) + "^ forever?";
        if (ask(q, yn, 2) == 0) {
          deletePerson(slot);
          int slots[MAX_PEOPLE];
          if (listPeople(slots) == 0) { addPerson(); return; }
        }
      }
    } else return;
  }
}

static void setupMenu() {
  while (true) {
    static const char *const opts[] = {"ORACLE STYLE", "PEOPLE", "EDIT BIRTH DATA", "WIFI + TIME SYNC",
                                       "SET DATE AND TIME", "CALIBRATE TOUCH", "BACK"};
    int c = menuList("SETUP", opts, 7);
    if (c == 0) styleScreen();
    else if (c == 1) { peopleMenu(); return; }
    else if (c == 2) enterBirthData();
    else if (c == 3) wifiSetup();
    else if (c == 4) enterDate();
    else if (c == 5) runTouchCalibration();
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
  loadStyle();
  loadProfile();
  oracleBegin();

  if (!touchCalibrated() || touchHeldAtBoot()) runTouchCalibration();

  oracleScreen();
  if (wifiHaveCreds()) syncWithFace();

  int slots[MAX_PEOPLE];
  int n = listPeople(slots);
  if (n == 0) {
    setMood(MOOD_HAPPY);
    speak("Greetings, seeker. I am the ^Oracle^. I read the sky as it was the moment you were born."
          "|To draw your chart I need your birthday, the time you were born, and where. Shall we begin?");
    setMood(MOOD_NORMAL);
    newPersonSlot();
    enterBirthData();
    welcomeNewPerson();
    oracleScreen();
    speak("One more thing. I present myself however you prefer. You can change my look any time in ^SETUP^, under ^ORACLE STYLE^.");
  } else if (n > 1) {
    int slot;
    pickPerson("Who seeks the Oracle?", true, false, slot);
    if (slot < 0) addPerson(); else selectPerson(slot);
  }
  ensureClock();
}

void loop() {
  oracleScreen();
  static const char *const GREET[] = {
    "Welcome back, %s.",
    "Ah, %s. Choose.",
    "I see you, %s.",
    "Ask, %s.",
  };
  char buf[96];
  snprintf(buf, sizeof(buf), GREET[random(4)], ("^" + whoName() + "^").c_str());
  static const char *const MENU[] = {"CHART", "TODAY", "TAROT", "SKY", "MOON", "MORE"};
  int c = ask(buf, MENU, 6);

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
    tarotMenu(natal, now);
  } else if (c == 3) {
    if (!ensureClock()) return;
    float lat, lon;
    if (!skyLocation(lat, lon)) {
      float f;
      if (!askNumber("LATITUDE where you live now?", "North +, South -", -90, 90, f, true, true, "CANCEL", "")) return;
      profile.homeLat = f;
      if (!askNumber("LONGITUDE where you live now?", "East +, West -", -180, 180, f, true, true, "CANCEL", "")) return;
      profile.homeLon = f;
      profile.homeKnown = true;
      saveProfile();
    }
    showSky();
  } else if (c == 4) {
    if (!ensureClock()) return;
    transitChart(now);
    showMoon(now);
  } else {
    static const char *const more[] = {"SWITCH PERSON", "EMAIL CHART + READING", "ORACLE STYLE", "SETUP", "BACK"};
    int m = menuList("MORE", more, 5);
    if (m == 0) {
      int slot;
      if (pickPerson("Who seeks the Oracle?", true, true, slot)) {
        if (slot < 0) addPerson(); else selectPerson(slot);
        oracleScreen();
        setMood(MOOD_HAPPY);
        speak("Hello, ^" + whoName() + "^. Your stars are ready.");
        setMood(MOOD_NORMAL);
      }
    } else if (m == 1) {
      bool ok = clockValid();
      if (ok) transitChart(now);
      emailReading(natal, ok ? now : natal, ok);
    } else if (m == 2) styleScreen();
    else if (m == 3) setupMenu();
  }
}
