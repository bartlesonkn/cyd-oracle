#pragma once
// SD card, settings files on the card, persistent settings, WiFi.
#include <Arduino.h>
#include <vector>

struct Station {
  String name;
  String url;
};

struct WifiNet {
  String ssid;
  String pass;
};

struct Settings {
  uint8_t volume = 12;       // 0..21
  uint8_t brightness = 100;  // 5..100 %
  uint8_t sleepIndex = 2;    // index into SLEEP_OPTIONS
  bool shuffle = false;
  bool repeatAll = true;
  int16_t lastStation = 0;
};

static const uint16_t SLEEP_OPTIONS[] = {0, 15, 30, 60, 120, 300};   // seconds, 0 = never
static const int SLEEP_COUNT = sizeof(SLEEP_OPTIONS) / sizeof(SLEEP_OPTIONS[0]);

extern std::vector<Station> stations;
extern std::vector<WifiNet> wifiNets;
extern String timeZone;
extern Settings settings;

bool sdBegin();                // mount the card
bool sdMounted();
void loadConfig();             // /player.txt and /stations.txt (written with defaults if missing)
void loadSettings();
void saveSettings();

bool isAudioFile(const char *name);

// WiFi: connects in the background to the first network from /player.txt that answers.
void wifiStart();
bool wifiConnected();
bool wifiConnecting();
String wifiStatusText();
bool timeValid();              // NTP time received
