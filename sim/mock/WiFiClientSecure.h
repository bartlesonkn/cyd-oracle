#pragma once
// Plain TCP stand-in: connects to 127.0.0.1:$SIMSMTP so a local fake SMTP
// server can check the conversation (no TLS in the simulator).
#include "Arduino.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <poll.h>
class WiFiClientSecure {
  int fd = -1;
 public:
  void setInsecure() {}
  void setTimeout(int) {}
  bool connect(const char *, uint16_t) {
    const char *p = getenv("SIMSMTP");
    if (!p) return false;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(atoi(p)); a.sin_addr.s_addr = htonl(0x7f000001);
    return ::connect(fd, (sockaddr *)&a, sizeof(a)) == 0;
  }
  bool connected() { return fd >= 0; }
  int available() { pollfd q = {fd, POLLIN, 0}; return poll(&q, 1, 200) > 0 ? 1 : 0; }
  void print(const String &s) { if (fd >= 0) (void)!write(fd, s.c_str(), s.length()); }
  void print(const char *s) { print(String(s)); }
  String readStringUntil(char t) {
    std::string out; char ch;
    while (read(fd, &ch, 1) == 1) { if (ch == t) break; out += ch; }
    return String(out.c_str());
  }
  void stop() { if (fd >= 0) close(fd); fd = -1; }
};
