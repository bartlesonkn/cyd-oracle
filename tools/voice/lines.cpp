// Lists every sentence the Oracle can say, by calling the firmware's own text functions with
// every combination of planets, signs, cards and dates. Built and run by make_pack.py.
//   input:  one speech per line (the fixed ones, collected from the source), then "@names" and names
//   output: key <tab> sentence, once per key
// Afterwards it writes readings for thousands of random people and days and reports on stderr
// any sentence that has no line, so a text change can't quietly leave him speechless.
#include "../../src/tarot.cpp"
#include "../../src/moon.cpp"
#include "../../src/speech.h"
#include "../../src/texts.h"
#include "../../src/sky_data.h"
#include <iostream>
#include <map>
#include <set>

// What tarot.cpp and moon.cpp need from the rest of the firmware.
std::map<std::string, std::string> simPrefs;
SerialClass Serial;
static time_t now_ = 0;
uint32_t millis() { return 0; }
void delay(uint32_t) {}
long random(long hi) { return rand() % hi; }
long random(long lo, long hi) { return lo + rand() % (hi - lo); }
void randomSeed(unsigned long) {}
time_t sim_time(time_t *) { return now_; }
int sim_settimeofday(const struct timeval *, const void *) { return 0; }

static std::map<std::string, std::string> found;

// Sentences recorded in pieces, because whole there would be too many of them.
static bool inPieces(const std::string &key) {
  static const char *const STARTS[] = {"your sun is in ", "fire ", "lucky ", "the moon is ", "look for ",
    "sunday ", "monday ", "tuesday ", "wednesday ", "thursday ", "friday ", "saturday "};
  for (const char *s : STARTS)
    if (key.rfind(s, 0) == 0 && (key.find("percent") != std::string::npos || std::string(s) != "the moon is ")) return true;
  return key.find(" house") != std::string::npos && key.find(" in ") != std::string::npos;   // "Sun in Aries, 5th house"
}

static void add(const String &t) {
  String key = speechKey(t);
  std::string clean;
  for (char c : t.s) if (c != '^' && c != '|') clean += c == '\n' ? ' ' : c;
  String text(clean);
  text.trim();
  if (key.length()) found.emplace(key.s, text.s);
}

static bool known(const String &t) { return !speechKey(t).length() || found.count(speechKey(t).s); }

static void emit(const String &text) {
  std::vector<Sentence> sentences;
  splitSentences(text, sentences);
  for (auto &x : sentences) {
    String s = text.substring(x.from, x.to);
    if (!inPieces(speechKey(s).s)) { add(s); continue; }
    std::vector<String> parts;
    splitParts(s, parts);
    for (size_t i = 0; i < parts.size(); i++) add(parts[i] + (i + 1 < parts.size() ? "," : ""));
  }
}

static int missing = 0;
static void check(const String &text) {
  std::vector<Sentence> sentences;
  splitSentences(text, sentences);
  for (auto &x : sentences) {
    String s = text.substring(x.from, x.to);
    if (known(s)) continue;
    std::vector<String> parts;
    splitParts(s, parts);
    for (auto &p : parts) if (!known(p) && missing++ < 20) std::cerr << "no line for: " << p.s << "\n";
  }
}

static Chart blank() {
  Chart c = {};
  c.hasAngles = false;
  return c;
}

static void everyReading(void (*out)(const String &), int people) {
  for (int i = 0; i < people; i++) {
    profile.valid = true;
    profile.year = 1930 + rand() % 95; profile.month = 1 + rand() % 12; profile.day = 1 + rand() % 28;
    profile.timeKnown = rand() % 4 != 0; profile.hour = rand() % 24; profile.minute = rand() % 60;
    profile.placeKnown = rand() % 4 != 0;
    profile.lat = -60 + rand() % 120; profile.lon = -180 + rand() % 360;
    now_ = 1767225600 + (time_t)(rand() % (365 * 20)) * 86400 + rand() % 86400;
    Chart natal, now;
    natalChart(natal);
    transitChart(now);
    out(chartBreakdown(natal));
    out(dailyReading(natal, now));
    out(dailyCardText(rand() % DECK_SIZE, rand() % 2, natal, now));
    out(moonText(rand() % 8, rand() % 101, rand() % 12));
    out(bigThree(natal));
  }
}

int main() {
  std::string line;
  bool names = false;
  static const char *const WITH_NAME[] = {"Welcome back, ", "Ah, ", "I see you, ", "Ask, ", "Thank you, ", "Listen, ", "Hello, "};
  auto addName = [&](const std::string &n) {
    for (const char *w : WITH_NAME) add(String(w) + n + ".");
    add(String("Forget ") + n + " forever?");
  };
  addName("seeker");
  while (std::getline(std::cin, line)) {
    if (line == "@names") names = true;
    else if (names) addName(line);
    else emit(line);
  }
  emit("Choose.");

  Chart c = blank();
  // One planet at a time: every sign, house and direction.
  for (int b = 0; b < NUM_BODIES; b++)
    for (int s = 0; s < 12; s++)
      for (int h = 12; h >= 0; h--)
        for (int r = 0; r < 2; r++) {
          c.body[b] = {s * 30 + 5.0, r == 1};
          c.hasAngles = h > 0;
          c.asc = norm360(s * 30 + 5.0 - (h - 1) * 30 - 1);
          emit(planetBlurb(c, b));
          emit(String("Today ^") + BODY_NAMES[b] + "^ travels through ^" + SIGN_NAMES[s] + "^" +
               (r && b >= MERCURY ? ", moving retrograde." : "."));
        }
  emit("The angles of today belong to the hour. Your birth angles matter more.");
  c = blank();
  emit(angleBlurb(c, true));
  c.hasAngles = true;
  for (int s = 0; s < 12; s++) {
    c.asc = c.mc = s * 30 + 5; c.body[SUN].lon = c.body[MOON].lon = s * 30 + 5;
    emit(bigThree(c));
    Chart noAngles = c;
    noAngles.hasAngles = false;
    emit(bigThree(noAngles));
    emit(angleBlurb(c, true));
    emit(angleBlurb(c, false));
    for (int k = 0; k < DECK_SIZE; k++) for (int r = 0; r < 2; r++) emit(dailyCardText(k, r, c, c));
    for (int p = 0; p <= 100; p++) emit(moonText(p % 8, p, s));
  }
  for (int k = 0; k < DECK_SIZE; k++) {
    emit(cardDescription(k));
    emit(String(DECK[k].name) + ": " + DECK[k].keywords);
  }
  // Aspects and the rest of the chart: enough random people and days to meet every one.
  everyReading([](const String &t) { emit(t); }, 60000);
  // Numbers and names that random days may not reach.
  static const char *const COLOURS[] = {"crimson", "emerald", "gold", "silver", "amber", "navy",
                                        "rose", "violet", "turquoise", "indigo", "copper", "sea green"};
  for (int i = 1; i <= 99; i++) emit(String("Lucky ") + i + ", " + COLOURS[i % 12]);
  static const char *const MONTHS[12] = {"January", "February", "March", "April", "May", "June", "July",
                                         "August", "September", "October", "November", "December"};
  for (int m = 0; m < 12; m++)
    for (int d = 1; d <= (m == 1 ? 29 : m == 3 || m == 5 || m == 8 || m == 10 ? 30 : 31); d++)
      add(String(MONTHS[m]) + " " + d + ".");
  static const char *const AREAS[] = {"Love", "Work", "Energy"};
  static const char *const ELEMENTS[] = {"Fire", "Earth", "Air", "Water"};
  for (const char *a : AREAS) for (int i = 1; i <= 5; i++) add(String(a) + " " + String("*****").substring(0, i));
  for (int e = 0; e < 4; e++) for (int i = 0; i <= 13; i++) add(String(ELEMENTS[e]) + " " + i + (e < 3 ? "," : "."));
  // Tonight's sky.
  emit("High above you tonight:");
  for (const SkyName &n : SKY_NAMES) if (n.rank == 1) { add(String(n.name) + ","); add(String("and ") + n.name + "."); }
  for (int b : {MERCURY, VENUS, MARS, JUPITER, SATURN}) {
    String p = BODY_NAMES[b];
    add("Look for " + p + ",");
    add(p + ",");
    add(p + " among the stars.");
    add("Look for " + p + " among the stars.");
  }
  emit("No bright planets are up tonight.");
  for (const char *p : {"new", "a waxing crescent", "at first quarter", "waxing gibbous", "full", "waning gibbous",
                        "at last quarter", "a waning crescent"}) emit(String("The Moon is ") + p + ".");

  for (auto &f : found) std::cout << f.first << "\t" << f.second << "\n";
  srand(4242);
  everyReading([](const String &t) { check(t); }, 20000);
  if (missing) { std::cerr << missing << " sentences without a line\n"; return 1; }
}
