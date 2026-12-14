#include "cities.h"
#include "cities_data.h"
#include <string.h>
#include <ctype.h>

// ------------------------------------------------------------------ search -
// Normalised character: lower case, '-' counts as a space, '.' and '\'' are skipped.
static inline char norm(char c) {
  if (c == '-') return ' ';
  return (char)tolower((unsigned char)c);
}
static inline bool skipCh(char c) { return c == '.' || c == '\''; }

// Does `s` (from position p) start with query q (already normalised)?
static bool matchAt(const char *s, const char *q) {
  while (*q) {
    while (*s && skipCh(*s)) s++;
    if (!*s || norm(*s) != *q) return false;
    s++; q++;
  }
  return true;
}

int citySearch(const String &query, CityHit *out, int maxHits) {
  char q[32]; int n = 0;
  for (unsigned i = 0; i < query.length() && n < 31; i++) {
    char c = query[i];
    if (skipCh(c)) continue;
    c = norm(c);
    if (c == ' ' && (n == 0 || q[n - 1] == ' ')) continue;
    q[n++] = c;
  }
  while (n && q[n - 1] == ' ') n--;
  q[n] = 0;
  if (!n) return 0;
  // Two passes: names that start with the query, then names with a later word that does.
  int found = 0;
  for (int pass = 0; pass < 2 && found < maxHits; pass++) {
    const char *s = CITY_NAMES;
    for (int i = 0; i < CITY_COUNT && found < maxHits; i++) {
      size_t len = strlen(s);
      bool hit = false;
      if (pass == 0) hit = matchAt(s, q);
      else if (!matchAt(s, q)) {
        for (const char *p = s; *p && !hit; p++)
          if ((*p == ' ' || *p == '-') && p[1]) hit = matchAt(p + 1, q);
      }
      if (hit) { out[found].idx = i; out[found].name = s; found++; }
      s += len + 1;
    }
  }
  return found;
}

String cityLabel(const CityHit &h) {
  const CityRec &r = CITY_RECS[h.idx];
  String s = h.name;
  if (r.st[0]) { s += ", "; s += r.st[0]; s += r.st[1]; return s; }
  for (int i = 0; i < COUNTRY_COUNT; i++)
    if (COUNTRIES[i][0] == r.cc[0] && COUNTRIES[i][1] == r.cc[1]) { s += ", "; s += COUNTRIES[i] + 2; return s; }
  s += ", "; s += r.cc[0]; s += r.cc[1];
  return s;
}

void cityCoords(int idx, float &lat, float &lon) {
  lat = CITY_RECS[idx].lat / 100.0f;
  lon = CITY_RECS[idx].lon / 100.0f;
}
int cityZone(int idx) { return CITY_RECS[idx].zone; }
int tzCount() { return TZ_RULE_COUNT; }

// --------------------------------------------------------------- tz rules -
int64_t daysFromCivil64(int y, int m, int d) {
  y -= m <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

static int dowOf(int64_t days) {  // 0 = Sunday; 1970-01-01 was a Thursday
  int r = (int)((days + 4) % 7);
  return r < 0 ? r + 7 : r;
}
static bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static int monthDays(int y, int m) {
  static const int D[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && isLeap(y) ? 29 : D[m - 1];
}

struct TzRule {
  long stdOff = 0, dstOff = 0;   // seconds east of UTC
  bool hasDst = false;
  char kind[2] = {0, 0};        // 'M', 'J' or 'n'
  int a[2] = {0, 0}, b[2] = {0, 0}, c[2] = {0, 0};  // M: month, week, weekday; J/n: day
  long at[2] = {7200, 7200};    // local time of change, seconds
};

static const char *skipName(const char *p) {
  if (*p == '<') { while (*p && *p != '>') p++; return *p ? p + 1 : p; }
  while (*p && isalpha((unsigned char)*p)) p++;
  return p;
}

// [+-]hh[:mm[:ss]] -> seconds
static const char *parseTime(const char *p, long &secs) {
  int sign = 1;
  if (*p == '+') p++; else if (*p == '-') { sign = -1; p++; }
  long h = 0, m = 0, s = 0;
  while (isdigit((unsigned char)*p)) h = h * 10 + (*p++ - '0');
  if (*p == ':') { p++; while (isdigit((unsigned char)*p)) m = m * 10 + (*p++ - '0'); }
  if (*p == ':') { p++; while (isdigit((unsigned char)*p)) s = s * 10 + (*p++ - '0'); }
  secs = sign * (h * 3600 + m * 60 + s);
  return p;
}

static const char *parseNum(const char *p, int &v) {
  v = 0;
  while (isdigit((unsigned char)*p)) v = v * 10 + (*p++ - '0');
  return p;
}

static void parseRule(const char *s, TzRule &r) {
  const char *p = skipName(s);
  long off;
  p = parseTime(p, off);
  r.stdOff = -off;
  if (!*p) return;
  p = skipName(p);
  r.hasDst = true;
  r.dstOff = r.stdOff + 3600;
  if (*p && *p != ',') { p = parseTime(p, off); r.dstOff = -off; }
  for (int k = 0; k < 2 && *p == ','; k++) {
    p++;
    if (*p == 'M') {
      r.kind[k] = 'M';
      p = parseNum(p + 1, r.a[k]); if (*p == '.') p++;
      p = parseNum(p, r.b[k]); if (*p == '.') p++;
      p = parseNum(p, r.c[k]);
    } else if (*p == 'J') {
      r.kind[k] = 'J'; p = parseNum(p + 1, r.a[k]);
    } else {
      r.kind[k] = 'n'; p = parseNum(p, r.a[k]);
    }
    if (*p == '/') p = parseTime(p + 1, r.at[k]);
  }
  if (!r.kind[0]) { r.kind[0] = r.kind[1] = 'M'; r.a[0] = 3; r.b[0] = 2; r.a[1] = 11; r.b[1] = 1; }
}

// Day number (days since 1970) of a transition in a year.
static int64_t ruleDay(const TzRule &r, int k, int y) {
  if (r.kind[k] == 'M') {
    int64_t first = daysFromCivil64(y, r.a[k], 1);
    int d = (r.c[k] - dowOf(first) + 7) % 7;      // first such weekday
    int day = 1 + d + (r.b[k] - 1) * 7;
    if (r.b[k] == 5) while (day > monthDays(y, r.a[k])) day -= 7;
    return first + day - 1;
  }
  int64_t jan1 = daysFromCivil64(y, 1, 1);
  if (r.kind[k] == 'J') {           // 1..365, Feb 29 never counted
    int n = r.a[k];
    if (isLeap(y) && n >= 60) n++;
    return jan1 + n - 1;
  }
  return jan1 + r.a[k];             // 0..365
}

static void yearOf(int64_t utc, int &y) {
  int64_t days = utc >= 0 ? utc / 86400 : (utc - 86399) / 86400;
  // civil_from_days (year only)
  days += 719468;
  int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  unsigned doe = (unsigned)(days - era * 146097);
  unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned mp = (5 * doy + 2) / 153;
  unsigned m = mp < 10 ? mp + 3 : mp - 9;
  y = (int)(yoe + era * 400) + (m <= 2);
}

static bool inDst(const TzRule &r, int64_t utc) {
  if (!r.hasDst) return false;
  int y;
  yearOf(utc + r.stdOff, y);
  int64_t start = ruleDay(r, 0, y) * 86400 + r.at[0] - r.stdOff;   // given in standard time
  int64_t end = ruleDay(r, 1, y) * 86400 + r.at[1] - r.dstOff;     // given in daylight time
  if (start < end) return utc >= start && utc < end;
  return !(utc >= end && utc < start);                             // southern hemisphere
}

static bool loadRule(int zone, TzRule &r) {
  if (zone < 0 || zone >= TZ_RULE_COUNT) return false;
  parseRule(TZ_RULES[zone], r);
  return true;
}

float tzOffsetAtUtc(int zone, int64_t utc) {
  TzRule r;
  if (!loadRule(zone, r)) return 0;
  return (inDst(r, utc) ? r.dstOff : r.stdOff) / 3600.0f;
}

float tzOffsetAtLocal(int zone, int y, int mo, int d, int h, int mi) {
  TzRule r;
  if (!loadRule(zone, r)) return 0;
  int64_t local = daysFromCivil64(y, mo, d) * 86400 + h * 3600 + mi * 60;
  return (inDst(r, local - r.stdOff) ? r.dstOff : r.stdOff) / 3600.0f;
}

bool tzHasDst(int zone) {
  TzRule r;
  return loadRule(zone, r) && r.hasDst;
}
