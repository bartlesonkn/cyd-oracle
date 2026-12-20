#include "radiodir.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>

// radio-browser.info has several mirrors; try them in turn
static const char *HOSTS[] = {"de1.api.radio-browser.info", "de2.api.radio-browser.info", "fi1.api.radio-browser.info",
                              "at1.api.radio-browser.info", "nl1.api.radio-browser.info"};
static const int MAX_STATIONS = 100;

static SemaphoreHandle_t mtx;
static volatile bool busy = false;
static String err;
static std::vector<DirStation> stationsOut;
static std::vector<DirCategory> catsOut;
static DirQuery query;
static String queryArg;

static void lock() { xSemaphoreTake(mtx, portMAX_DELAY); }
static void unlock() { xSemaphoreGive(mtx); }

static String urlEncode(const String &s) {
  String o;
  const char *hex = "0123456789ABCDEF";
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
    else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
  }
  return o;
}

static String buildPath() {
  String common = "hidebroken=true&order=clickcount&reverse=true&limit=" + String(MAX_STATIONS);
  switch (query) {
    case DirQuery::Top: return "/json/stations/search?" + common;
    case DirQuery::Search: return "/json/stations/search?name=" + urlEncode(queryArg) + "&" + common;
    case DirQuery::ByTag: return "/json/stations/search?tagExact=true&tag=" + urlEncode(queryArg) + "&" + common;
    case DirQuery::ByCountry: return "/json/stations/search?countrycode=" + urlEncode(queryArg) + "&" + common;
    case DirQuery::TagList: return "/json/tags?order=stationcount&reverse=true&hidebroken=true&limit=80";
    case DirQuery::CountryList: return "/json/countries?order=stationcount&reverse=true&hidebroken=true&limit=120";
  }
  return "/";
}

static bool fetchFrom(const char *host, const String &path) {
  NetworkClientSecure client;
  client.setInsecure();   // public directory, nothing secret is sent
  HTTPClient http;
  http.useHTTP10(true);   // no chunked encoding, so the JSON can be parsed straight from the socket
  http.setTimeout(10000);
  http.setUserAgent("ESP32MusicPlayer/0.3");
  if (!http.begin(client, String("https://") + host + path)) return false;
  int code = http.GET();
  if (code != 200) {
    Serial.printf("radio-browser %s: HTTP %d\n", host, code);
    http.end();
    return false;
  }

  bool list = query == DirQuery::TagList || query == DirQuery::CountryList;
  JsonDocument filter;
  if (list) {
    filter[0]["name"] = true;
    filter[0]["iso_3166_1"] = true;
    filter[0]["stationcount"] = true;
  } else {
    filter[0]["name"] = true;
    filter[0]["url_resolved"] = true;
    filter[0]["codec"] = true;
    filter[0]["bitrate"] = true;
    filter[0]["countrycode"] = true;
    filter[0]["tags"] = true;
  }
  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (e) {
    Serial.printf("radio-browser JSON: %s\n", e.c_str());
    return false;
  }

  std::vector<DirStation> st;
  std::vector<DirCategory> cats;
  for (JsonObject o : doc.as<JsonArray>()) {
    if (list) {
      DirCategory c;
      c.name = o["name"] | "";
      c.code = query == DirQuery::CountryList ? String(o["iso_3166_1"] | "") : c.name;
      c.count = o["stationcount"] | 0;
      c.name.trim();
      if (c.name.length() && c.count) cats.push_back(c);
    } else {
      DirStation d;
      d.st.name = o["name"] | "";
      d.st.url = o["url_resolved"] | "";
      d.st.name.trim();
      if (!d.st.name.length() || !d.st.url.startsWith("http")) continue;
      String tags = o["tags"] | "";
      int comma = tags.indexOf(',');
      if (comma > 0) tags = tags.substring(0, comma);
      int br = o["bitrate"] | 0;
      String codec = o["codec"] | "";
      if (codec == "UNKNOWN") codec = "";
      d.info = String(o["countrycode"] | "");
      if (br) d.info += "  " + String(br) + "k";
      if (codec.length()) d.info += " " + codec;
      if (tags.length()) d.info += "  " + tags;
      st.push_back(d);
    }
  }
  if (query == DirQuery::CountryList)   // countries alphabetically, tags stay by popularity
    std::sort(cats.begin(), cats.end(), [](const DirCategory &a, const DirCategory &b) { return a.name < b.name; });
  lock();
  stationsOut = st;
  catsOut = cats;
  unlock();
  return true;
}

static void fetchTask(void *) {
  String path = buildPath();
  bool ok = false;
  for (auto h : HOSTS) {
    Serial.printf("radio-browser: %s%s\n", h, path.c_str());
    if (fetchFrom(h, path)) { ok = true; break; }
  }
  lock();
  err = ok ? "" : "Station directory unreachable";
  unlock();
  busy = false;
  vTaskDelete(nullptr);
}

void dirFetch(DirQuery q, const String &arg) {
  if (!mtx) mtx = xSemaphoreCreateMutex();
  if (busy) return;
  query = q;
  queryArg = arg;
  lock();
  stationsOut.clear();
  catsOut.clear();
  err = "";
  unlock();
  busy = true;
  if (xTaskCreatePinnedToCore(fetchTask, "radiodir", 12288, nullptr, 1, nullptr, 0) != pdPASS) {
    busy = false;
    err = "Out of memory";
  }
}

bool dirBusy() { return busy; }

String dirError() {
  if (!mtx) return "";
  lock();
  String e = err;
  unlock();
  return e;
}

std::vector<DirStation> dirStations() {
  if (!mtx) return {};
  lock();
  auto v = stationsOut;
  unlock();
  return v;
}

std::vector<DirCategory> dirCategories() {
  if (!mtx) return {};
  lock();
  auto v = catsOut;
  unlock();
  return v;
}
