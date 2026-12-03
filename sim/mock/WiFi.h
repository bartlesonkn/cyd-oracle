#pragma once
#include "Arduino.h"
#include <stdlib.h>
#define WIFI_STA 1
#define WIFI_OFF 0
#define WL_CONNECTED 3
class WiFiClass {
 public:
  void mode(int) {}
  void begin(const char *, const char *) {}
  int status() { return getenv("SIMSMTP") ? 3 : 0; }
  void disconnect(bool) {}
  int scanNetworks() { return 3; }
  String SSID(int i) { static const char *n[] = {"MysticNet", "Neighbors_5G", "CoffeeShop"}; return n[i]; }
  void scanDelete() {}
};
extern WiFiClass WiFi;
inline void configTime(int, int, const char *, const char *) {}
