#include "storage.h"
#include "pins.h"
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>

std::vector<Station> stations;
std::vector<WifiNet> wifiNets;
String timeZone = "UTC0";
Settings settings;

static SPIClass sdSPI(HSPI);
static bool mounted = false;
static Preferences prefs;

// ---------------------------------------------------------------- SD
bool sdBegin() {
  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  mounted = SD.begin(PIN_SD_CS, sdSPI, 25000000);
  if (!mounted) mounted = SD.begin(PIN_SD_CS, sdSPI, 10000000);   // slower retry for long wires
  Serial.printf("SD: %s\n", mounted ? "mounted" : "NOT mounted");
  if (mounted) Serial.printf("SD: %llu MB\n", SD.cardSize() / (1024 * 1024));
  return mounted;
}

bool sdMounted() { return mounted; }

bool isAudioFile(const char *name) {
  const char *dot = strrchr(name, '.');
  if (!dot || name[0] == '.') return false;   // skip macOS "._" files
  static const char *exts[] = {".mp3", ".m4a", ".aac", ".flac", ".ogg", ".oga", ".opus", ".wav", ".m4b"};
  for (auto e : exts)
    if (strcasecmp(dot, e) == 0) return true;
  return false;
}

// ---------------------------------------------------------------- config files
static const char *DEFAULT_PLAYER_TXT =
    "# Music player settings. Lines starting with # are ignored.\n"
    "#\n"
    "# WiFi networks, one per line, tried in order:  wifi=NETWORK NAME|password\n"
    "wifi=MyNetwork|MyPassword\n"
    "#\n"
    "# Time zone for recording timestamps (POSIX TZ string). Examples:\n"
    "#   US Central: CST6CDT,M3.2.0,M11.1.0   US Eastern: EST5EDT,M3.2.0,M11.1.0\n"
    "#   US Pacific: PST8PDT,M3.2.0,M11.1.0   UK: GMT0BST,M3.5.0/1,M10.5.0\n"
    "tz=UTC0\n";

static const char *DEFAULT_STATIONS_TXT =
    "# Internet radio stations, one per line:  Name|URL\n"
    "# MP3, AAC, OGG and FLAC streams play. MP3/AAC streams with titles record best.\n"
    "SomaFM Groove Salad|http://ice1.somafm.com/groovesalad-128-mp3\n"
    "SomaFM Indie Pop Rocks|http://ice1.somafm.com/indiepop-128-mp3\n"
    "SomaFM Drone Zone|http://ice1.somafm.com/dronezone-128-mp3\n"
    "SomaFM Secret Agent|http://ice1.somafm.com/secretagent-128-mp3\n"
    "Radio Paradise|http://stream.radioparadise.com/mp3-128\n"
    "KEXP Seattle|https://kexp-mp3-128.streamguys1.com/kexp128.mp3\n";

static void writeIfMissing(const char *path, const char *text) {
  if (SD.exists(path)) return;
  File f = SD.open(path, FILE_WRITE);
  if (!f) return;
  f.print(text);
  f.close();
  Serial.printf("Wrote default %s\n", path);
}

static void parseLines(const char *text, std::function<void(String &)> fn) {
  String all(text);
  int start = 0;
  while (start < (int)all.length()) {
    int end = all.indexOf('\n', start);
    if (end < 0) end = all.length();
    String line = all.substring(start, end);
    line.trim();
    if (line.length() && line[0] != '#') fn(line);
    start = end + 1;
  }
}

static String readFile(const char *path) {
  File f = SD.open(path);
  if (!f) return "";
  String s = f.readString();
  f.close();
  return s;
}

void loadConfig() {
  stations.clear();
  wifiNets.clear();
  String playerTxt = DEFAULT_PLAYER_TXT, stationsTxt = DEFAULT_STATIONS_TXT;
  if (mounted) {
    writeIfMissing("/player.txt", DEFAULT_PLAYER_TXT);
    writeIfMissing("/stations.txt", DEFAULT_STATIONS_TXT);
    if (!SD.exists("/Music")) SD.mkdir("/Music");
    if (!SD.exists("/Recordings")) SD.mkdir("/Recordings");
    String s = readFile("/player.txt");
    if (s.length()) playerTxt = s;
    s = readFile("/stations.txt");
    if (s.length()) stationsTxt = s;
  }
  parseLines(playerTxt.c_str(), [](String &l) {
    int eq = l.indexOf('=');
    if (eq < 0) return;
    String key = l.substring(0, eq), val = l.substring(eq + 1);
    key.trim(); key.toLowerCase();
    if (key == "wifi") {
      int bar = val.indexOf('|');
      WifiNet n;
      n.ssid = bar < 0 ? val : val.substring(0, bar);
      n.pass = bar < 0 ? "" : val.substring(bar + 1);
      if (n.ssid.length() && n.ssid != "MyNetwork") wifiNets.push_back(n);
    } else if (key == "tz") {
      val.trim();
      if (val.length()) timeZone = val;
    }
  });
  parseLines(stationsTxt.c_str(), [](String &l) {
    int bar = l.indexOf('|');
    if (bar < 0) return;
    Station s{l.substring(0, bar), l.substring(bar + 1)};
    s.name.trim(); s.url.trim();
    if (s.url.startsWith("http")) stations.push_back(s);
  });
  Serial.printf("Config: %u WiFi networks, %u stations, tz %s\n", wifiNets.size(), stations.size(), timeZone.c_str());
}

// ---------------------------------------------------------------- settings (flash)
void loadSettings() {
  prefs.begin("player", true);
  settings.volume = prefs.getUChar("vol", settings.volume);
  settings.brightness = prefs.getUChar("bl", settings.brightness);
  settings.sleepIndex = prefs.getUChar("sleep", settings.sleepIndex);
  settings.shuffle = prefs.getBool("shuffle", settings.shuffle);
  settings.repeatAll = prefs.getBool("repeat", settings.repeatAll);
  settings.lastStation = prefs.getShort("station", settings.lastStation);
  prefs.end();
  if (settings.volume > 21) settings.volume = 21;
  if (settings.brightness < 5 || settings.brightness > 100) settings.brightness = 100;
  if (settings.sleepIndex >= SLEEP_COUNT) settings.sleepIndex = 2;
}

void saveSettings() {
  prefs.begin("player", false);
  prefs.putUChar("vol", settings.volume);
  prefs.putUChar("bl", settings.brightness);
  prefs.putUChar("sleep", settings.sleepIndex);
  prefs.putBool("shuffle", settings.shuffle);
  prefs.putBool("repeat", settings.repeatAll);
  prefs.putShort("station", settings.lastStation);
  prefs.end();
}

// ---------------------------------------------------------------- WiFi
static volatile bool connecting = false;
static String wifiMsg = "WiFi off";

static void wifiTask(void *) {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);   // modem sleep causes stream dropouts
  bool ok = false;
  for (auto &n : wifiNets) {
    wifiMsg = "Connecting to " + n.ssid;
    Serial.println(wifiMsg);
    WiFi.begin(n.ssid.c_str(), n.pass.c_str());
    for (int i = 0; i < 60 && WiFi.status() != WL_CONNECTED; i++) vTaskDelay(pdMS_TO_TICKS(250));
    if (WiFi.status() == WL_CONNECTED) { ok = true; break; }
    WiFi.disconnect();
  }
  if (ok) {
    wifiMsg = "WiFi " + WiFi.SSID();
    Serial.printf("WiFi connected, IP %s\n", WiFi.localIP().toString().c_str());
    configTzTime(timeZone.c_str(), "pool.ntp.org", "time.google.com");
  } else {
    wifiMsg = wifiNets.empty() ? "No WiFi set in player.txt" : "WiFi failed";
  }
  connecting = false;
  vTaskDelete(nullptr);
}

void wifiStart() {
  if (connecting || WiFi.status() == WL_CONNECTED) return;
  if (wifiNets.empty()) { wifiMsg = "No WiFi set in player.txt"; return; }
  connecting = true;
  xTaskCreatePinnedToCore(wifiTask, "wifi", 4096, nullptr, 1, nullptr, 0);
}

bool wifiConnected() { return WiFi.status() == WL_CONNECTED; }
bool wifiConnecting() { return connecting; }
String wifiStatusText() {
  if (WiFi.status() == WL_CONNECTED) return "WiFi " + WiFi.SSID() + "  " + WiFi.localIP().toString();
  return wifiMsg;
}

bool timeValid() {
  time_t now = time(nullptr);
  return now > 1700000000;   // after Nov 2023
}
