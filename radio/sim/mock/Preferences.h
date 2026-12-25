#pragma once
#include "Arduino.h"
#include <map>
#include <string>
extern std::map<std::string, std::string> simPrefs;
class Preferences {
  std::string ns;
  std::string k(const char *key) { return ns + "." + key; }
  bool has(const char *key) { return simPrefs.count(k(key)); }
 public:
  bool begin(const char *n, bool) { ns = n; return true; }
  void end() {}
  void clear() { for (auto it = simPrefs.begin(); it != simPrefs.end();) { if (it->first.rfind(ns + ".", 0) == 0) it = simPrefs.erase(it); else ++it; } }
  uint8_t getUChar(const char *key, uint8_t d) { return has(key) ? atoi(simPrefs[k(key)].c_str()) : d; }
  void putUChar(const char *key, uint8_t v) { simPrefs[k(key)] = std::to_string(v); }
  bool getBool(const char *key, bool d) { return has(key) ? simPrefs[k(key)] == "1" : d; }
  int getInt(const char *key, int d) { return has(key) ? atoi(simPrefs[k(key)].c_str()) : d; }
  short getShort(const char *key, short d) { return has(key) ? atoi(simPrefs[k(key)].c_str()) : d; }
  float getFloat(const char *key, float d) { return has(key) ? atof(simPrefs[k(key)].c_str()) : d; }
  String getString(const char *key, const char *d) { return has(key) ? String(simPrefs[k(key)]) : String(d); }
  size_t getString(const char *key, char *buf, size_t n) { std::string v = has(key) ? simPrefs[k(key)] : ""; strlcpy(buf, v.c_str(), n); return v.size(); }
  uint16_t getUShort(const char *key, uint16_t d) { return has(key) ? atoi(simPrefs[k(key)].c_str()) : d; }
  void putUShort(const char *key, uint16_t v) { simPrefs[k(key)] = std::to_string(v); }
  void putBool(const char *key, bool v) { simPrefs[k(key)] = v ? "1" : "0"; }
  void putInt(const char *key, int v) { simPrefs[k(key)] = std::to_string(v); }
  void putShort(const char *key, short v) { simPrefs[k(key)] = std::to_string(v); }
  void putFloat(const char *key, float v) { simPrefs[k(key)] = std::to_string(v); }
  void putString(const char *key, const char *v) { simPrefs[k(key)] = v; }
  void putString(const char *key, const String &v) { simPrefs[k(key)] = v.s; }
};
