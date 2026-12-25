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
enum esp_reset_reason_t { ESP_RST_POWERON = 1, ESP_RST_PANIC = 4, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_BROWNOUT = 9 };
inline esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
