// Turns on-screen text into the keys of recorded clips. Shared by the firmware and by
// tools/voice/lines.cpp, which lists every line to record, so the two always agree.
#pragma once
#include <Arduino.h>
#include <vector>

// One sentence of a speech. Positions count the characters that show on screen, leaving
// out spaces and markup, so they survive line wrapping.
struct Sentence {
  uint16_t from, to;   // offsets into the text
  uint16_t at, len;    // position and length in visible characters
};

void splitSentences(const String &text, std::vector<Sentence> &out);
// The parts between commas, for sentences that are recorded in pieces.
void splitParts(const String &sentence, std::vector<String> &out);

// The words alone, in lower case: "^Sun in Aries^ 12 deg, 5th house." is "sun in aries 5th house".
// Degrees are shown but not spoken. A row of stars counts them: "love 3 stars".
String speechKey(const String &text);
uint32_t speechHash(const String &key);

inline bool speechVisible(char c) { return c != ' ' && c != '^' && c != '|' && c != '\n' && c != '\0'; }
