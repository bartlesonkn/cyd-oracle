#include "sky.h"
#include "hw.h"
#include "oracle.h"
#include "store.h"
#include "moon.h"
#include "glyphs.h"
#include <math.h>

#if __has_include("sky_data.h")
#include "sky_data.h"
#define HAVE_SKY 1
#endif

static const int CX = 120, CY = 120, R = 116;
static double lstNow, latNow;

// Altitude/azimuth -> screen. Zenith in the centre, horizon on the rim,
// north up and east on the LEFT (as when you lie on your back looking up).
static bool project(double ra, double dec, int &x, int &y, double *altOut = nullptr) {
  double alt, az;
  equatorialToHorizon(ra, dec, lstNow, latNow, alt, az);
  if (altOut) *altOut = alt;
  double r = R * (90.0 - alt) / 90.0;
  double a = az * M_PI / 180.0;
  x = CX - (int)lround(r * sin(a));
  y = CY - (int)lround(r * cos(a));
  return alt > 0;
}

static uint16_t starColour(uint8_t c) {
  static const uint16_t COLS[5] = {0xAEDF, 0xEF7F, 0xFFFB, 0xFEB3, 0xFC8F};
  return COLS[c % 5];
}

struct Visible { const char *name; double alt; };

static void drawSky(bool names, int &year, int &mo, int &day, int &hh, int &mi, String &summary) {
  setLandscape();
  tft.fillScreen(TFT_BLACK);
  float lat, lon;
  skyLocation(lat, lon);
  latNow = lat;

  // "Tonight": now if it is dark-ish, otherwise 10 PM local today.
  int wd;
  localNow(year, mo, day, hh, mi, wd);
  double d = nowDayNumber();
  if (hh >= 6 && hh < 19) {
    d += ((22 - hh) * 60 - mi) / 1440.0;
    hh = 22; mi = 0;
  }
  lstNow = localSiderealDeg(d, lon);
  double eps = obliquityDeg(d);

  tft.fillCircle(CX, CY, R, 0x0006);
  for (int a = 30; a < 90; a += 30) {
    int rr = R * (90 - a) / 90;
    for (int t = 0; t < 360; t += 6) {
      float q = t * M_PI / 180;
      tft.drawPixel(CX + rr * cosf(q), CY + rr * sinf(q), 0x18C6);
    }
  }
  tft.drawCircle(CX, CY, R, COL_VIOLET);
  tft.drawCircle(CX, CY, R + 1, COL_DIMVIO);
  text8c("N", CX, 0, COL_GOLD, 1);
  text8c("S", CX, 232, COL_GOLD, 1);
  text8("E", 0, CY - 4, COL_GOLD, 1);
  text8("W", 234, CY - 4, COL_GOLD, 1);

  summary = "";
#ifdef HAVE_SKY
  // Constellation stick figures.
  int px = 0, py = 0; bool pv = false;
  for (uint16_t i = 0; i < SKY_LINE_COUNT; i++) {
    SkyPt p; memcpy_P(&p, &SKY_LINES[i], sizeof(p));
    if (p.ra == 0xFFFF) { pv = false; continue; }
    int x, y;
    double alt;
    project(p.ra / 100.0, p.dec / 100.0, x, y, &alt);
    bool v = alt > -2;
    if (v && pv) tft.drawLine(px, py, x, y, 0x2A70);
    px = x; py = y; pv = v;
  }
  // Stars, faintest first so bright ones sit on top.
  for (int i = SKY_STAR_COUNT - 1; i >= 0; i--) {
    SkyStar s; memcpy_P(&s, &SKY_STARS[i], sizeof(s));
    int x, y;
    if (!project(s.ra / 100.0, s.dec / 100.0, x, y)) continue;
    uint16_t c = starColour(s.col);
    if (s.mag10 < 5) tft.fillCircle(x, y, 2, c);
    else if (s.mag10 < 20) tft.fillCircle(x, y, 1, c);
    else if (s.mag10 < 32) { tft.drawPixel(x, y, c); tft.drawPixel(x + 1, y, c); tft.drawPixel(x, y + 1, c); }
    else tft.drawPixel(x, y, s.mag10 < 40 ? c : 0x8410);
  }
  // Constellations high in the sky, for the names and the Oracle's summary.
  Visible high[4] = {}; int nh = 0;
  for (int i = 0; i < SKY_NAME_COUNT; i++) {
    int x, y; double alt;
    if (!project(SKY_NAMES[i].ra / 100.0, SKY_NAMES[i].dec / 100.0, x, y, &alt)) continue;
    if (names && SKY_NAMES[i].rank <= 2) {
      tft.setTextFont(1); tft.setTextSize(1);
      tft.setTextColor(0x7BEF);
      tft.setTextDatum(MC_DATUM);
      tft.drawString(SKY_NAMES[i].rank == 1 ? SKY_NAMES[i].name : SKY_NAMES[i].abbr, x, y);
      tft.setTextDatum(TL_DATUM);
    }
    if (SKY_NAMES[i].rank == 1 && alt > 35) {
      if (nh < 4) high[nh++] = {SKY_NAMES[i].name, alt};
    }
  }
  if (nh) {
    summary += "High above you tonight: ";
    for (int i = 0; i < nh; i++) summary += String("^") + high[i].name + "^" + (i + 1 < nh ? (i + 2 == nh ? ", and " : ", ") : ". ");
  }
#else
  text8c("Star map data missing", CX, CY - 8, COL_DIMTEXT, 1);
#endif

  // Planets and Moon.
  Chart c;
  computeChart(d, false, 0, 0, c);
  String planets;
  int listY = 98;
  for (int b = MOON; b < NUM_BODIES; b++) {
    if (b == URANUS || b == NEPTUNE) continue;   // too faint to see by eye
    double ra, dec;
    eclipticToEquatorial(c.body[b].lon, 0, eps, ra, dec);
    int x, y;
    double alt;
    if (!project(ra, dec, x, y, &alt)) continue;
    if (b == MOON) drawMoonIcon(x, y, 6, moonElongation(c));
    else tft.drawBitmap(x - 8, y - 8, PLANET_GLYPHS[b], GLYPH_SIZE, GLYPH_SIZE, COL_GOLD);
    if (b != MOON && listY < 164) {
      text8(BODY_NAMES[b], 246, listY, COL_GOLD, 1);
      listY += 11;
      planets += String(planets.length() ? ", ^" : "^") + BODY_NAMES[b] + "^";
    }
  }
  if (planets.length()) summary += "Look for " + planets + " among the stars. ";
  else summary += "No bright planets are up tonight. ";
  int ph = ((int)((moonElongation(c) + 22.5) / 45.0)) % 8;
  static const char *const PH[8] = {"new", "a waxing crescent", "at first quarter", "waxing gibbous",
                                    "full", "waning gibbous", "at last quarter", "a waning crescent"};
  summary += String("The Moon is ") + PH[ph] + ".";

  // Side panel.
  char buf[24];
  text8("TONIGHT", 246, 8, COL_GOLD, 1);
  snprintf(buf, sizeof(buf), "%02d:%02d", hh, mi);
  text8(buf, 246, 28, COL_TEXT, 2);
  snprintf(buf, sizeof(buf), "%.1f%c %.1f%c", fabsf(lat), lat >= 0 ? 'N' : 'S', fabsf(lon), lon >= 0 ? 'E' : 'W');
  text8(buf, 244, 50, COL_DIMTEXT, 1);
  drawMoonIcon(258, 76, 10, moonElongation(c));
  text8(String((int)lround(moonIllumination(c) * 100)) + "%", 274, 72, COL_TEXT, 1);
  if (listY == 98) text8("No planets", 246, 98, COL_DIMTEXT, 1);
  button8(242, 168, 76, 22, names ? "NO NAMES" : "NAMES");
  button8(242, 192, 76, 22, "READ", false, COL_GOLD);
  button8(242, 216, 76, 22, "BACK", false, COL_DIMVIO);
}

void showSky() {
  bool names = true;
  int y, mo, d, hh, mi;
  String summary;
  float la, lo;
  if (skyLocation(la, lo) && profile.homeZone < 0 && tzLonMismatch(profile.homeTz, lo)) {
    char buf[96];
    snprintf(buf, sizeof(buf), "longitude %.1f with UTC offset %s%.1f", lo, profile.homeTz >= 0 ? "+" : "",
             profile.homeTz);
    oracleScreen();
    setMood(MOOD_SURPRISED);
    speak(String("Wait. I have your home as ^") + buf + "^. Those do not match, so my sky may be upside "
          "down in time. In the Americas both should be negative, like -87.6 and -6. Fix it in SETUP, "
          "EDIT BIRTH DATA.");
    setMood(MOOD_NORMAL);
  }
  drawSky(names, y, mo, d, hh, mi, summary);
  flushTouch();
  while (true) {
    int x, ty;
    if (!pollTap(x, ty)) { delay(5); continue; }
    if (x < 240) continue;
    if (ty >= 214) return;
    if (ty >= 190) {
      oracleScreen();
      setMood(MOOD_MYSTIC);
      speak(summary);
      setMood(MOOD_NORMAL);
    } else if (ty >= 166) {
      names = !names;
    } else continue;
    drawSky(names, y, mo, d, hh, mi, summary);
    flushTouch();
  }
}
