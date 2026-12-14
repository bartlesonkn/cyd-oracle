#include "chartview.h"
#include "hw.h"
#include "oracle.h"
#include "texts.h"
#include "glyphs.h"
#include <math.h>

static const int CX = 120, CY = 120;
static const int R_OUT = 117, R_SIGN = 97, R_PLANET = 78, R_TRANSIT = 60, R_ASP = 50;
static const uint16_t ELEMENT_COL[4] = {0xFA60, 0x5FE8, 0xFFE0, 0x3D9F};  // fire earth air water
static const uint16_t COL_TRANSIT = 0x07FF;

static double ascRef;   // longitude drawn at 9 o'clock

static void polar(double lon, double r, int &x, int &y) {
  double th = (180.0 + (lon - ascRef)) * M_PI / 180.0;
  x = CX + (int)lround(r * cos(th));
  y = CY - (int)lround(r * sin(th));
}

static void glyph(const uint8_t *bmp, int cx, int cy, uint16_t col) {
  tft.drawBitmap(cx - GLYPH_SIZE / 2, cy - GLYPH_SIZE / 2, bmp, GLYPH_SIZE, GLYPH_SIZE, col);
}

// Spread glyph positions so they do not overlap. pos[] in longitudes.
static void spread(const double *lon, double *pos, int n, double minSep) {
  int idx[16];
  for (int i = 0; i < n; i++) { idx[i] = i; pos[i] = lon[i]; }
  for (int i = 0; i < n; i++)
    for (int j = i + 1; j < n; j++)
      if (norm360(lon[idx[j]] - ascRef) < norm360(lon[idx[i]] - ascRef)) { int t = idx[i]; idx[i] = idx[j]; idx[j] = t; }
  for (int iter = 0; iter < 30; iter++) {
    bool moved = false;
    for (int k = 0; k < n; k++) {
      int a = idx[k], b = idx[(k + 1) % n];
      if (n < 2) break;
      double gap = norm360(pos[b] - pos[a]);
      if (gap < minSep) {
        double push = (minSep - gap) / 2 + 0.1;
        pos[a] = norm360(pos[a] - push);
        pos[b] = norm360(pos[b] + push);
        moved = true;
      }
    }
    if (!moved) break;
  }
}

static const int ASPECT_ANG[4] = {60, 90, 120, 180};
static const uint16_t ASPECT_COL[4] = {0x3666, 0xF8A0, 0x341F, 0xF800};

static void aspectLines(const double *a, int na, const double *b, int nb, bool same) {
  for (int i = 0; i < na; i++)
    for (int j = same ? i + 1 : 0; j < nb; j++) {
      double sep = angDiff(a[i], b[j]);
      for (int k = 0; k < 4; k++) {
        double orb = same ? 6 : 3;
        if (fabs(sep - ASPECT_ANG[k]) <= orb) {
          int x1, y1, x2, y2;
          polar(a[i], R_ASP, x1, y1);
          polar(b[j], R_ASP, x2, y2);
          tft.drawLine(x1, y1, x2, y2, ASPECT_COL[k]);
        }
      }
    }
}

static void drawWheel(const Chart &n, const Chart &now, bool showNow) {
  tft.fillRect(0, 0, 240, 240, TFT_BLACK);
  ascRef = n.hasAngles ? n.asc : 0;

  tft.drawCircle(CX, CY, R_OUT, COL_VIOLET);
  tft.drawCircle(CX, CY, R_OUT - 1, COL_DIMVIO);
  tft.drawCircle(CX, CY, R_SIGN, COL_VIOLET);
  tft.drawCircle(CX, CY, R_ASP, COL_DIMVIO);

  // Zodiac ring: dividers every 30 deg, 5-degree ticks, sign glyphs.
  for (int s = 0; s < 12; s++) {
    int x1, y1, x2, y2;
    polar(s * 30, R_SIGN, x1, y1);
    polar(s * 30, R_OUT, x2, y2);
    tft.drawLine(x1, y1, x2, y2, COL_VIOLET);
    for (int t = 5; t < 30; t += 5) {
      polar(s * 30 + t, R_SIGN, x1, y1);
      polar(s * 30 + t, R_SIGN + (t == 15 ? 5 : 3), x2, y2);
      tft.drawLine(x1, y1, x2, y2, COL_DIMVIO);
    }
    int gx, gy;
    polar(s * 30 + 15, (R_OUT + R_SIGN) / 2, gx, gy);
    glyph(SIGN_GLYPHS[s], gx, gy, ELEMENT_COL[s % 4]);
  }

  // Houses (equal) and angles.
  if (n.hasAngles) {
    for (int h = 0; h < 12; h++) {
      int x1, y1, x2, y2;
      double cusp = n.asc + h * 30;
      polar(cusp, R_ASP, x1, y1);
      polar(cusp, R_SIGN, x2, y2);
      bool axis = (h == 0 || h == 6);
      tft.drawLine(x1, y1, x2, y2, axis ? COL_GOLD : 0x2945);
      int hx, hy;
      polar(cusp + 15, R_ASP + 6, hx, hy);
      tft.setTextFont(1); tft.setTextSize(1);
      tft.setTextColor(COL_DIMTEXT, TFT_BLACK);
      tft.setTextDatum(MC_DATUM);
      tft.drawNumber(h + 1, hx, hy);
    }
    int x1, y1, x2, y2;
    polar(n.mc, R_ASP, x1, y1);
    polar(n.mc, R_SIGN, x2, y2);
    tft.drawLine(x1, y1, x2, y2, COL_GOLD);
    tft.setTextColor(COL_GOLD, TFT_BLACK);
    polar(n.asc, R_SIGN - 8, x1, y1); tft.drawString("AC", x1 + 2, y1 - 8);
    polar(n.mc, R_SIGN - 8, x1, y1);  tft.drawString("MC", x1 + 9, y1);
    tft.setTextDatum(TL_DATUM);
  }

  double nl[NUM_BODIES], pos[NUM_BODIES];
  for (int b = 0; b < NUM_BODIES; b++) nl[b] = n.body[b].lon;
  double tl[NUM_BODIES], tpos[NUM_BODIES];
  for (int b = 0; b < NUM_BODIES; b++) tl[b] = now.body[b].lon;

  if (showNow) aspectLines(tl, NUM_BODIES, nl, NUM_BODIES, false);
  else aspectLines(nl, NUM_BODIES, nl, NUM_BODIES, true);

  spread(nl, pos, NUM_BODIES, 12.5);
  for (int b = 0; b < NUM_BODIES; b++) {
    int x1, y1, x2, y2, gx, gy;
    polar(nl[b], R_SIGN, x1, y1);
    polar(nl[b], R_SIGN - 6, x2, y2);
    tft.drawLine(x1, y1, x2, y2, COL_TEXT);
    polar(pos[b], R_PLANET, gx, gy);
    glyph(PLANET_GLYPHS[b], gx, gy, b == SUN || b == MOON ? COL_GOLD : COL_TEXT);
  }
  if (showNow) {
    spread(tl, tpos, NUM_BODIES, 15);
    for (int b = 0; b < NUM_BODIES; b++) {
      int gx, gy;
      polar(tpos[b], R_TRANSIT, gx, gy);
      glyph(PLANET_GLYPHS[b], gx, gy, COL_TRANSIT);
    }
  }
}

static const int LIST_X = 242, ROW_H = 15;

static void drawList(const Chart &n, const Chart &now, bool showNow) {
  tft.fillRect(LIST_X - 2, 0, 80, 240, TFT_BLACK);
  const Chart &c = showNow ? now : n;
  int rows = NUM_BODIES + (c.hasAngles ? 2 : 0);
  for (int r = 0; r < rows; r++) {
    int y = 2 + r * ROW_H;
    double lon;
    bool retro = false;
    if (r < NUM_BODIES) {
      lon = c.body[r].lon; retro = c.body[r].retro && r >= MERCURY;
      glyph(PLANET_GLYPHS[r], LIST_X + 8, y + 7, showNow ? COL_TRANSIT : (r < 2 ? COL_GOLD : COL_TEXT));
    } else {
      lon = r == NUM_BODIES ? c.asc : c.mc;
      text8(r == NUM_BODIES ? "AC" : "MC", LIST_X + 2, y + 4, COL_GOLD, 1);
    }
    char buf[8];
    snprintf(buf, sizeof(buf), "%2d", (int)degInSign(lon));
    tft.setTextFont(1); tft.setTextSize(1);
    tft.setTextColor(COL_TEXT, TFT_BLACK);
    tft.setTextDatum(TL_DATUM);
    tft.drawString(buf, LIST_X + 19, y + 4);
    tft.drawCircle(LIST_X + 33, y + 5, 1, COL_TEXT);  // degree sign
    int sg = signOf(lon);
    glyph(SIGN_GLYPHS[sg], LIST_X + 47, y + 7, ELEMENT_COL[sg % 4]);
    if (retro) text8("R", LIST_X + 58, y + 4, 0xF800, 1);
    navStop(LIST_X - 2, y, 78, ROW_H, 0, "");
  }
  button8(LIST_X, 170, 76, 22, "READ", false, COL_GOLD);
  button8(LIST_X, 194, 76, 22, showNow ? "BIRTH" : "TODAY");
  button8(LIST_X, 218, 76, 22, "BACK", false, COL_DIMVIO);
}

void showChart(const Chart &natal, const Chart &now) {
  bool showNow = false;
  bool redraw = true;
  while (true) {
    if (redraw) {
      setLandscape();
      tft.fillScreen(TFT_BLACK);
      drawWheel(natal, now, showNow);
      drawList(natal, now, showNow);
      flushTouch();
      redraw = false;
    }
    int x, y;
    if (!pollTap(x, y)) { delay(5); continue; }
    if (x < LIST_X - 2) {
      // Tap on the wheel toggles birth / today.
      showNow = !showNow; redraw = true; continue;
    }
    if (y >= 168 && y < 193) {
      oracleScreen();
      setMood(MOOD_MYSTIC);
      speak(chartBreakdown(natal));
      setMood(MOOD_NORMAL);
      redraw = true;
    } else if (y >= 193 && y < 217) {
      showNow = !showNow; redraw = true;
    } else if (y >= 217) {
      return;
    } else {
      int r = (y - 2) / ROW_H;
      const Chart &c = showNow ? now : natal;
      int rows = NUM_BODIES + (c.hasAngles ? 2 : 0);
      if (r < 0 || r >= rows) continue;
      oracleScreen();
      String msg;
      if (showNow) {
        if (r < NUM_BODIES)
          msg = String("Today ^") + BODY_NAMES[r] + "^ travels through ^" + SIGN_NAMES[signOf(c.body[r].lon)] + "^" +
                (c.body[r].retro && r >= MERCURY ? ", moving retrograde." : ".");
        else msg = "The angles of today belong to the hour. Your birth angles matter more.";
      } else {
        msg = r < NUM_BODIES ? planetBlurb(natal, r) : angleBlurb(natal, r == NUM_BODIES);
      }
      speak(msg);
      redraw = true;
    }
  }
}
