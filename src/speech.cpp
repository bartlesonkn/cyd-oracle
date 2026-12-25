#include "speech.h"

void splitSentences(const String &t, std::vector<Sentence> &out) {
  out.clear();
  uint16_t seen = 0, startSeen = 0;
  int start = 0, n = t.length();
  for (int i = 0; i <= n; i++) {
    char c = i < n ? t[i] : '|';
    bool end = c == '|' || c == '\n';
    if (speechVisible(c)) {
      seen++;
      if (c == '.' || c == '!' || c == '?' || c == ':') {
        // Ends a sentence only before a space, so "-87.6" stays whole. Skip closing markup and dots.
        int j = i + 1;
        while (j < n && t[j] == '^') j++;
        end = j >= n || t[j] == ' ' || t[j] == '|' || t[j] == '\n';
      }
    }
    if (!end) continue;
    int stop = i < n ? i + 1 : n;
    if (seen > startSeen) out.push_back({(uint16_t)start, (uint16_t)stop, startSeen, (uint16_t)(seen - startSeen)});
    start = stop;
    startSeen = seen;
  }
}

void splitParts(const String &s, std::vector<String> &out) {
  out.clear();
  int start = 0, n = s.length();
  for (int i = 0; i <= n; i++) {
    if (i < n && !(s[i] == ',' && i + 1 < n && s[i + 1] == ' ')) continue;
    out.push_back(s.substring(start, i));
    start = i + 1;
  }
}

String speechKey(const String &t) {
  String key, word;
  int stars = 0, n = t.length();
  auto flush = [&]() {
    if (stars) word = String(stars) + " stars";
    stars = 0;
    if (!word.length()) return;
    if (word == "deg") {                       // drop it and the number before it
      int cut = key.length();
      while (cut > 0 && key[cut - 1] != ' ') cut--;
      key.remove(cut > 0 ? cut - 1 : 0);
    } else {
      if (key.length()) key += ' ';
      key += word;
    }
    word = "";
  };
  for (int i = 0; i < n; i++) {
    char c = t[i];
    if (c >= 'A' && c <= 'Z') c += 32;
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) word += c;
    else if (c == '*') stars++;
    else if (c == '\'' || c == '^') continue;
    else flush();
  }
  flush();
  return key;
}

uint32_t speechHash(const String &key) {
  uint32_t h = 2166136261u;
  for (unsigned i = 0; i < key.length(); i++) h = (h ^ (uint8_t)key[i]) * 16777619u;
  return h;
}
