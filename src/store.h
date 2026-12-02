// Saved birth profile, clock and WiFi.
#pragma once
#include <Arduino.h>
#include "astro.h"

struct Profile {
  bool valid = false;
  char name[17] = "";
  int year = 2000, month = 1, day = 1;
  bool timeKnown = false;
  int hour = 12, minute = 0;
  float birthTz = 0;      // UTC offset at birth, hours (include daylight saving)
  bool placeKnown = false;
  float lat = 0, lon = 0; // degrees, north / east positive
  float homeTz = 0;       // UTC offset where you live now, hours
};

extern Profile profile;

void loadProfile();
void saveProfile();

// Natal chart for the saved profile.
void natalChart(Chart &out);
// Chart for "now" (for transits). Angles use the birth place if known.
void transitChart(Chart &out);

// Clock
bool clockValid();
void setClockLocal(int y, int mo, int d, int h, int mi);
// Local date/time using profile.homeTz.
void localNow(int &y, int &mo, int &d, int &h, int &mi, int &wday);
uint32_t localDayIndex();   // days since 1970 in local time, changes at midnight

// WiFi / NTP
bool wifiHaveCreds();
void wifiSaveCreds(const String &ssid, const String &pass);
void wifiForget();
String wifiSsid();
// Connect, sync time, then turn WiFi off again. Returns true on success.
bool syncTimeOverWifi(uint32_t timeoutMs = 12000);
