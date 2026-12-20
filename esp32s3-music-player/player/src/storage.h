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

// "My stations" = /stations.txt. Adding / removing rewrites the file.
bool isFavorite(const String &url);
bool addFavorite(const Station &s);
bool removeFavorite(const String &url);

// WiFi: connects in the background to the first known network that answers.
// Known networks = ones saved from the WiFi screen (flash) + wifi= lines in /player.txt.
struct ScanResult {
  String ssid;
  int32_t rssi;
  bool open;
  bool known;
};
void wifiStart();
void wifiConnectTo(const String &ssid, const String &pass);   // try one network, save it if it works
void wifiForget(const String &ssid);
bool wifiIsSaved(const String &ssid);
void wifiScanStart();
bool wifiScanning();
std::vector<ScanResult> wifiScanResults();
bool wifiLastFailed();
bool wifiConnected();
bool wifiConnecting();
String wifiStatusText();
bool timeValid();              // NTP time received
