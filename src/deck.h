#pragma once
// The full 78-card Rider-Waite-Smith deck: 22 Major Arcana (0-21) then the
// four suits of 14 (Ace..King): Wands 22-35, Cups 36-49, Swords 50-63,
// Pentacles 64-77.
#include <Arduino.h>

#define DECK_SIZE 78

struct Card {
  const char *name;
  const char *keywords;
  const char *scene;      // what is pictured on the card
  const char *upright;
  const char *reversed;
};

extern const Card DECK[DECK_SIZE];
extern const char *const SUIT_NAMES[5];   // "Major Arcana", "Wands", ...

int cardSuit(int idx);        // 0 = major, 1..4 = suits
String cardNumeral(int idx);  // "XIV", "Ace", "7", "Queen"
