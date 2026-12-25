// The Oracle: a birth chart fortune teller for the ESP32 Cheap Yellow Display.
#include <Arduino.h>
#include <WiFi.h>
#include "mail.h"
#include "hw.h"
#include "config.h"
#include "store.h"
#include "oracle.h"
#include "texts.h"
#include "chartview.h"
#include "tarot.h"
#include "moon.h"
#include "sky.h"
#include "voice.h"
#include "cities.h"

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

static String fmtOffset(float tz) {
  int mins = (int)lroundf(fabsf(tz) * 60);
  String s = String("UTC") + (tz < 0 ? "-" : "+") + (mins / 60);
  if (mins % 60) s += ":" + String(mins % 60 < 10 ? "0" : "") + (mins % 60);
  return s;
}

// One screen for a whole date and time: each line has -/+ steppers.
// timeKnown (optional) adds a TIME UNKNOWN toggle that greys out the time.
static void dateTimeScreen(const char *title, int &y, int &mo, int &d, int &h, int &mi, bool *timeKnown,
                           int yLo, int yHi) {
  static const char *const MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  static const char *const LBL[5] = {"YEAR", "MON", "DAY", "HOUR", "MIN"};
  const int ry0 = 26, pitch = 31, rh = 27;
  const int bx[4] = {58, 104, 232, 274}, bw[4] = {42, 34, 38, 42};
  static const char *const STEP_LBL[4] = {"-10", "-1", "+1", "+10"};
  const int steps[4] = {-10, -1, 1, 10};
  auto hasBig = [](int row) { return row == 0 || row == 4; };   // year and minute get +/-10
  bool known = timeKnown ? *timeKnown : true;
  auto drawValue = [&](int row) {
    int ry = ry0 + row * pitch;
    tft.fillRect(140, ry, 90, rh, TFT_BLACK);
    String v;
    if (row >= 3 && !known) v = "--";
    else if (row == 0) v = String(y);
    else if (row == 1) v = MON[mo - 1];
    else if (row == 2) v = String(d);
    else { char b[4]; snprintf(b, sizeof(b), "%02d", row == 3 ? h : mi); v = b; }
    keepCase = true;
    text8c(v, 185, ry + (rh - 16) / 2, row >= 3 && !known ? COL_DIMTEXT : COL_TEXT, 2);
    keepCase = false;
  };
  auto drawToggle = [&]() {
    button8(4, 190, 156, 34, known ? "TIME UNKNOWN" : "ADD TIME", false, COL_DIMVIO);
  };
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  text8c(title, 160, 5, COL_GOLD, 2);
  for (int row = 0; row < 5; row++) {
    int ry = ry0 + row * pitch;
    text8(LBL[row], 4, ry + (rh - 16) / 2, COL_GOLD, 2);
    for (int k = 0; k < 4; k++) {
      if ((k == 0 || k == 3) && !hasBig(row)) continue;
      button8(bx[k], ry, bw[k], rh, STEP_LBL[k]);
    }
    drawValue(row);
  }
  if (timeKnown) drawToggle();
  button8(timeKnown ? 166 : 84, 190, timeKnown ? 150 : 152, 34, "OK", false, COL_GOLD);
  flushTouch();
  auto clampDay = [&]() { int dm = daysInMonth(y, mo); if (d > dm) d = dm; };
  while (true) {
    int x, ty;
    if (!pollTap(x, ty)) { delay(5); continue; }
    if (ty >= 188) {
      if (timeKnown && x < 162) { known = !known; drawToggle(); drawValue(3); drawValue(4); continue; }
      if (x >= (timeKnown ? 166 : 84)) break;
      continue;
    }
    int row = (ty - ry0) / pitch;
    if (ty < ry0 || row > 4 || ty > ry0 + row * pitch + rh) continue;
    int k = -1;
    for (int i = 0; i < 4; i++) if (x >= bx[i] && x < bx[i] + bw[i]) k = i;
    if (k < 0 || ((k == 0 || k == 3) && !hasBig(row))) continue;
    if (row >= 3 && !known) { known = true; if (timeKnown) drawToggle(); drawValue(3); drawValue(4); }
    int st = steps[k];
    if (row == 0) { y = constrain(y + st, yLo, yHi); clampDay(); drawValue(2); }
    else if (row == 1) { mo = (mo - 1 + st + 120) % 12 + 1; clampDay(); drawValue(2); }
    else if (row == 2) { int dm = daysInMonth(y, mo); d = (d - 1 + st + dm * 10) % dm + 1; }
    else if (row == 3) h = (h + st + 240) % 24;
    else mi = (mi + st + 600) % 60;
    drawValue(row);
  }
  if (timeKnown) *timeKnown = known;
}

// The city part of a saved place label ("Chicago, IL" -> "Chicago").
static String placeQuery(const char *place) {
  String s = place;
  int c = s.indexOf(',');
  return c > 0 ? s.substring(0, c) : s;
}

// Type a city name and pick it from the matches.
// Returns 1 = picked, 0 = not listed (enter numbers by hand), -1 = skipped.
// Each match shows the UTC offset in force at `when` (y, mo, d, h, mi), or now if null.
static int pickCity(const String &prompt, const char *skipLabel, const String &initial, CityHit &hit,
                    String &label, const int *when = nullptr) {
  String q = initial;
  while (true) {
    if (!keyboardInput(prompt, q, 24, skipLabel)) return -1;
    static CityHit hits[5];
    static String labels[5], shown[5];
    const char *opts[7];
    int n = citySearch(q, hits, 5);
    for (int i = 0; i < n; i++) {
      labels[i] = cityLabel(hits[i]);
      int z = cityZone(hits[i].idx);
      float off = when ? tzOffsetAtLocal(z, when[0], when[1], when[2], when[3], when[4])
                       : tzOffsetAtUtc(z, (int64_t)time(nullptr));
      shown[i] = labels[i] + "  " + fmtOffset(off);
      opts[i] = shown[i].c_str();
    }
    opts[n] = "SEARCH AGAIN";
    opts[n + 1] = "NOT LISTED: TYPE IT IN";
    int c = menuList(n ? "Which one?" : "No city by that name", opts, n + 2);
    if (c < n) { hit = hits[c]; label = labels[c]; return 1; }
    if (c == n + 1) return 0;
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
  // Birth date and time on one screen. The time sets the Moon exactly and the rising sign.
  if (!editing) { p.year = 1990; p.month = 1; p.day = 1; p.hour = 12; p.minute = 0; p.timeKnown = true; }
  dateTimeScreen("When were you born?", p.year, p.month, p.day, p.hour, p.minute, &p.timeKnown, 1900, 2099);
  if (!p.timeKnown) { p.hour = 12; p.minute = 0; }

  // Birth place: pick the city; its time zone gives the UTC offset at birth.
  int birthZone = -1;
  {
    CityHit hit; String label;
    String initial = editing && p.birthPlace[0] ? placeQuery(p.birthPlace) : String("");
    const int when[5] = {p.year, p.month, p.day, p.hour, p.minute};
    int r = pickCity("What CITY were you born in?", "SKIP PLACE", initial, hit, label, when);
    if (r == 1) {
      p.placeKnown = true;
      cityCoords(hit.idx, p.lat, p.lon);
      strlcpy(p.birthPlace, label.c_str(), sizeof(p.birthPlace));
      birthZone = cityZone(hit.idx);
      p.birthTz = tzOffsetAtLocal(birthZone, p.year, p.month, p.day, p.hour, p.minute);
    } else {
      p.birthPlace[0] = 0;
      askNumber("UTC offset where you were BORN?",
                "NY -5 (summer -4), LA -8, London 0, India 5.5", -12, 14, f, true, true,
                nullptr, editing ? fmtNum(p.birthTz) : "");
      p.birthTz = f;
      p.placeKnown = r == 0 &&
                     askNumber("Birth place LATITUDE?", "North +, South -. e.g. New York 40.7", -90,
                               90, f, true, true, "SKIP PLACE",
                               editing && p.placeKnown ? fmtNum(p.lat) : "");
      if (p.placeKnown) {
        p.lat = f;
        askNumber("Birth place LONGITUDE?", "East +, West -. e.g. New York -74.0", -180, 180, f, true,
                  true, nullptr, editing ? fmtNum(p.lon) : "");
        p.lon = f;
      }
    }
  }

  // Where you live now: today's date, daylight saving and the sky map.
  {
    CityHit hit; String label;
    String initial = editing && p.homePlace[0] ? placeQuery(p.homePlace) : String("");
    int r = pickCity("What CITY do you live in now?", "SAME AS BIRTH", initial, hit, label);
    p.homeZone = -1;
    p.homePlace[0] = 0;
    if (r == 1) {
      p.homeKnown = true;
      cityCoords(hit.idx, p.homeLat, p.homeLon);
      strlcpy(p.homePlace, label.c_str(), sizeof(p.homePlace));
      p.homeZone = cityZone(hit.idx);
    } else if (r < 0 && birthZone >= 0) {
      p.homeKnown = false;          // same place as birth
      p.homeZone = birthZone;
    } else {
      askNumber("UTC offset where you LIVE now?", "Used for today's date and readings", -12, 14, f,
                true, true, nullptr, fmtNum(editing ? p.homeTz : p.birthTz));
      p.homeTz = f;
      p.homeKnown = r == 0 &&
                    askNumber("LATITUDE where you live now?", "For the sky map. North +, South -",
                              -90, 90, f, true, true, "SAME AS BIRTH",
                              editing && p.homeKnown ? fmtNum(p.homeLat) : "");
      if (p.homeKnown) {
        p.homeLat = f;
        askNumber("LONGITUDE where you live now?", "East +, West -", -180, 180, f, true, true, nullptr,
                  editing && p.homeKnown ? fmtNum(p.homeLon) : "");
        p.homeLon = f;
      }
    }
    if (p.homeZone >= 0) p.homeTz = tzOffsetAtUtc(p.homeZone, (int64_t)time(nullptr));
  }
  if (p.homeZone < 0) {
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
  dateTimeScreen("Today's date and time", y, mo, d, h, mi, nullptr, 2024, 2099);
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
                                       "SET DATE AND TIME",
#if HAS_TOUCH
                                       "CALIBRATE TOUCH",
#else
                                       "INVERT COLOURS",
#endif
                                       "BACK"};
    int c = menuList("SETUP", opts, 7);
    if (c == 0) styleScreen();
    else if (c == 1) { peopleMenu(); return; }
    else if (c == 2) enterBirthData();
    else if (c == 3) wifiSetup();
    else if (c == 4) enterDate();
#if HAS_TOUCH
    else if (c == 5) runTouchCalibration();
#else
    else if (c == 5) toggleInvert();
#endif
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
  Serial.println("[oracle] boot");
  hwBegin();
  loadStyle();
  loadProfile();
  oracleBegin();
  voiceBegin();

#if HAS_TOUCH
  if (!touchCalibrated() || touchHeldAtBoot()) runTouchCalibration();
#endif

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
  // He greets each person aloud once, then again only after a few quiet minutes.
  static String greeted;
  static uint32_t greetedAt = 0;
  bool aloud = greeted != whoName() || millis() - greetedAt > 300000;
  greeted = whoName();
  greetedAt = millis();
  int c = ask(buf, MENU, 6, aloud);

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
      CityHit hit; String label;
      int r = pickCity("What CITY do you live in now?", "CANCEL", "", hit, label);
      if (r < 0) return;
      if (r == 1) {
        cityCoords(hit.idx, profile.homeLat, profile.homeLon);
        strlcpy(profile.homePlace, label.c_str(), sizeof(profile.homePlace));
        profile.homeZone = cityZone(hit.idx);
      } else {
        float f;
        if (!askNumber("LATITUDE where you live now?", "North +, South -", -90, 90, f, true, true, "CANCEL", "")) return;
        profile.homeLat = f;
        if (!askNumber("LONGITUDE where you live now?", "East +, West -", -180, 180, f, true, true, "CANCEL", "")) return;
        profile.homeLon = f;
      }
      profile.homeKnown = true;
      saveProfile();
    }
    showSky();
  } else if (c == 4) {
    if (!ensureClock()) return;
    transitChart(now);
    showMoon(now);
  } else {
    static const char *const more[] = {"SWITCH PERSON", "EMAIL CHART + READING", "ORACLE STYLE", "SETUP",
#if HAS_VOICE
                                       "VOICE",
#endif
                                       "BACK"};
    int m = menuList("MORE", more, sizeof(more) / sizeof(more[0]));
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
#if HAS_VOICE
    else if (m == 4) voiceScreen();
#endif
  }
}
