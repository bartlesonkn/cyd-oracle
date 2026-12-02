// Interpretation text: chart breakdown and the daily reading.
#pragma once
#include <Arduino.h>
#include "astro.h"

// Equal houses from the Ascendant. Returns 1..12, or 0 without angles.
int houseOf(const Chart &c, double lon);

String bigThree(const Chart &natal);
String chartBreakdown(const Chart &natal);
String planetBlurb(const Chart &natal, int body);   // one planet (chart tap)
String angleBlurb(const Chart &natal, bool asc);
String dailyReading(const Chart &natal, const Chart &now);
String moonToday(const Chart &now);

// Deterministic per-day random number generator (same answer all day).
uint32_t dailySeed();
