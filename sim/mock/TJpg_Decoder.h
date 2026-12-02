#pragma once
#include "Arduino.h"
// Simulator stand-in: decodes nothing, paints a placeholder via the callback.
typedef bool (*SketchCallback)(int16_t, int16_t, uint16_t, uint16_t, uint16_t *);
class TJpg_Decoder {
  SketchCallback cb = nullptr;
 public:
  void setJpgScale(int) {}
  void setCallback(SketchCallback c) { cb = c; }
  int drawJpg(int x, int y, const uint8_t *, uint32_t);
};
extern TJpg_Decoder TJpgDec;
