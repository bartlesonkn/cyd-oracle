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
  bool homeKnown = false; // where you live now (for the sky map); falls back to birth place
  float homeLat = 0, homeLon = 0;
  // Picked from the city list (empty / -1 when typed in by hand).
  char birthPlace[33] = "";
  char homePlace[33] = "";
  int homeZone = -1;      // time zone rule of home: daylight saving follows it automatically
};

extern Profile profile;

// People (several saved profiles, one active)
#define MAX_PEOPLE 5
void loadProfile();            // loads the last active person
void saveProfile();            // saves `profile` into the active slot
int listPeople(int *slots);    // fills slot numbers of saved people, returns count
String personName(int slot);
int activePerson();
void selectPerson(int slot);
int newPersonSlot();           // makes a free slot active with a blank profile; -1 if full
void deletePerson(int slot);

// Natal chart for the saved profile.
void natalChart(Chart &out);
// Chart for "now" (for transits). Angles use the birth place if known.
void transitChart(Chart &out);

// Days since 2000 Jan 0.0 UT for the current moment.
double nowDayNumber();
// Observer location for the sky map: home if known, else birth place.
bool skyLocation(float &lat, float &lon);
// True when a longitude is far from where its UTC offset says it should be
// (usually a missing minus sign on a west longitude or the offset).
bool tzLonMismatch(float tz, float lon);

// UTC offset where you live, right now (follows daylight saving when the
// home city is known, otherwise the fixed homeTz).
float homeOffsetNow();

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
