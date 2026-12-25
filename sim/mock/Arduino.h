// Minimal Arduino API for compiling the firmware on a PC (simulator only).
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include <sys/time.h>
#include <string>
#include <algorithm>

#define PROGMEM
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

uint32_t millis();
void delay(uint32_t ms);
long random(long hi);
long random(long lo, long hi);
void randomSeed(unsigned long);
uint32_t esp_random();
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
#define memcpy_P memcpy
inline float fminf_(float a, float b) { return a < b ? a : b; }
void ledcSetup(int, int, int);
void ledcAttachPin(int, int);
void ledcWrite(int, int);
inline long map(long x, long a, long b, long c, long d) { return (x - a) * (d - c) / (b - a) + c; }
template <class A, class B> inline auto min(A a, B b) -> decltype(a + b) { return a < b ? a : b; }
template <class A, class B> inline auto max(A a, B b) -> decltype(a + b) { return a > b ? a : b; }
template <class A, class B, class C> inline A constrain(A x, B lo, C hi) { return x < lo ? lo : (x > hi ? hi : x); }

time_t sim_time(time_t *);
int sim_settimeofday(const struct timeval *, const void *);
#define time(x) sim_time(x)
#define settimeofday(a, b) sim_settimeofday(a, b)

class String {
 public:
  std::string s;
  String() {}
  String(const char *c) : s(c ? c : "") {}
  String(const std::string &x) : s(x) {}
  String(char c) : s(1, c) {}
  String(int v) : s(std::to_string(v)) {}
  String(unsigned v) : s(std::to_string(v)) {}
  String(long v) : s(std::to_string(v)) {}
  String(unsigned long v) : s(std::to_string(v)) {}
  String(double v, int dec = 2) { char b[40]; snprintf(b, sizeof b, "%.*f", dec, v); s = b; }
  String(float v, int dec = 2) : String((double)v, dec) {}
  unsigned length() const { return s.size(); }
  const char *c_str() const { return s.c_str(); }
  void reserve(unsigned n) { s.reserve(n); }
  char operator[](unsigned i) const { return i < s.size() ? s[i] : 0; }
  char &operator[](unsigned i) { return s[i]; }
  const char *begin() const { return s.data(); }
  const char *end() const { return s.data() + s.size(); }
  String &operator+=(const String &o) { s += o.s; return *this; }
  String &operator+=(const char *o) { s += o; return *this; }
  String &operator+=(char c) { s += c; return *this; }
  String &operator+=(int v) { s += std::to_string(v); return *this; }
  bool operator==(const String &o) const { return s == o.s; }
  bool operator==(const char *o) const { return s == o; }
  bool operator!=(const String &o) const { return s != o.s; }
  bool operator!=(const char *o) const { return s != o; }
  void toUpperCase() { for (auto &c : s) c = toupper((unsigned char)c); }
  String substring(unsigned a) const { return a < s.size() ? String(s.substr(a)) : String(); }
  String substring(unsigned a, unsigned b) const { return a < s.size() ? String(s.substr(a, b - a)) : String(); }
  int indexOf(char c, int from) const { auto p = s.find(c, from); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(char c) const { auto p = s.find(c); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const char *p) const { auto k = s.find(p); return k == std::string::npos ? -1 : (int)k; }
  bool startsWith(const char *p) const { return s.rfind(p, 0) == 0; }
  bool endsWith(const char *p) const { size_t l = strlen(p); return s.size() >= l && s.compare(s.size() - l, l, p) == 0; }
  void remove(unsigned i) { if (i < s.size()) s.erase(i); }
  void remove(unsigned i, unsigned n) { if (i < s.size()) s.erase(i, n); }
  void replace(const char *a, const char *b) { size_t p = 0, la = strlen(a), lb = strlen(b); while ((p = s.find(a, p)) != std::string::npos) { s.replace(p, la, b); p += lb; } }
  void setCharAt(unsigned i, char c) { if (i < s.size()) s[i] = c; }
  void trim() { while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back(); size_t k = 0; while (k < s.size() && isspace((unsigned char)s[k])) k++; s.erase(0, k); }
  float toFloat() const { return atof(s.c_str()); }
  long toInt() const { return atol(s.c_str()); }
};
inline String operator+(const String &a, const String &b) { return String(a.s + b.s); }
inline String operator+(const String &a, const char *b) { return String(a.s + b); }
inline String operator+(const char *a, const String &b) { return String(std::string(a) + b.s); }
inline String operator+(const String &a, char c) { return String(a.s + c); }
inline String operator+(const String &a, int v) { return String(a.s + std::to_string(v)); }

struct SerialClass { void begin(int) {} template <class T> void println(T) {} };
extern SerialClass Serial;
void neopixelWrite(int, int, int, int);
