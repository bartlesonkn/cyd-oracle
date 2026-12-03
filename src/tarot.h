#pragma once
#include "astro.h"
// Daily tarot draw: full-screen card back, tap to flip, tap for the reading.
void tarotDraw(const Chart &natal, const Chart &now);
// TAROT menu: daily card or the 78-card catalog with descriptions.
void tarotMenu(const Chart &natal, const Chart &now);
