#pragma once
#include "astro.h"
// Full-screen portrait of tonight's Moon phase.
void showMoon(const Chart &now);
// Draw a small Moon phase icon (used on the sky map).
void drawMoonIcon(int cx, int cy, int r, double elongation);
