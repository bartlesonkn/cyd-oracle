#pragma once
#include "Arduino.h"
#define WIFI_STA 1
#define WL_CONNECTED 3
class WiFiClass {
 public:
  bool up = false;
  void mode(int) {}
  void setSleep(bool) {}
  void setAutoReconnect(bool) {}
  void begin(const char *, const char *) { up = true; }
  int status() { return up ? 3 : 0; }
  void disconnect() { up = false; }
  int scanNetworks() { return 3; }
  String SSID(int i) { static const char *n[] = {"HomeNet", "Neighbors_5G", "CoffeeShop"}; return n[i]; }
  void scanDelete() {}
};
extern WiFiClass WiFi;
