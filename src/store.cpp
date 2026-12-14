#include "store.h"
#include "config.h"
#include "cities.h"
#include <Preferences.h>
#include <WiFi.h>
#include <sys/time.h>
#include <time.h>

Profile profile;

// ---- People: up to MAX_PEOPLE profiles, each in its own NVS namespace ----
static int activeSlot = 0;

static String slotNs(int i) { return String("p") + i; }

static void readProfile(const char *nsName, Profile &pr) {
  Preferences p;
  p.begin(nsName, true);
  pr.valid = p.getBool("valid", false);
  p.getString("name", pr.name, sizeof(pr.name));
  pr.year = p.getInt("y", 2000);
  pr.month = p.getInt("mo", 1);
  pr.day = p.getInt("d", 1);
  pr.timeKnown = p.getBool("tk", false);
  pr.hour = p.getInt("h", 12);
  pr.minute = p.getInt("mi", 0);
  pr.birthTz = p.getFloat("btz", 0);
  pr.placeKnown = p.getBool("pk", false);
  pr.lat = p.getFloat("lat", 0);
  pr.lon = p.getFloat("lon", 0);
  pr.homeTz = p.getFloat("htz", 0);
  pr.homeKnown = p.getBool("hk", false);
  pr.homeLat = p.getFloat("hlat", 0);
  pr.homeLon = p.getFloat("hlon", 0);
  p.getString("bplace", pr.birthPlace, sizeof(pr.birthPlace));
  p.getString("hplace", pr.homePlace, sizeof(pr.homePlace));
  pr.homeZone = p.getInt("hzone", -1);
  if (pr.homeZone >= tzCount()) pr.homeZone = -1;
  p.end();
}

static void writeProfile(const char *nsName, const Profile &pr) {
  Preferences p;
  p.begin(nsName, false);
  p.putBool("valid", pr.valid);
  p.putString("name", pr.name);
  p.putInt("y", pr.year);
  p.putInt("mo", pr.month);
  p.putInt("d", pr.day);
  p.putBool("tk", pr.timeKnown);
  p.putInt("h", pr.hour);
  p.putInt("mi", pr.minute);
  p.putFloat("btz", pr.birthTz);
  p.putBool("pk", pr.placeKnown);
  p.putFloat("lat", pr.lat);
  p.putFloat("lon", pr.lon);
  p.putFloat("htz", pr.homeTz);
  p.putBool("hk", pr.homeKnown);
  p.putFloat("hlat", pr.homeLat);
  p.putFloat("hlon", pr.homeLon);
  p.putString("bplace", pr.birthPlace);
  p.putString("hplace", pr.homePlace);
  p.putInt("hzone", pr.homeZone);
  p.end();
}

static bool slotValid(int i) {
  Preferences p;
  p.begin(slotNs(i).c_str(), true);
  bool v = p.getBool("valid", false);
  p.end();
  return v;
}

int listPeople(int *slots) {
  int n = 0;
  for (int i = 0; i < MAX_PEOPLE; i++) if (slotValid(i)) slots[n++] = i;
  return n;
}

String personName(int slot) {
  Profile pr;
  readProfile(slotNs(slot).c_str(), pr);
  return pr.name[0] ? String(pr.name) : String("Seeker ") + (slot + 1);
}

int activePerson() { return activeSlot; }

void selectPerson(int slot) {
  activeSlot = slot;
  Preferences p;
  p.begin("people", false);
  p.putInt("active", slot);
  p.end();
  readProfile(slotNs(slot).c_str(), profile);
}

int newPersonSlot() {
  for (int i = 0; i < MAX_PEOPLE; i++)
    if (!slotValid(i)) { activeSlot = i; profile = Profile(); return i; }
  return -1;
}

void deletePerson(int slot) {
  Preferences p;
  p.begin(slotNs(slot).c_str(), false);
  p.clear();
  p.end();
  if (slot == activeSlot) {
    int slots[MAX_PEOPLE];
    int n = listPeople(slots);
    if (n) selectPerson(slots[0]);
    else { activeSlot = 0; profile = Profile(); }
  }
}

void loadProfile() {
  // One-time migration from the single-profile firmware.
  if (!slotValid(0)) {
    Profile old;
    readProfile("oracle", old);
    if (old.valid) writeProfile("p0", old);
  }
  Preferences p;
  p.begin("people", true);
  int a = p.getInt("active", 0);
  p.end();
  int slots[MAX_PEOPLE];
  int n = listPeople(slots);
  bool ok = false;
  for (int i = 0; i < n; i++) if (slots[i] == a) ok = true;
  if (!ok) a = n ? slots[0] : 0;
  activeSlot = a;
  readProfile(slotNs(a).c_str(), profile);
}

void saveProfile() { writeProfile(slotNs(activeSlot).c_str(), profile); }

void natalChart(Chart &out) {
  // Unknown birth time: use local noon, the traditional compromise (the
  // Moon is then at most ~6 degrees off).
  double localH = profile.timeKnown ? profile.hour + profile.minute / 60.0 : 12.0;
  double ut = localH - profile.birthTz;
  double d = astroDayNumber(profile.year, profile.month, profile.day, ut);
  computeChart(d, profile.timeKnown && profile.placeKnown, profile.lat, profile.lon, out);
}

double nowDayNumber() {
  time_t t = time(nullptr);
  // Unix day 0 (1970-01-01 0h UT) is Schlyter day -10956.
  return -10956.0 + (double)t / 86400.0;
}

void transitChart(Chart &out) {
  computeChart(nowDayNumber(), profile.placeKnown, profile.lat, profile.lon, out);
}

bool skyLocation(float &lat, float &lon) {
  if (profile.homeKnown) { lat = profile.homeLat; lon = profile.homeLon; return true; }
  if (profile.placeKnown) { lat = profile.lat; lon = profile.lon; return true; }
  return false;
}

bool tzLonMismatch(float tz, float lon) {
  float diff = fabsf(lon / 15.0f - tz);
  if (diff > 12) diff = 24 - diff;
  return diff > 3.5f;
}

bool clockValid() { return time(nullptr) > 1700000000; }

static long daysFromCivil(int y, int m, int d) {
  // Howard Hinnant's algorithm: days since 1970-01-01.
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}

float homeOffsetNow() {
  if (profile.homeZone >= 0) return tzOffsetAtUtc(profile.homeZone, (int64_t)time(nullptr));
  return profile.homeTz;
}

void setClockLocal(int y, int mo, int d, int h, int mi) {
  long days = daysFromCivil(y, mo, d);
  float off = profile.homeZone >= 0 ? tzOffsetAtLocal(profile.homeZone, y, mo, d, h, mi) : profile.homeTz;
  time_t t = (time_t)days * 86400 + h * 3600 + mi * 60 - (time_t)(off * 3600);
  struct timeval tv = {t, 0};
  settimeofday(&tv, nullptr);
}

void localNow(int &y, int &mo, int &d, int &h, int &mi, int &wday) {
  time_t t = time(nullptr) + (time_t)(homeOffsetNow() * 3600);
  struct tm tmv;
  gmtime_r(&t, &tmv);
  y = tmv.tm_year + 1900; mo = tmv.tm_mon + 1; d = tmv.tm_mday;
  h = tmv.tm_hour; mi = tmv.tm_min; wday = tmv.tm_wday;
}

uint32_t localDayIndex() {
  time_t t = time(nullptr) + (time_t)(homeOffsetNow() * 3600);
  return (uint32_t)(t / 86400);
}

bool wifiHaveCreds() { return wifiSsid().length() > 0; }

String wifiSsid() {
  Preferences p;
  p.begin("wifi", true);
  String s = p.getString("ssid", DEFAULT_WIFI_SSID);
  p.end();
  return s;
}

void wifiSaveCreds(const String &ssid, const String &pass) {
  Preferences p;
  p.begin("wifi", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
}

void wifiForget() {
  Preferences p;
  p.begin("wifi", false);
  p.clear();
  p.end();
}

bool syncTimeOverWifi(uint32_t timeoutMs) {
  Preferences p;
  p.begin("wifi", true);
  String ssid = p.getString("ssid", DEFAULT_WIFI_SSID);
  String pass = p.getString("pass", DEFAULT_WIFI_PASS);
  p.end();
  if (ssid.length() == 0) return false;

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(100);
  bool ok = false;
  if (WiFi.status() == WL_CONNECTED) {
    configTime(0, 0, NTP_SERVER1, NTP_SERVER2);
    while (!clockValid() && millis() - start < timeoutMs + 8000) delay(100);
    ok = clockValid();
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  return ok;
}
