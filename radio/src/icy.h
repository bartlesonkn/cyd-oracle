// Shoutcast/Icecast in-stream song titles, and text clean-up for the 7-bit font.
#pragma once
#include <functional>
#include <stdint.h>
#include <string>

// Folds UTF-8 or Latin-1 text to plain ASCII.
inline std::string foldAscii(const std::string &in) {
  static const char *const LATIN[96] = {
      " ", "!", "c", "L", "o", "Y", "|", "S", "\"", "(c)", "a", "<<", "-", "", "(r)", "-",
      "o", "+-", "2", "3", "'", "u", "P", ".", ",", "1", "o", ">>", "1/4", "1/2", "3/4", "?",
      "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
      "D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "Th", "ss",
      "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
      "d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "th", "y"};
  std::string out;
  for (size_t i = 0; i < in.size();) {
    uint8_t c = in[i];
    if (c < 0x80) { if (c >= 32 && c < 127) out += (char)c; i++; continue; }
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : 0;
    uint32_t cp = n == 3 ? c & 7 : n == 2 ? c & 15 : c & 31;
    bool utf8 = n > 0 && i + n < in.size();
    for (int k = 1; utf8 && k <= n; k++) {
      uint8_t d = in[i + k];
      if ((d & 0xC0) != 0x80) utf8 = false;
      cp = cp << 6 | (d & 63);
    }
    if (!utf8) { cp = c; n = 0; }
    i += n + 1;
    if (cp >= 0xA0 && cp < 0x100) out += LATIN[cp - 0xA0];
    else if (cp >= 0x2010 && cp <= 0x2015) out += '-';
    else if (cp == 0x2018 || cp == 0x2019 || cp == 0x92) out += '\'';
    else if (cp == 0x201C || cp == 0x201D) out += '"';
    else if (cp == 0x2026) out += "...";
    else if (cp >= 0xA0) out += '?';
  }
  return out;
}

inline std::string streamTitle(const std::string &meta) {
  size_t a = meta.find("StreamTitle='");
  if (a == std::string::npos) return "";
  a += 13;
  size_t b = meta.find("';", a);
  if (b == std::string::npos) b = meta.rfind('\'');
  if (b == std::string::npos || b < a) return "";
  return foldAscii(meta.substr(a, b - a));
}

// Splits the byte stream into audio and metadata blocks.
class IcyParser {
  int interval = 0, left = 0, metaLeft = 0;
  bool wantLen = false;
  std::string meta;
 public:
  void begin(int metaint) { interval = left = metaint; metaLeft = 0; wantLen = false; meta.clear(); }
  void feed(const uint8_t *d, size_t n, const std::function<void(const uint8_t *, size_t)> &audio,
            const std::function<void(const std::string &)> &title) {
    if (interval <= 0) { audio(d, n); return; }
    while (n) {
      if (wantLen) {
        metaLeft = *d++ * 16; n--;
        wantLen = false;
        meta.clear();
        if (!metaLeft) left = interval;
      } else if (metaLeft) {
        size_t k = n < (size_t)metaLeft ? n : metaLeft;
        if (meta.size() < 1024) meta.append((const char *)d, k);
        d += k; n -= k; metaLeft -= k;
        if (!metaLeft) {
          left = interval;
          if (meta.find("StreamTitle='") != std::string::npos) title(streamTitle(meta));
        }
      } else {
        size_t k = n < (size_t)left ? n : left;
        audio(d, k);
        d += k; n -= k; left -= k;
        if (!left) wantLen = true;
      }
    }
  }
};
