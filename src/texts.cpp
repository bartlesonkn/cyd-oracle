#include "texts.h"
#include "store.h"

// ---------------------------------------------------------------- tables ---
static const char *const SIGN_ADJ[12] = {
  "bold and pioneering", "steady and sensual", "curious and quick",
  "tender and protective", "radiant and proud", "precise and helpful",
  "graceful and fair", "intense and magnetic", "free and adventurous",
  "ambitious and patient", "inventive and independent", "dreamy and compassionate"
};

static const char *const SIGN_ELEMENT[12] = {
  "fire", "earth", "air", "water", "fire", "earth", "air", "water", "fire", "earth", "air", "water"
};
static const char *const SIGN_MODE[12] = {
  "cardinal", "fixed", "mutable", "cardinal", "fixed", "mutable",
  "cardinal", "fixed", "mutable", "cardinal", "fixed", "mutable"
};
// Traditional + modern rulers (index into BODY_NAMES).
static const int SIGN_RULER[12] = {MARS, VENUS, MERCURY, MOON, SUN, MERCURY,
                                   VENUS, MARS, JUPITER, SATURN, URANUS, NEPTUNE};

static const char *const SUN_TEXT[12] = {
  "You are a spark that starts fires. You lead, you dare, and you would rather act than wait.",
  "You build things that last. Comfort, beauty and loyalty matter to you, and nobody can rush you.",
  "Your mind never sleeps. You collect ideas, people and stories, and you need variety like air.",
  "You feel everything. Home and family are your shell, and you protect the ones you love fiercely.",
  "You were born to shine. Generous and warm, you light up a room and you love to be seen.",
  "You notice what others miss. You find joy in being useful and in making things just right.",
  "You seek harmony and beauty. Partnership and fairness guide you, and you charm with ease.",
  "You go deep or not at all. Secrets, passion and transformation are your natural territory.",
  "You chase horizons. Truth, travel and big ideas call you, and your optimism is contagious.",
  "You climb mountains, slowly and surely. You value mastery, respect and results over talk.",
  "You march to your own beat. Original and humane, you dream about the future of everyone.",
  "You swim between worlds. Intuitive and kind, you sense what cannot be said out loud."
};

static const char *const MOON_TEXT[12] = {
  "Your feelings flare fast and fade fast. You need freedom and action to feel safe.",
  "You crave calm, good food and steady love. Stability soothes your heart.",
  "You process feelings by talking them out. A busy mind is a happy mind for you.",
  "Your emotions run deep and tidal. You need a nest and people to care for.",
  "You need to feel appreciated. Warmth, play and a little applause fill your cup.",
  "You calm down by fixing and organizing. Small rituals keep your heart steady.",
  "You need peace and partnership. Conflict unsettles you more than you show.",
  "Your feelings are private and powerful. Trust is earned slowly, then held forever.",
  "You need room to roam. Laughter and adventure lift your spirits.",
  "You keep your feelings under control. Achievement and structure make you feel secure.",
  "You need space to be yourself. Friends and causes matter as much as romance.",
  "You absorb the moods around you. Music, art and quiet time restore you."
};

static const char *const RISING_TEXT[12] = {
  "People see you as direct, energetic and ready for anything.",
  "People see you as calm, grounded and quietly attractive.",
  "People see you as witty, chatty and youthful.",
  "People see you as gentle, caring and approachable.",
  "People see you as confident and dramatic, with a royal presence.",
  "People see you as neat, modest and sharp eyed.",
  "People see you as charming, polite and easy to like.",
  "People see you as mysterious and intense, with a piercing gaze.",
  "People see you as cheerful, frank and adventurous.",
  "People see you as serious, capable and composed.",
  "People see you as unusual, friendly and a little aloof.",
  "People see you as soft, dreamy and hard to pin down."
};

static const char *const PLANET_FUNC[NUM_BODIES] = {
  "Your core self", "Your heart", "Your mind", "Your love style",
  "Your drive", "Your luck", "Your discipline", "Your rebel side", "Your dreaming"
};

static const char *const HOUSE_AREA[12] = {
  "self and appearance", "money and possessions", "communication and siblings",
  "home and roots", "romance, fun and creativity", "work and health",
  "partnership and marriage", "intimacy and shared resources", "travel and philosophy",
  "career and public life", "friends and hopes", "secrets and the soul"
};

static const char *const ELEMENT_TEXT[4] = {
  "Fire leads your chart: you run on passion, courage and enthusiasm.",
  "Earth leads your chart: you are practical, patient and real.",
  "Air leads your chart: you live through ideas, words and connection.",
  "Water leads your chart: you are guided by feeling and intuition."
};
static const char *const MODE_TEXT[3] = {
  "Cardinal energy is strong: you are a starter who loves new beginnings.",
  "Fixed energy is strong: you are loyal, determined and hard to move.",
  "Mutable energy is strong: you adapt, flex and learn quickly."
};

struct AspectDef { const char *name; float angle; float orbNatal; float orbTransit; int nature; };
// nature: 0 blend, 1 easy, -1 hard
static const AspectDef ASPECTS[5] = {
  {"conjunct", 0, 8, 3, 0},
  {"sextile", 60, 5, 2, 1},
  {"square", 90, 7, 3, -1},
  {"trine", 120, 7, 3, 1},
  {"opposite", 180, 8, 3, -1},
};

static const char *const NATAL_ASPECT_TEXT[5] = {
  "fuse into one powerful force",
  "support each other with easy talent",
  "rub against each other, creating drive through friction",
  "flow together in natural harmony",
  "pull in opposite directions, asking you for balance"
};

// Short keyword per body, used when building aspect sentences.
static const char *const BODY_KEY[NUM_BODIES] = {
  "identity", "feelings", "thinking", "love", "action", "fortune", "duty", "freedom", "imagination"
};

static const char *const TRANSIT_EASY[NUM_BODIES] = {
  "You feel recognized and your confidence is easy to find.",
  "Your mood is light and people warm to you quickly.",
  "Words come easily. A good day to write, ask or negotiate.",
  "Love and pleasure are within reach. Treat yourself and others kindly.",
  "Energy is high and well aimed. Start the thing you keep postponing.",
  "Luck opens a door. Say yes to an invitation or a new idea.",
  "Hard work pays off. Structure today builds something lasting.",
  "A pleasant surprise or a sudden insight frees you from a rut.",
  "Inspiration flows. Trust your hunches and make something beautiful."
};
static const char *const TRANSIT_HARD[NUM_BODIES] = {
  "Your ego may bump into someone else's. Shine without needing to win.",
  "Feelings run high. Notice the mood before you act on it.",
  "Messages may tangle. Double check the details and listen twice.",
  "Desire and reality disagree. Do not spend or promise too much.",
  "Tempers are short. Channel the heat into exercise, not arguments.",
  "Too much of a good thing. Watch overconfidence and overindulgence.",
  "A test of patience. Slow down, the obstacle is also the lesson.",
  "Expect the unexpected. Stay flexible when plans change suddenly.",
  "Fog over the facts. Do not sign or decide anything you cannot see clearly."
};
static const char *const TRANSIT_CONJ[NUM_BODIES] = {
  "A fresh start for you. Set an intention, the spotlight is yours.",
  "Emotions surface. Your instincts are loud today, listen to them.",
  "Your mind is busy and sharp. Ideas want to be spoken.",
  "Charm and affection gather around you. A sweet, social day.",
  "A burst of courage. Act boldly but do not pick fights.",
  "Expansion and blessings. Think bigger than usual.",
  "A serious checkpoint. Commit to what truly matters and drop the rest.",
  "Electric change. Something wants to break free in your life.",
  "Dreamy and spiritual. Meditate, create, and watch for signs."
};

static const char *const MOON_DAY[12] = {
  "the Moon in Aries makes everyone impatient and brave. Act first, think fast.",
  "the Moon in Taurus slows the world down. Savor food, music and touch.",
  "the Moon in Gemini makes the air buzz with gossip and ideas.",
  "the Moon in Cancer turns hearts homeward. Call someone you love.",
  "the Moon in Leo wants drama and fun. Be playful and generous.",
  "the Moon in Virgo favors chores, health and getting organized.",
  "the Moon in Libra seeks balance and beauty. Smooth over a quarrel.",
  "the Moon in Scorpio stirs deep feelings and hidden truths.",
  "the Moon in Sagittarius calls for adventure and big questions.",
  "the Moon in Capricorn favors serious work and long term plans.",
  "the Moon in Aquarius favors friends, causes and odd ideas.",
  "the Moon in Pisces softens everything. Rest, dream and forgive."
};

static const char *const LUCKY_COLORS[12] = {
  "crimson", "emerald", "gold", "silver", "amber", "navy",
  "rose", "violet", "turquoise", "indigo", "copper", "sea green"
};

// ----------------------------------------------------------------- helpers -
static String ordinal(int n) {
  const char *suf = (n == 1) ? "st" : (n == 2) ? "nd" : (n == 3) ? "rd" : "th";
  return String(n) + suf;
}

static String degStr(double lon) {
  return String((int)degInSign(lon)) + (char)248;  // cp437 degree sign
}

static String gold(const String &s) { return "^" + s + "^"; }

int houseOf(const Chart &c, double lon) {
  if (!c.hasAngles) return 0;
  return (int)(norm360(lon - c.asc) / 30.0) + 1;
}

uint32_t dailySeed() {
  uint32_t h = localDayIndex() * 2654435761u;
  h ^= (uint32_t)(profile.year * 372 + profile.month * 31 + profile.day) * 40503u;
  h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
  return h;
}

// ----------------------------------------------------------- the chart -----
String bigThree(const Chart &n) {
  int sun = signOf(n.body[SUN].lon), moon = signOf(n.body[MOON].lon);
  String s = "Your Sun is in " + gold(SIGN_NAMES[sun]) + ", your Moon in " + gold(SIGN_NAMES[moon]);
  if (n.hasAngles) s += ", and " + gold(SIGN_NAMES[signOf(n.asc)]) + " is rising";
  s += ".";
  return s;
}

String planetBlurb(const Chart &n, int b) {
  int sg = signOf(n.body[b].lon);
  String s = gold(String(BODY_NAMES[b]) + " in " + SIGN_NAMES[sg]) + " " + degStr(n.body[b].lon);
  int h = houseOf(n, n.body[b].lon);
  if (h) s += ", " + ordinal(h) + " house";
  if (n.body[b].retro && b >= MERCURY) s += " (R)";
  s += ". ";
  if (b == SUN) s += SUN_TEXT[sg];
  else if (b == MOON) s += MOON_TEXT[sg];
  else s += String(PLANET_FUNC[b]) + " is " + SIGN_ADJ[sg] + ".";
  if (h) s += String(" Focus: ") + HOUSE_AREA[h - 1] + ".";
  return s;
}

String angleBlurb(const Chart &n, bool asc) {
  if (!n.hasAngles) return "I need your birth time and place to see your rising sign.";
  if (asc) {
    int sg = signOf(n.asc);
    return gold(String("Ascendant in ") + SIGN_NAMES[sg]) + " " + degStr(n.asc) + ". " +
           RISING_TEXT[sg] + " Your chart ruler is " + gold(BODY_NAMES[SIGN_RULER[sg]]) + ".";
  }
  int sg = signOf(n.mc);
  return gold(String("Midheaven in ") + SIGN_NAMES[sg]) + " " + degStr(n.mc) +
         ". Your calling and reputation are " + SIGN_ADJ[sg] + ".";
}

String chartBreakdown(const Chart &n) {
  String s;
  s.reserve(4000);
  s += "Behold your birth chart. " + bigThree(n) + "|";

  s += planetBlurb(n, SUN) + "|";
  s += planetBlurb(n, MOON) + "|";
  if (!profile.timeKnown) s += "Without a birth time your Moon may be a few degrees off.|";

  if (n.hasAngles) {
    s += angleBlurb(n, true) + "|";
    s += angleBlurb(n, false) + "|";
  } else {
    s += "Your rising sign stays veiled. Give me your birth time and place to reveal it.|";
  }

  s += "Now the other planets. (R) marks a retrograde planet, energy that turns inward and matures with time.|";
  for (int b = MERCURY; b < NUM_BODIES; b++) s += planetBlurb(n, b) + "|";

  // Elements and modes (planets plus Ascendant when known).
  int elem[4] = {0}, mode[3] = {0};
  for (int b = 0; b < NUM_BODIES; b++) {
    int sg = signOf(n.body[b].lon);
    int w = (b == SUN || b == MOON) ? 2 : 1;
    elem[sg % 4] += w; mode[sg % 3] += w;
  }
  if (n.hasAngles) { elem[signOf(n.asc) % 4] += 2; mode[signOf(n.asc) % 3] += 2; }
  int be = 0, bm = 0;
  for (int i = 1; i < 4; i++) if (elem[i] > elem[be]) be = i;
  for (int i = 1; i < 3; i++) if (mode[i] > mode[bm]) bm = i;
  s += gold("Balance") + ". Fire " + String(elem[0]) + ", Earth " + String(elem[1]) +
       ", Air " + String(elem[2]) + ", Water " + String(elem[3]) + ". " + ELEMENT_TEXT[be] + "|" +
       MODE_TEXT[bm];
  int le = 0;
  for (int i = 1; i < 4; i++) if (elem[i] < elem[le]) le = i;
  if (elem[le] <= 1) s += String(" Little ") + SIGN_ELEMENT[le] + " means you may seek it in others.";
  s += "|";

  // Major aspects, tightest first.
  struct Hit { int a, b, asp; float orb; };
  Hit hits[40]; int nh = 0;
  for (int a = 0; a < NUM_BODIES; a++)
    for (int b = a + 1; b < NUM_BODIES; b++) {
      double sep = angDiff(n.body[a].lon, n.body[b].lon);
      for (int k = 0; k < 5; k++) {
        float orb = fabs(sep - ASPECTS[k].angle);
        float lim = ASPECTS[k].orbNatal - ((a >= JUPITER || b >= JUPITER) ? 2 : 0);
        if (orb <= lim && nh < 40) hits[nh++] = {a, b, k, orb};
      }
    }
  for (int i = 0; i < nh; i++)
    for (int j = i + 1; j < nh; j++)
      if (hits[j].orb < hits[i].orb) { Hit t = hits[i]; hits[i] = hits[j]; hits[j] = t; }
  // Skip slow outer-planet pairs (generational, shared by everyone your age).
  int shown = 0;
  s += gold("Aspects") + " are conversations between your planets. Here are your strongest.|";
  for (int i = 0; i < nh && shown < 6; i++) {
    if (hits[i].a >= JUPITER && hits[i].b >= JUPITER) continue;
    const Hit &x = hits[i];
    s += gold(String(BODY_NAMES[x.a]) + " " + ASPECTS[x.asp].name + " " + BODY_NAMES[x.b]);
    s += String(". Your ") + BODY_KEY[x.a] + " and " + BODY_KEY[x.b] + " " +
         NATAL_ASPECT_TEXT[x.asp] + ".|";
    shown++;
  }
  if (shown == 0) s += "Your planets keep to themselves: each works independently.|";
  s += "That is the map you were born under. The stars incline, they do not compel.";
  return s;
}

// --------------------------------------------------------- daily reading --
String moonToday(const Chart &now) {
  String m = MOON_DAY[signOf(now.body[MOON].lon)];
  m.setCharAt(0, 'T');
  return m;
}

String dailyReading(const Chart &natal, const Chart &now) {
  int y, mo, d, hh, mi, wd;
  localNow(y, mo, d, hh, mi, wd);
  static const char *const DAYS[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char *const MONTHS[12] = {"January", "February", "March", "April", "May", "June", "July",
                                         "August", "September", "October", "November", "December"};
  String s;
  s.reserve(1800);
  String who = profile.name[0] ? String(profile.name) : String("seeker");
  s += String(DAYS[wd]) + ", " + MONTHS[mo - 1] + " " + d + ". Listen, " + gold(who) + ". ";
  s += "Today " + String(MOON_DAY[signOf(now.body[MOON].lon)]) + "|";

  // Transit-to-natal aspects, scored by tightness and planet weight.
  struct Hit { int t, n, asp; float score; float orb; };
  Hit hits[60]; int nh = 0;
  static const float TWEIGHT[NUM_BODIES] = {1.0, 0.8, 0.7, 0.8, 0.9, 1.1, 1.2, 1.2, 1.1};
  int nNatal = NUM_BODIES + (natal.hasAngles ? 2 : 0);
  for (int t = 0; t < NUM_BODIES; t++)
    for (int k = 0; k < nNatal; k++) {
      double nl = k < NUM_BODIES ? natal.body[k].lon : (k == NUM_BODIES ? natal.asc : natal.mc);
      double sep = angDiff(now.body[t].lon, nl);
      for (int a = 0; a < 5; a++) {
        float lim = ASPECTS[a].orbTransit + (t == MOON ? 2 : 0);
        float orb = fabs(sep - ASPECTS[a].angle);
        if (orb <= lim && nh < 60) {
          float natalW = (k == SUN || k == MOON || k >= NUM_BODIES) ? 1.3f : 1.0f;
          hits[nh++] = {t, k, a, TWEIGHT[t] * natalW * (1.0f - orb / (lim + 0.5f)), orb};
        }
      }
    }
  for (int i = 0; i < nh; i++)
    for (int j = i + 1; j < nh; j++)
      if (hits[j].score > hits[i].score) { Hit tmp = hits[i]; hits[i] = hits[j]; hits[j] = tmp; }

  float love = 0, work = 0, energy = 0;
  for (int i = 0; i < nh; i++) {
    float v = hits[i].score * (ASPECTS[hits[i].asp].nature == 0 ? 0.5f : ASPECTS[hits[i].asp].nature);
    int t = hits[i].t, k = hits[i].n;
    if (t == VENUS || k == VENUS || t == MOON || k == MOON) love += v;
    if (t == SATURN || k == SATURN || t == MERCURY || k == MERCURY || k == NUM_BODIES + 1 || t == JUPITER) work += v;
    if (t == MARS || k == MARS || t == SUN || k == SUN || k == NUM_BODIES) energy += v;
  }

  int shown = 0;
  for (int i = 0; i < nh && shown < 3; i++) {
    const Hit &h = hits[i];
    // Skip a duplicate transiting planet so the reading has variety.
    bool dup = false;
    for (int j = 0; j < i; j++) if (hits[j].t == h.t && j < i && shown > 0) { dup = true; break; }
    if (dup) continue;
    String natalName = h.n < NUM_BODIES ? String("natal ") + BODY_NAMES[h.n]
                                        : String(h.n == NUM_BODIES ? "Ascendant" : "Midheaven");
    s += gold(String(BODY_NAMES[h.t]) + " " + ASPECTS[h.asp].name + " your " + natalName) + ". ";
    int nat = ASPECTS[h.asp].nature;
    s += nat == 0 ? TRANSIT_CONJ[h.t] : nat > 0 ? TRANSIT_EASY[h.t] : TRANSIT_HARD[h.t];
    s += "|";
    shown++;
  }
  if (shown == 0) s += "The sky is quiet around your chart today. A calm day to rest and reflect.|";

  auto stars = [](float v) {
    int n = constrain((int)roundf(3 + v * 1.5f), 1, 5);
    String r; for (int i = 0; i < 5; i++) r += i < n ? '*' : '.';
    return r;
  };
  uint32_t seed = dailySeed();
  s += "Love   " + gold(stars(love)) + "\nWork   " + gold(stars(work)) + "\nEnergy " + gold(stars(energy));
  s += "\nLucky " + gold(String(seed % 99 + 1)) + ", " + gold(LUCKY_COLORS[(seed >> 8) % 12]) + "|";
  s += "Come back tomorrow, the sky never repeats itself.";
  return s;
}
