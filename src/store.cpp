#include "store.h"
#include "config.h"
#include <Preferences.h>
#include <WiFi.h>
#include <sys/time.h>
#include <time.h>

Profile profile;

void loadProfile() {
  Preferences p;
  p.begin("oracle", true);
  profile.valid = p.getBool("valid", false);
  p.getString("name", profile.name, sizeof(profile.name));
  profile.year = p.getInt("y", 2000);
  profile.month = p.getInt("mo", 1);
  profile.day = p.getInt("d", 1);
  profile.timeKnown = p.getBool("tk", false);
  profile.hour = p.getInt("h", 12);
  profile.minute = p.getInt("mi", 0);
  profile.birthTz = p.getFloat("btz", 0);
  profile.placeKnown = p.getBool("pk", false);
  profile.lat = p.getFloat("lat", 0);
  profile.lon = p.getFloat("lon", 0);
  profile.homeTz = p.getFloat("htz", 0);
  p.end();
}

void saveProfile() {
  Preferences p;
  p.begin("oracle", false);
  p.putBool("valid", profile.valid);
  p.putString("name", profile.name);
  p.putInt("y", profile.year);
  p.putInt("mo", profile.month);
  p.putInt("d", profile.day);
  p.putBool("tk", profile.timeKnown);
  p.putInt("h", profile.hour);
  p.putInt("mi", profile.minute);
  p.putFloat("btz", profile.birthTz);
  p.putBool("pk", profile.placeKnown);
  p.putFloat("lat", profile.lat);
  p.putFloat("lon", profile.lon);
  p.putFloat("htz", profile.homeTz);
  p.end();
}

void natalChart(Chart &out) {
  // Unknown birth time: use local noon, the traditional compromise (the
  // Moon is then at most ~6 degrees off).
  double localH = profile.timeKnown ? profile.hour + profile.minute / 60.0 : 12.0;
  double ut = localH - profile.birthTz;
  double d = astroDayNumber(profile.year, profile.month, profile.day, ut);
  computeChart(d, profile.timeKnown && profile.placeKnown, profile.lat, profile.lon, out);
}

static double nowDayNumber() {
  time_t t = time(nullptr);
  // Unix day 0 (1970-01-01 0h UT) is Schlyter day -10956.
  return -10956.0 + (double)t / 86400.0;
}

void transitChart(Chart &out) {
  computeChart(nowDayNumber(), profile.placeKnown, profile.lat, profile.lon, out);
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

void setClockLocal(int y, int mo, int d, int h, int mi) {
  long days = daysFromCivil(y, mo, d);
  time_t t = (time_t)days * 86400 + h * 3600 + mi * 60 - (time_t)(profile.homeTz * 3600);
  struct timeval tv = {t, 0};
  settimeofday(&tv, nullptr);
}

void localNow(int &y, int &mo, int &d, int &h, int &mi, int &wday) {
  time_t t = time(nullptr) + (time_t)(profile.homeTz * 3600);
  struct tm tmv;
  gmtime_r(&t, &tmv);
  y = tmv.tm_year + 1900; mo = tmv.tm_mon + 1; d = tmv.tm_mday;
  h = tmv.tm_hour; mi = tmv.tm_min; wday = tmv.tm_wday;
}

uint32_t localDayIndex() {
  time_t t = time(nullptr) + (time_t)(profile.homeTz * 3600);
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
