// Opens a plain http:// address (following redirects) and reads the reply headers.
#pragma once
#include <Arduino.h>
#include <WiFi.h>

struct HttpReply {
  int code = 0;
  int metaint = 0;          // icy-metaint: audio bytes between song titles
  String type, error;
};
// keepGoing is polled while waiting; return false to give up early.
bool httpOpen(WiFiClient &c, String url, HttpReply &r, bool (*keepGoing)());
String urlEncode(const String &s);
