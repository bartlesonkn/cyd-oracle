#include "mail.h"
#include "config.h"
#include "hw.h"
#include "oracle.h"
#include "store.h"
#include "texts.h"
#include "tarot.h"
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// ------------------------------------------------------------ settings ----
struct MailCfg { String from, pass, host; uint16_t port; };

static MailCfg loadCfg() {
  Preferences p;
  p.begin("mail", true);
  MailCfg c;
  c.from = p.getString("from", "");
  c.pass = p.getString("pass", "");
  c.host = p.getString("host", "smtp.gmail.com");
  c.port = p.getUShort("port", 465);
  p.end();
  return c;
}

static void saveCfg(const MailCfg &c) {
  Preferences p;
  p.begin("mail", false);
  p.putString("from", c.from);
  p.putString("pass", c.pass);
  p.putString("host", c.host);
  p.putUShort("port", c.port);
  p.end();
}

static String recipientFor(int slot) {
  Preferences p;
  p.begin("mail", true);
  String s = p.getString((String("to") + slot).c_str(), "");
  p.end();
  return s;
}

static void saveRecipient(int slot, const String &to) {
  Preferences p;
  p.begin("mail", false);
  p.putString((String("to") + slot).c_str(), to);
  p.end();
}

// ---------------------------------------------------------------- SMTP ----
static String b64(const String &in) {
  static const char *T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  String out;
  const uint8_t *d = (const uint8_t *)in.c_str();
  int n = in.length();
  for (int i = 0; i < n; i += 3) {
    uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
    out += T[(v >> 18) & 63];
    out += T[(v >> 12) & 63];
    out += i + 1 < n ? T[(v >> 6) & 63] : '=';
    out += i + 2 < n ? T[v & 63] : '=';
  }
  return out;
}

// Read one SMTP reply (all continuation lines); returns the 3-digit code.
static int smtpReply(WiFiClientSecure &c, String &last) {
  uint32_t t0 = millis();
  while (millis() - t0 < 15000) {
    if (!c.available()) { if (!c.connected()) break; delay(10); continue; }
    String line = c.readStringUntil('\n');
    line.trim();
    last = line;
    if (line.length() >= 4 && line[3] == '-') continue;   // more lines follow
    return line.substring(0, 3).toInt();
  }
  last = "no reply from server";
  return 0;
}

static bool smtpCmd(WiFiClientSecure &c, const String &cmd, int want, String &err) {
  if (cmd.length()) { c.print(cmd); c.print("\r\n"); }
  String last;
  int code = smtpReply(c, last);
  if (code / 100 != want / 100) { err = last; return false; }
  return true;
}

static bool wifiUp(uint32_t timeoutMs) {
  Preferences p;
  p.begin("wifi", true);
  String ssid = p.getString("ssid", DEFAULT_WIFI_SSID);
  String pass = p.getString("pass", DEFAULT_WIFI_PASS);
  p.end();
  if (ssid.length() == 0) return false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(100);
  return WiFi.status() == WL_CONNECTED;
}

static void wifiDown() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// Sends a plain-text email. Returns "" on success, otherwise what went wrong.
static String sendMail(const MailCfg &cfg, const String &to, const String &subject, const String &body) {
  if (!wifiUp(15000)) { wifiDown(); return "Could not join WiFi. Set it up in SETUP, WIFI."; }
  String err;
  {
    WiFiClientSecure c;
    c.setInsecure();   // no certificate store on the device; the link is still encrypted
    c.setTimeout(15);
    if (!c.connect(cfg.host.c_str(), cfg.port)) {
      err = "Could not reach " + cfg.host + ".";
    } else {
      String user = cfg.from;
      String pass = cfg.pass;
      pass.replace(" ", "");   // Google shows app passwords in groups of four
      bool ok = smtpCmd(c, "", 220, err) &&
                smtpCmd(c, "EHLO oracle", 250, err) &&
                smtpCmd(c, "AUTH LOGIN", 334, err) &&
                smtpCmd(c, b64(user), 334, err) &&
                smtpCmd(c, b64(pass), 235, err) &&
                smtpCmd(c, "MAIL FROM:<" + cfg.from + ">", 250, err) &&
                smtpCmd(c, "RCPT TO:<" + to + ">", 250, err) &&
                smtpCmd(c, "DATA", 354, err);
      if (ok) {
        c.print("From: The Oracle <" + cfg.from + ">\r\n");
        c.print("To: <" + to + ">\r\n");
        c.print("Subject: " + subject + "\r\n");
        c.print("MIME-Version: 1.0\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n");
        // Body with CRLF line ends and dot-stuffing.
        int start = 0;
        while (start <= (int)body.length()) {
          int nl = body.indexOf('\n', start);
          if (nl < 0) nl = body.length();
          String line = body.substring(start, nl);
          if (line.startsWith(".")) c.print(".");
          c.print(line);
          c.print("\r\n");
          start = nl + 1;
        }
        ok = smtpCmd(c, ".", 250, err);
        smtpCmd(c, "QUIT", 221, err);
      }
      if (!ok && err.startsWith("535")) err = "The server refused the login. Check the address and app password.";
      if (ok) err = "";
      c.stop();
    }
  }
  wifiDown();
  return err;
}

// ------------------------------------------------------------- report ----
// Turn Oracle speech markup into plain text: ^gold^ -> text, | -> paragraph.
static String plain(String s) {
  s.replace("^", "");
  s.replace("|", "\n\n");
  return s;
}

static String degStr(double lon) {
  int d = (int)lon % 30, m = (int)((lon - floor(lon)) * 60);
  char buf[24];
  snprintf(buf, sizeof(buf), "%2d deg %02d' %s", d, m, SIGN_NAMES[signOf(lon)]);
  return buf;
}

static String placements(const Chart &n) {
  String s = "PLACEMENTS\n";
  for (int b = 0; b < NUM_BODIES; b++) {
    String line = String(BODY_NAMES[b]);
    while (line.length() < 10) line += ' ';
    line += degStr(n.body[b].lon);
    if (n.hasAngles) line += String("   house ") + ((int)(norm360(n.body[b].lon - n.asc) / 30) + 1);
    if (n.body[b].retro) line += "  (R)";
    s += line + "\n";
  }
  if (n.hasAngles) {
    s += "Ascendant " + degStr(n.asc) + "\n";
    s += "Midheaven " + degStr(n.mc) + "\n";
    s += "(Equal houses from the Ascendant.)\n";
  }
  return s;
}

static String report(const Chart &natal, const Chart &now, bool clockOk) {
  String s;
  s.reserve(9000);
  char buf[96];
  String name = profile.name[0] ? String(profile.name) : String("Seeker");
  s += "THE ORACLE - a reading for " + name + "\n";
  snprintf(buf, sizeof(buf), "Born %04d-%02d-%02d", profile.year, profile.month, profile.day);
  s += buf;
  if (profile.timeKnown) { snprintf(buf, sizeof(buf), " at %02d:%02d (UTC%+.1f)", profile.hour, profile.minute, profile.birthTz); s += buf; }
  if (profile.placeKnown) {
    if (profile.birthPlace[0]) s += String(" in ") + profile.birthPlace;
    snprintf(buf, sizeof(buf), " (%.2f, %.2f)", profile.lat, profile.lon); s += buf;
  }
  s += "\n\n";
  s += placements(natal) + "\n";
  if (clockOk) {
    int y, mo, d, h, mi, wd;
    localNow(y, mo, d, h, mi, wd);
    snprintf(buf, sizeof(buf), "TODAY'S READING (%04d-%02d-%02d)\n", y, mo, d);
    s += buf;
    s += plain(dailyReading(natal, now)) + "\n\n";
    s += "TODAY'S TAROT CARD\n" + tarotTodayText() + "\n\n";
  }
  s += "YOUR BIRTH CHART\n" + plain(chartBreakdown(natal)) + "\n\n";
  s += "-- sent by The Oracle\n";
  return s;
}

// ------------------------------------------------------------------ UI ----
static bool editText(const char *prompt, String &v, int maxLen) {
  String t = v;
  if (!keyboardInput(prompt, t, maxLen, "CANCEL")) return false;
  t.trim();
  v = t;
  return true;
}

static void testEmail(MailCfg &cfg) {
  if (!cfg.from.length() || !cfg.pass.length()) {
    oracleScreen();
    speak("First tell me ^your email address^ and ^app password^.");
    return;
  }
  oracleScreen();
  setMood(MOOD_MYSTIC);
  speak("Sending you a test letter through the ether...");
  String err = sendMail(cfg, cfg.from, "The Oracle: test email", "If you can read this, the Oracle can send you its readings.\n");
  setMood(err.length() ? MOOD_SURPRISED : MOOD_HAPPY);
  speak(err.length() ? "It did not arrive. " + err : String("Done. Check your inbox, it is from ^") + cfg.from + "^.");
  setMood(MOOD_NORMAL);
}

void emailSettings() {
  MailCfg cfg = loadCfg();
  bool first = true;
  while (true) {
    if (first && !cfg.from.length()) {
      oracleScreen();
      speak("To send email I need an account to send from. With ^Gmail^, turn on 2-step verification, "
            "then create an app password at myaccount.google.com/apppasswords and type its 16 letters here.");
    }
    first = false;
    String a = "FROM: " + (cfg.from.length() ? cfg.from : String("(not set)"));
    String b = String("APP PASSWORD: ") + (cfg.pass.length() ? "****" : "(not set)");
    String c = "SERVER: " + cfg.host + ":" + cfg.port;
    const char *opts[] = {a.c_str(), b.c_str(), c.c_str(), "SEND TEST EMAIL", "BACK"};
    keepCase = true;
    int k = menuList("EMAIL", opts, 5);
    keepCase = false;
    if (k == 0) {
      if (editText("Your email address", cfg.from, 64)) saveCfg(cfg);
    } else if (k == 1) {
      String p = "";
      if (editText("App password", p, 32)) { cfg.pass = p; saveCfg(cfg); }
    } else if (k == 2) {
      String h = cfg.host;
      if (editText("SMTP server (SSL)", h, 48) && h.length()) {
        String port = String(cfg.port);
        if (keypadInput("Port", "Gmail 465", port, false, false, "CANCEL") && port.toInt() > 0) {
          cfg.host = h;
          cfg.port = port.toInt();
          saveCfg(cfg);
        }
      }
    } else if (k == 3) {
      testEmail(cfg);
    } else return;
  }
}

void emailReading(const Chart &natal, const Chart &now, bool clockOk) {
  MailCfg cfg = loadCfg();
  if (!cfg.from.length() || !cfg.pass.length()) {
    oracleScreen();
    speak("I have no way to send letters yet. Let us set up email first.");
    emailSettings();
    cfg = loadCfg();
    if (!cfg.from.length() || !cfg.pass.length()) return;
  }
  int slot = activePerson();
  String to = recipientFor(slot);
  if (!to.length()) to = cfg.from;
  while (true) {
    oracleScreen();
    static const char *const OPTS[4] = {"SEND", "OTHER", "SETUP", "CANCEL"};
    int c = ask(String("Email it to ^") + to + "^?", OPTS, 4);
    if (c == 3) return;
    if (c == 2) { emailSettings(); cfg = loadCfg(); if (!cfg.from.length() || !cfg.pass.length()) return; continue; }
    if (c == 1) {
      String t = to;
      if (editText("Send to which address?", t, 64) && t.indexOf('@') > 0) { to = t; saveRecipient(slot, to); }
      continue;
    }
    break;
  }
  oracleScreen();
  setMood(MOOD_MYSTIC);
  speak("Writing it all down for you...");
  String name = profile.name[0] ? String(profile.name) : String("you");
  String err = sendMail(cfg, to, "Your Oracle reading, " + name, report(natal, now, clockOk));
  setMood(err.length() ? MOOD_SURPRISED : MOOD_HAPPY);
  speak(err.length() ? "The letter did not go. " + err : "Sent. Your chart and reading are on their way.");
  setMood(MOOD_NORMAL);
}
