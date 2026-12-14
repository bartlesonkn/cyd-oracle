// Built-in city list (GeoNames) and time zone rules, so places and UTC
// offsets can be picked by city name instead of typed in as numbers.
#pragma once
#include <Arduino.h>
#include <stdint.h>

struct CityHit {
  int idx;
  const char *name;
};

// Finds cities whose name (or a word in it) starts with `query`, case and
// punctuation ignored. Most populous first. Returns the number found.
int citySearch(const String &query, CityHit *out, int maxHits);
// "Springfield, IL" for US cities, "Paris, France" elsewhere.
String cityLabel(const CityHit &h);
void cityCoords(int idx, float &lat, float &lon);
int cityZone(int idx);

// Time zone rules (POSIX TZ strings, current rules).
int tzCount();
// UTC offset in hours at a moment given as seconds since 1970 (UTC).
float tzOffsetAtUtc(int zone, int64_t utc);
// UTC offset in hours in force at a local wall-clock time.
float tzOffsetAtLocal(int zone, int y, int mo, int d, int h, int mi);
bool tzHasDst(int zone);
int64_t daysFromCivil64(int y, int m, int d);
