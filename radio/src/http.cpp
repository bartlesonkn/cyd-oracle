#include "http.h"

static bool readLine(WiFiClient &c, String &line, uint32_t deadline, bool (*keepGoing)()) {
  line = "";
  while ((int32_t)(deadline - millis()) > 0 && keepGoing()) {
    int b = c.read();
    if (b < 0) {
      if (!c.connected()) return line.length() > 0;
      delay(5);
      continue;
    }
    if (b == '\n') return true;
    if (b != '\r' && line.length() < 600) line += (char)b;
  }
  return false;
}

bool httpOpen(WiFiClient &c, String url, HttpReply &r, bool (*keepGoing)()) {
  for (int hop = 0; hop < 5; hop++) {
    r = HttpReply();
    if (!url.startsWith("http://")) { r.error = "Station needs HTTPS"; return false; }
    String rest = url.substring(7);
    int slash = rest.indexOf('/');
    String host = slash < 0 ? rest : rest.substring(0, slash);
    String path = slash < 0 ? String("/") : rest.substring(slash);
    int port = 80, colon = host.indexOf(':');
    String name = host;
    if (colon >= 0) { port = host.substring(colon + 1).toInt(); name = host.substring(0, colon); }

    c.stop();
    if (!c.connect(name.c_str(), port, 6000)) { r.error = "Can't reach station"; return false; }
    c.setNoDelay(true);
    // HTTP/1.0 so that servers don't answer in chunks.
    c.print(String("GET ") + path + " HTTP/1.0\r\nHost: " + host +
            "\r\nUser-Agent: CYDRadio/1.0\r\nAccept: */*\r\nIcy-MetaData: 1\r\nConnection: close\r\n\r\n");

    uint32_t deadline = millis() + 8000;
    String line, location;
    if (!readLine(c, line, deadline, keepGoing)) { r.error = "Station didn't answer"; c.stop(); return false; }
    int sp = line.indexOf(' ');                       // "HTTP/1.0 200 OK" or "ICY 200 OK"
    r.code = sp < 0 ? 0 : line.substring(sp + 1).toInt();
    bool ended = false;
    while (readLine(c, line, deadline, keepGoing)) {
      if (!line.length()) { ended = true; break; }
      int k = line.indexOf(':');
      if (k < 0) continue;
      String key = line.substring(0, k), val = line.substring(k + 1);
      key.toLowerCase();
      val.trim();
      if (key == "location") location = val;
      else if (key == "icy-metaint") r.metaint = val.toInt();
      else if (key == "content-type") { r.type = val; r.type.toLowerCase(); }
    }
    if (!ended) { r.error = "Station didn't answer"; c.stop(); return false; }
    if (r.code >= 300 && r.code < 400 && location.length()) {
      url = location.startsWith("/") ? String("http://") + host + location : location;
      continue;
    }
    if (r.code != 200) { r.error = String("Station said ") + r.code; c.stop(); return false; }
    return true;
  }
  r.error = "Too many redirects";
  c.stop();
  return false;
}

String urlEncode(const String &s) {
  static const char hex[] = "0123456789ABCDEF";
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.') o += (char)c;
    else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
  }
  return o;
}
