// The Oracle: a pixel-art face (eyes + mouth) on black, an 8-bit dialog box
// that types text while the mouth moves, and the 8-bit input widgets.
#pragma once
#include <Arduino.h>

enum Mood { MOOD_NORMAL, MOOD_MYSTIC, MOOD_HAPPY, MOOD_SURPRISED };

// ---- Customisable look (SETUP > ORACLE STYLE) ----
enum Expression { EXPR_SERENE, EXPR_CHEERFUL, EXPR_MYSTERIOUS, EXPR_STERN, EXPR_COUNT };
enum EyeStyle   { EYES_ROUND, EYES_ALMOND, EYES_CAT, EYES_ORB, EYES_PIXEL,
                  EYES_ANIME, EYES_HEART, EYES_STAR, EYES_DIAMOND, EYES_ARC, EYES_COUNT };
enum MouthStyle { MOUTH_SMILE, MOUTH_LINE, MOUTH_GRIN, MOUTH_NONE,
                  MOUTH_SMIRK, MOUTH_CAT, MOUTH_FANGS, MOUTH_TONGUE, MOUTH_O, MOUTH_TEETH, MOUTH_COUNT };
#define IRIS_COUNT 12
#define GLOW_COUNT 12
#define THEME_COUNT 10
#define SPEED_COUNT 3

struct OracleStyle {
  uint8_t expression = EXPR_SERENE;
  uint8_t eyes = EYES_ROUND;
  uint8_t mouth = MOUTH_SMILE;
  uint8_t iris = 0;       // eye colour
  uint8_t glow = 0;       // glow colour (also the RGB LED)
  uint8_t theme = 0;      // UI colours
  uint8_t caps = 1;       // 1 = ALL CAPS 8-bit text, 0 = mixed case
  uint8_t speed = 1;      // text speed: slow / normal / fast
};
extern OracleStyle style;
void loadStyle();
void saveStyle();
void applyTheme();
void styleScreen();      // the customisation screen

// UI colours (RGB565), set by the theme
extern uint16_t uiAccent, uiDim, uiHighlight, uiText;
#define COL_GOLD    uiHighlight
#define COL_VIOLET  uiAccent
#define COL_DIMVIO  uiDim
#define COL_TEXT    uiText
#define COL_DIMTEXT 0x8410

void oracleBegin();
void oracleScreen();                 // clear to the face + empty dialog box
void faceTick();                     // animate the face (call often)
void setMood(Mood m);
void faceLook(int dx, int dy);       // force a gaze direction (-1..1 each)

// Speak text in the dialog box, page by page, aloud if the recordings are there (voice.h).
// Tap = next page, long-press = skip to the end. '^' toggles gold highlight, '\n' = new line,
// '|' forces a new page.
void speak(const String &text);

// Type a short prompt (max ~2 lines) and offer up to 4 buttons in the dialog.
int ask(const String &prompt, const char *const *options, int n, bool aloud = true);

void voiceScreen();   // sound on/off, volume, and what to do if the recordings are missing

// Full-screen list menu (up to 6 entries). Returns chosen index.
int menuList(const char *title, const char *const *options, int n);

// Numeric keypad. Returns false if the user pressed the skip button.
bool keypadInput(const String &prompt, const String &hint, String &value,
                 bool allowNeg, bool allowDot, const char *skipLabel = nullptr);

// QWERTY keyboard. Returns false if skipped/cancelled.
bool keyboardInput(const String &prompt, String &value, int maxLen,
                   const char *skipLabel = nullptr);

// 8-bit text helpers (font 1 scaled up). Text follows the ALL CAPS setting
// unless keepCase is true (keyboard keys and typed text).
extern bool keepCase;
void text8(const String &s, int x, int y, uint16_t fg, int size = 2, uint16_t bg = 0);
void text8c(const String &s, int cx, int y, uint16_t fg, int size = 2, uint16_t bg = 0);
void button8(int x, int y, int w, int h, const char *label, bool pressed = false,
             uint16_t border = COL_VIOLET);
