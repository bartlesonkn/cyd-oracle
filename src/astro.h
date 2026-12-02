// Simplified ephemeris for the birth chart fortune teller.
// Planet positions use Paul Schlyter's method ("How to compute planetary
// positions"), accurate to roughly 1-2 arcminutes for 1900-2100, which is
// far more precision than a 16px glyph on a 2.8" screen needs.
#pragma once
#include <stdint.h>

enum Body {
  SUN = 0, MOON, MERCURY, VENUS, MARS, JUPITER, SATURN, URANUS, NEPTUNE,
  NUM_BODIES
};

struct ChartPoint {
  double lon;      // ecliptic longitude, degrees 0..360 (tropical, equinox of date)
  bool retro;      // apparent retrograde motion
};

struct Chart {
  ChartPoint body[NUM_BODIES];
  bool hasAngles;  // true when birth time + place are known
  double asc;      // Ascendant longitude (valid if hasAngles)
  double mc;       // Midheaven longitude (valid if hasAngles)
};

// Days since 2000 Jan 0.0 UT (Schlyter's "d"). utHours may be negative or >24.
double astroDayNumber(int year, int month, int day, double utHours);

// Compute positions for a moment given as a day number.
// latDeg/lonDeg (east positive) are used only when withAngles is true.
void computeChart(double d, bool withAngles, double latDeg, double lonDeg, Chart &out);

// Coordinate helpers (degrees)
double obliquityDeg(double d);
double localSiderealDeg(double d, double lonDeg);
void eclipticToEquatorial(double lon, double lat, double eps, double &ra, double &dec);
void equatorialToHorizon(double ra, double dec, double lstDeg, double latDeg, double &alt, double &az);
// Moon phase: elongation 0 = new, 180 = full. Illuminated fraction 0..1.
double moonElongation(const Chart &c);   // 0..360, waxing < 180
double moonIllumination(const Chart &c);

double norm360(double x);
// Smallest angular separation 0..180.
double angDiff(double a, double b);

int signOf(double lon);            // 0 = Aries ... 11 = Pisces
double degInSign(double lon);      // 0..30

extern const char *const BODY_NAMES[NUM_BODIES];
extern const char *const SIGN_NAMES[12];
