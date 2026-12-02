#include "astro.h"
#include <math.h>

const char *const BODY_NAMES[NUM_BODIES] = {
  "Sun", "Moon", "Mercury", "Venus", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune"
};
const char *const SIGN_NAMES[12] = {
  "Aries", "Taurus", "Gemini", "Cancer", "Leo", "Virgo",
  "Libra", "Scorpio", "Sagittarius", "Capricorn", "Aquarius", "Pisces"
};

static const double DEG = M_PI / 180.0;
static inline double sind(double x) { return sin(x * DEG); }
static inline double cosd(double x) { return cos(x * DEG); }
static inline double atan2d(double y, double x) { return atan2(y, x) / DEG; }

double norm360(double x) {
  x = fmod(x, 360.0);
  return x < 0 ? x + 360.0 : x;
}

double angDiff(double a, double b) {
  double d = fabs(norm360(a - b));
  return d > 180.0 ? 360.0 - d : d;
}

int signOf(double lon) { return ((int)(norm360(lon) / 30.0)) % 12; }
double degInSign(double lon) { return fmod(norm360(lon), 30.0); }

double astroDayNumber(int y, int m, int D, double ut) {
  long d = 367L * y - (7L * (y + (m + 9) / 12)) / 4 + (275L * m) / 9 + D - 730530L;
  return d + ut / 24.0;
}

struct Elements { double N, i, w, a, e, M; };

static Elements elementsFor(int b, double d) {
  switch (b) {
    case SUN:     return {0, 0, 282.9404 + 4.70935e-5 * d, 1.0, 0.016709 - 1.151e-9 * d, 356.0470 + 0.9856002585 * d};
    case MOON:    return {125.1228 - 0.0529538083 * d, 5.1454, 318.0634 + 0.1643573223 * d, 60.2666, 0.054900, 115.3654 + 13.0649929509 * d};
    case MERCURY: return {48.3313 + 3.24587e-5 * d, 7.0047 + 5.00e-8 * d, 29.1241 + 1.01444e-5 * d, 0.387098, 0.205635 + 5.59e-10 * d, 168.6562 + 4.0923344368 * d};
    case VENUS:   return {76.6799 + 2.46590e-5 * d, 3.3946 + 2.75e-8 * d, 54.8910 + 1.38374e-5 * d, 0.723330, 0.006773 - 1.302e-9 * d, 48.0052 + 1.6021302244 * d};
    case MARS:    return {49.5574 + 2.11081e-5 * d, 1.8497 - 1.78e-8 * d, 286.5016 + 2.92961e-5 * d, 1.523688, 0.093405 + 2.516e-9 * d, 18.6021 + 0.5240207766 * d};
    case JUPITER: return {100.4542 + 2.76854e-5 * d, 1.3030 - 1.557e-7 * d, 273.8777 + 1.64505e-5 * d, 5.20256, 0.048498 + 4.469e-9 * d, 19.8950 + 0.0830853001 * d};
    case SATURN:  return {113.6634 + 2.38980e-5 * d, 2.4886 - 1.081e-7 * d, 339.3939 + 2.97661e-5 * d, 9.55475, 0.055546 - 9.499e-9 * d, 316.9670 + 0.0334442282 * d};
    case URANUS:  return {74.0005 + 1.3978e-5 * d, 0.7733 + 1.9e-8 * d, 96.6612 + 3.0565e-5 * d, 19.18171 - 1.55e-8 * d, 0.047318 + 7.45e-9 * d, 142.5905 + 0.011725806 * d};
    default:      return {131.7806 + 3.0173e-5 * d, 1.7700 - 2.55e-7 * d, 272.8461 - 6.027e-6 * d, 30.05826 + 3.313e-8 * d, 0.008606 + 2.15e-9 * d, 260.2471 + 0.005995147 * d};
  }
}

// Solve Kepler's equation and return heliocentric (geocentric for Sun/Moon)
// ecliptic rectangular coordinates.
static void orbitXYZ(const Elements &el, double &x, double &y, double &z) {
  double M = norm360(el.M);
  double E = M + (el.e / DEG) * sind(M) * (1.0 + el.e * cosd(M));
  for (int k = 0; k < 10; k++) {
    double dE = (E - (el.e / DEG) * sind(E) - M) / (1.0 - el.e * cosd(E));
    E -= dE;
    if (fabs(dE) < 1e-6) break;
  }
  double xv = el.a * (cosd(E) - el.e);
  double yv = el.a * sqrt(1.0 - el.e * el.e) * sind(E);
  double v = atan2d(yv, xv);
  double r = sqrt(xv * xv + yv * yv);
  double vw = v + el.w;
  x = r * (cosd(el.N) * cosd(vw) - sind(el.N) * sind(vw) * cosd(el.i));
  y = r * (sind(el.N) * cosd(vw) + cosd(el.N) * sind(vw) * cosd(el.i));
  z = r * sind(vw) * sind(el.i);
}

static void longitudes(double d, double lonOut[NUM_BODIES]) {
  Elements sun = elementsFor(SUN, d);
  double xs, ys, zs;
  orbitXYZ(sun, xs, ys, zs);
  lonOut[SUN] = norm360(atan2d(ys, xs));

  // Moon with the main perturbation terms.
  Elements moon = elementsFor(MOON, d);
  double x, y, z;
  orbitXYZ(moon, x, y, z);
  double lonM = atan2d(y, x);
  double Ms = sun.M, Mm = moon.M;
  double Ls = sun.M + sun.w;
  double Lm = moon.M + moon.w + moon.N;
  double D = Lm - Ls, F = Lm - moon.N;
  lonM += -1.274 * sind(Mm - 2 * D) + 0.658 * sind(2 * D) - 0.186 * sind(Ms)
          - 0.059 * sind(2 * Mm - 2 * D) - 0.057 * sind(Mm - 2 * D + Ms)
          + 0.053 * sind(Mm + 2 * D) + 0.046 * sind(2 * D - Ms)
          + 0.041 * sind(Mm - Ms) - 0.035 * sind(D) - 0.031 * sind(Mm + Ms)
          - 0.015 * sind(2 * F - 2 * D) + 0.011 * sind(Mm - 4 * D);
  lonOut[MOON] = norm360(lonM);

  double Mj = elementsFor(JUPITER, d).M;
  double Msat = elementsFor(SATURN, d).M;
  double Mu = elementsFor(URANUS, d).M;

  for (int b = MERCURY; b < NUM_BODIES; b++) {
    Elements el = elementsFor(b, d);
    orbitXYZ(el, x, y, z);
    double lon = atan2d(y, x);
    double lat = atan2d(z, sqrt(x * x + y * y));
    double r = sqrt(x * x + y * y + z * z);
    if (b == JUPITER) {
      lon += -0.332 * sind(2 * Mj - 5 * Msat - 67.6) - 0.056 * sind(2 * Mj - 2 * Msat + 21)
             + 0.042 * sind(3 * Mj - 5 * Msat + 21) - 0.036 * sind(Mj - 2 * Msat)
             + 0.022 * cosd(Mj - Msat) + 0.023 * sind(2 * Mj - 3 * Msat + 52)
             - 0.016 * sind(Mj - 5 * Msat - 69);
    } else if (b == SATURN) {
      lon += 0.812 * sind(2 * Mj - 5 * Msat - 67.6) - 0.229 * cosd(2 * Mj - 4 * Msat - 2)
             + 0.119 * sind(Mj - 2 * Msat - 3) + 0.046 * sind(2 * Mj - 6 * Msat - 69)
             + 0.014 * sind(Mj - 3 * Msat + 32);
    } else if (b == URANUS) {
      lon += 0.040 * sind(Msat - 2 * Mu + 6) + 0.035 * sind(Msat - 3 * Mu + 33)
             - 0.015 * sind(Mj - Mu + 20);
    }
    // Heliocentric -> geocentric by adding the Sun's geocentric position.
    double xh = r * cosd(lon) * cosd(lat);
    double yh = r * sind(lon) * cosd(lat);
    lonOut[b] = norm360(atan2d(yh + ys, xh + xs));
  }
}

void computeChart(double d, bool withAngles, double latDeg, double lonDeg, Chart &out) {
  double now[NUM_BODIES], later[NUM_BODIES];
  longitudes(d, now);
  longitudes(d + 0.5, later);
  for (int b = 0; b < NUM_BODIES; b++) {
    out.body[b].lon = now[b];
    double motion = later[b] - now[b];
    if (motion > 180) motion -= 360;
    if (motion < -180) motion += 360;
    out.body[b].retro = motion < 0;
  }

  out.hasAngles = withAngles;
  out.asc = out.mc = 0;
  if (withAngles) {
    Elements sun = elementsFor(SUN, d);
    double ut = (d - floor(d)) * 24.0;
    double gmst0 = sun.M + sun.w + 180.0;          // degrees at 0h UT
    double lst = norm360(gmst0 + ut * 15.0 + lonDeg);  // local sidereal time (= RAMC)
    double ecl = 23.4393 - 3.563e-7 * d;
    // Clamp latitude so polar births do not blow up tan().
    if (latDeg > 66.0) latDeg = 66.0;
    if (latDeg < -66.0) latDeg = -66.0;
    out.mc = norm360(atan2d(sind(lst), cosd(lst) * cosd(ecl)));
    out.asc = norm360(atan2d(cosd(lst),
                             -(sind(lst) * cosd(ecl) + tan(latDeg * DEG) * sind(ecl))));
  }
}

double obliquityDeg(double d) { return 23.4393 - 3.563e-7 * d; }

double localSiderealDeg(double d, double lonDeg) {
  Elements sun = elementsFor(SUN, d);
  double ut = (d - floor(d)) * 24.0;
  return norm360(sun.M + sun.w + 180.0 + ut * 15.0 + lonDeg);
}

void eclipticToEquatorial(double lon, double lat, double eps, double &ra, double &dec) {
  double x = cosd(lon) * cosd(lat);
  double y = sind(lon) * cosd(lat) * cosd(eps) - sind(lat) * sind(eps);
  double z = sind(lon) * cosd(lat) * sind(eps) + sind(lat) * cosd(eps);
  ra = norm360(atan2d(y, x));
  dec = atan2d(z, sqrt(x * x + y * y));
}

void equatorialToHorizon(double ra, double dec, double lst, double lat, double &alt, double &az) {
  double ha = lst - ra;
  double x = cosd(ha) * cosd(dec), y = sind(ha) * cosd(dec), z = sind(dec);
  double xh = x * sind(lat) - z * cosd(lat);
  double zh = x * cosd(lat) + z * sind(lat);
  az = norm360(atan2d(y, xh) + 180.0);   // 0 = north, 90 = east
  alt = atan2d(zh, sqrt(xh * xh + y * y));
}

double moonElongation(const Chart &c) { return norm360(c.body[MOON].lon - c.body[SUN].lon); }

double moonIllumination(const Chart &c) { return (1.0 - cosd(moonElongation(c))) / 2.0; }
