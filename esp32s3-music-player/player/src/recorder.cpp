#include "recorder.h"
#include "storage.h"
#include <SD.h>
#include <NetworkClient.h>
#include <NetworkClientSecure.h>
#include <time.h>

static RecorderState rs;
static SemaphoreHandle_t rsMutex;
static volatile bool stopRequested = false;
static volatile bool taskRunning = false;
static String startUrl, startStation;

static void lock() { xSemaphoreTake(rsMutex, portMAX_DELAY); }
static void unlock() { xSemaphoreGive(rsMutex); }

static void setError(const char *e) {
  Serial.printf("REC: %s\n", e);
  lock();
  strlcpy(rs.error, e, sizeof rs.error);
  unlock();
}

// ---------------------------------------------------------------- helpers
// Characters FAT doesn't allow in names
static String safeName(const String &in, size_t maxLen) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (strchr("\\/:*?\"<>|", c) || (uint8_t)c < 32) c = '_';
    out += c;
  }
  out.trim();
  while (out.endsWith(".")) out.remove(out.length() - 1);
  if (out.length() > maxLen) {
    size_t n = maxLen;
    while (n > 0 && ((uint8_t)out[n] & 0xC0) == 0x80) n--;   // don't cut a UTF-8 character in half
    out = out.substring(0, n);
    out.trim();
  }
  if (!out.length()) out = "Unknown";
  return out;
}

static bool validUtf8(const String &s) {
  const uint8_t *p = (const uint8_t *)s.c_str();
  while (*p) {
    int n = *p < 0x80 ? 0 : (*p >> 5) == 6 ? 1 : (*p >> 4) == 14 ? 2 : (*p >> 3) == 30 ? 3 : -1;
    if (n < 0) return false;
    p++;
    while (n--) {
      if ((*p & 0xC0) != 0x80) return false;
      p++;
    }
  }
  return true;
}

static String latin1ToUtf8(const String &s) {
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (c < 0x80) out += (char)c;
    else { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 0x3F)); }
  }
  return out;
}

static String nowString(const char *fmt) {
  if (!timeValid()) return "";
  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  char buf[32];
  strftime(buf, sizeof buf, fmt, &tm);
  return buf;
}

struct UrlParts {
  bool https = false;
  String host;
  uint16_t port = 80;
  String path = "/";
};

static bool parseUrl(const String &url, UrlParts &u) {
  int p;
  if (url.startsWith("https://")) { u.https = true; u.port = 443; p = 8; }
  else if (url.startsWith("http://")) { u.https = false; u.port = 80; p = 7; }
  else return false;
  int slash = url.indexOf('/', p);
  String hostPort = slash < 0 ? url.substring(p) : url.substring(p, slash);
  u.path = slash < 0 ? "/" : url.substring(slash);
  int colon = hostPort.indexOf(':');
  if (colon >= 0) { u.host = hostPort.substring(0, colon); u.port = hostPort.substring(colon + 1).toInt(); }
  else u.host = hostPort;
  return u.host.length() > 0;
}

static bool readLine(NetworkClient &c, String &line, uint32_t timeoutMs) {
  line = "";
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    if (c.available()) {
      char ch = c.read();
      if (ch == '\n') { line.trim(); return true; }
      if (line.length() < 1024) line += ch;
    } else if (!c.connected()) {
      return line.length() > 0;
    } else {
      vTaskDelay(2);
    }
  }
  return false;
}

static bool readExact(NetworkClient &c, uint8_t *buf, size_t n, uint32_t timeoutMs) {
  size_t got = 0;
  uint32_t t0 = millis();
  while (got < n && millis() - t0 < timeoutMs) {
    int r = c.read(buf + got, n - got);
    if (r > 0) got += r;
    else if (!c.connected() && !c.available()) return false;
    else vTaskDelay(2);
  }
  return got == n;
}

// ---------------------------------------------------------------- ID3v2.4
static void syncsafe(uint8_t *p, uint32_t v) {
  p[0] = (v >> 21) & 0x7F; p[1] = (v >> 14) & 0x7F; p[2] = (v >> 7) & 0x7F; p[3] = v & 0x7F;
}

static void addTextFrame(std::vector<uint8_t> &tag, const char *id, const String &text) {
  if (!text.length()) return;
  uint32_t size = 1 + text.length();
  uint8_t hdr[10];
  memcpy(hdr, id, 4);
  syncsafe(hdr + 4, size);
  hdr[8] = hdr[9] = 0;
  tag.insert(tag.end(), hdr, hdr + 10);
  tag.push_back(3);   // UTF-8
  tag.insert(tag.end(), text.c_str(), text.c_str() + text.length());
}

static void addCommentFrame(std::vector<uint8_t> &tag, const String &text) {
  uint32_t size = 1 + 3 + 1 + text.length();   // encoding, language, empty description, text
  uint8_t hdr[10];
  memcpy(hdr, "COMM", 4);
  syncsafe(hdr + 4, size);
  hdr[8] = hdr[9] = 0;
  tag.insert(tag.end(), hdr, hdr + 10);
  tag.push_back(3);
  tag.push_back('e'); tag.push_back('n'); tag.push_back('g');
  tag.push_back(0);
  tag.insert(tag.end(), text.c_str(), text.c_str() + text.length());
}

static std::vector<uint8_t> buildId3(const String &title, const String &artist, const String &station,
                                     const String &genre, const String &comment) {
  std::vector<uint8_t> tag(10, 0);
  addTextFrame(tag, "TIT2", title);
  addTextFrame(tag, "TPE1", artist);
  addTextFrame(tag, "TALB", station);
  addTextFrame(tag, "TCON", genre);
  addTextFrame(tag, "TDRC", nowString("%Y-%m-%dT%H:%M"));
  addTextFrame(tag, "TENC", "ESP32 music player (radio recording)");
  addCommentFrame(tag, comment);
  tag[0] = 'I'; tag[1] = 'D'; tag[2] = '3'; tag[3] = 4; tag[4] = 0; tag[5] = 0;
  syncsafe(&tag[6], tag.size() - 10);
  return tag;
}

// ---------------------------------------------------------------- recording session
struct Session {
  String station, url, genre, ext, dir;
  File f;
  String track;
  bool tagged;   // write ID3 at the start of each file
};

static void closeFile(Session &s) {
  if (s.f) s.f.close();
}

static void openFile(Session &s, const String &streamTitle) {
  closeFile(s);
  String artist, title = streamTitle;
  int dash = streamTitle.indexOf(" - ");
  if (dash > 0) { artist = streamTitle.substring(0, dash); title = streamTitle.substring(dash + 3); }
  artist.trim(); title.trim();

  String stamp = nowString("%Y-%m-%d %H%M");
  static uint16_t counter = 0;
  counter++;
  if (!stamp.length()) { char b[16]; snprintf(b, sizeof b, "Rec%04u", counter); stamp = b; }
  String label = streamTitle.length() ? streamTitle : s.station;
  String base = s.dir + "/" + stamp + " " + safeName(label, 90);
  String path = base + "." + s.ext;
  for (int i = 2; SD.exists(path) && i < 100; i++) path = base + " (" + String(i) + ")." + s.ext;

  s.f = SD.open(path, FILE_WRITE);
  if (!s.f) { setError("Can't create file on SD"); return; }
  if (s.tagged) {
    String comment = "Recorded from " + s.station + " (" + s.url + ")";
    String when = nowString("%Y-%m-%d %H:%M");
    if (when.length()) comment += " on " + when;
    auto tag = buildId3(title.length() ? title : s.station, artist, s.station, s.genre, comment);
    s.f.write(tag.data(), tag.size());
  }
  s.track = streamTitle;

  File list = SD.open(s.dir + "/tracklist.txt", FILE_APPEND);
  if (list) {
    String when = nowString("%Y-%m-%d %H:%M:%S");
    list.printf("%s\t%s\t%s\n", when.length() ? when.c_str() : "-", label.c_str(),
                path.substring(path.lastIndexOf('/') + 1).c_str());
    list.close();
  }
  Serial.printf("REC: new file %s\n", path.c_str());
  lock();
  strlcpy(rs.file, path.c_str(), sizeof rs.file);
  strlcpy(rs.track, streamTitle.c_str(), sizeof rs.track);
  rs.tracks++;
  unlock();
}

static String parseStreamTitle(const char *meta) {
  const char *p = strstr(meta, "StreamTitle='");
  if (!p) return "";
  p += 13;
  const char *e = strstr(p, "';");
  if (!e) e = p + strlen(p);
  String t = String(p).substring(0, e - p);
  t.trim();
  if (!validUtf8(t)) t = latin1ToUtf8(t);
  return t;
}

static void recordTask(void *) {
  NetworkClient plain;
  NetworkClientSecure secure;
  secure.setInsecure();   // radio streams only; no credentials are sent
  NetworkClient *c = nullptr;

  String url = startUrl;
  Session s;
  s.station = startStation;
  uint32_t metaint = 0;
  String contentType;

  // Connect, following redirects and playlist files (.m3u / .pls)
  bool ok = false;
  for (int hop = 0; hop < 5 && !stopRequested; hop++) {
    UrlParts u;
    if (!parseUrl(url, u)) { setError("Bad station URL"); break; }
    if (c) c->stop();
    c = u.https ? (NetworkClient *)&secure : &plain;
    if (!c->connect(u.host.c_str(), u.port, 8000)) { setError("Can't reach station"); break; }
    c->printf("GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: ESP32MusicPlayer/1.0\r\n"
              "Icy-MetaData: 1\r\nAccept: */*\r\nConnection: close\r\n\r\n",
              u.path.c_str(), u.host.c_str());
    String line;
    if (!readLine(*c, line, 8000)) { setError("No answer from station"); break; }
    int sp = line.indexOf(' ');
    int code = sp > 0 ? line.substring(sp + 1).toInt() : 0;   // "HTTP/1.1 200 OK" or "ICY 200 OK"
    String location;
    metaint = 0;
    contentType = "";
    while (readLine(*c, line, 8000) && line.length()) {
      int colon = line.indexOf(':');
      if (colon < 0) continue;
      String k = line.substring(0, colon), v = line.substring(colon + 1);
      k.trim(); k.toLowerCase(); v.trim();
      if (k == "location") location = v;
      else if (k == "icy-metaint") metaint = v.toInt();
      else if (k == "content-type") { contentType = v; contentType.toLowerCase(); }
      else if (k == "icy-genre") s.genre = v;
      else if (k == "icy-name" && !s.station.length()) s.station = v;
    }
    if (code >= 300 && code < 400 && location.length()) {
      if (location.startsWith("/")) location = (u.https ? "https://" : "http://") + u.host + location;
      url = location;
      continue;
    }
    if (code != 200) { setError(("Station answered " + String(code)).c_str()); break; }
    bool playlist = contentType.indexOf("mpegurl") >= 0 || contentType.indexOf("scpls") >= 0 ||
                    url.endsWith(".m3u") || url.endsWith(".pls") || url.endsWith(".m3u8");
    if (playlist) {
      String body, next;
      bool hls = false;
      while (readLine(*c, line, 4000) && body.length() < 8192) {
        body += line + "\n";
        if (line.startsWith("#EXT-X-")) hls = true;
        if (!next.length()) {
          int eq = line.indexOf('=');
          String cand = line.startsWith("File") && eq > 0 ? line.substring(eq + 1) : line;
          cand.trim();
          if (cand.startsWith("http")) next = cand;
        }
      }
      if (hls) { setError("HLS stations can't be recorded"); break; }
      if (!next.length()) { setError("Empty playlist"); break; }
      url = next;
      continue;
    }
    ok = true;
    break;
  }

  if (ok) {
    s.url = url;
    if (contentType.indexOf("aac") >= 0) s.ext = "aac";
    else if (contentType.indexOf("ogg") >= 0) s.ext = "ogg";
    else if (contentType.indexOf("flac") >= 0) s.ext = "flac";
    else s.ext = "mp3";
    s.tagged = (s.ext == "mp3" || s.ext == "aac");
    s.dir = "/Recordings/" + safeName(s.station, 60);
    if (!SD.exists("/Recordings")) SD.mkdir("/Recordings");
    if (!SD.exists(s.dir)) SD.mkdir(s.dir);
    Serial.printf("REC: %s, %s, metaint %u\n", url.c_str(), contentType.c_str(), metaint);
    if (!metaint) openFile(s, "");   // no titles from this station: one file

    static uint8_t buf[4096];
    uint32_t untilMeta = metaint;
    uint32_t lastData = millis();
    bool firstMeta = true;
    while (!stopRequested) {
      size_t want = sizeof buf;
      if (metaint && untilMeta < want) want = untilMeta;
      int n = c->read(buf, want);
      if (n <= 0) {
        if (!c->connected() && !c->available()) { setError("Stream lost"); break; }
        if (millis() - lastData > 15000) { setError("Stream stalled"); break; }
        vTaskDelay(5);
        continue;
      }
      lastData = millis();
      if (s.f) {
        if (s.f.write(buf, n) != (size_t)n) { setError("SD write failed (card full?)"); break; }
        lock();
        rs.bytes += n;
        unlock();
      }
      if (metaint) {
        untilMeta -= n;
        if (untilMeta == 0) {
          untilMeta = metaint;
          uint8_t lenByte;
          if (!readExact(*c, &lenByte, 1, 8000)) { setError("Stream lost"); break; }
          if (lenByte) {
            static char meta[16 * 255 + 1];
            if (!readExact(*c, (uint8_t *)meta, lenByte * 16, 8000)) { setError("Stream lost"); break; }
            meta[lenByte * 16] = 0;
            String title = parseStreamTitle(meta);
            if ((title.length() && title != s.track) || !s.f) openFile(s, title);
          } else if (firstMeta && !s.f) {
            openFile(s, "");   // no title yet: start with the station name
          }
          firstMeta = false;
        }
      }
    }
  }

  closeFile(s);
  if (c) c->stop();
  Serial.println("REC: stopped");
  lock();
  rs.active = false;
  unlock();
  taskRunning = false;
  vTaskDelete(nullptr);
}

// ---------------------------------------------------------------- API
bool recorderStart(const char *url, const char *stationName) {
  if (!rsMutex) rsMutex = xSemaphoreCreateMutex();
  if (taskRunning) return false;
  if (!sdMounted()) {
    lock(); strlcpy(rs.error, "No SD card", sizeof rs.error); unlock();
    return false;
  }
  startUrl = url;
  startStation = stationName;
  stopRequested = false;
  lock();
  rs = RecorderState();
  rs.active = true;
  rs.startedMs = millis();
  strlcpy(rs.station, stationName, sizeof rs.station);
  unlock();
  taskRunning = true;
  if (xTaskCreatePinnedToCore(recordTask, "recorder", 12288, nullptr, 2, nullptr, 0) != pdPASS) {
    taskRunning = false;
    lock(); rs.active = false; strlcpy(rs.error, "Out of memory", sizeof rs.error); unlock();
    return false;
  }
  return true;
}

void recorderStop() { stopRequested = true; }

bool recorderActive() { return taskRunning; }

RecorderState recorderGet() {
  if (!rsMutex) rsMutex = xSemaphoreCreateMutex();
  lock();
  RecorderState s = rs;
  unlock();
  return s;
}
