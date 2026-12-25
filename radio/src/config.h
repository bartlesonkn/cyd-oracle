#pragma once
// ---------- Board wiring (ESP32-2432S028) ----------
#define TOUCH_CS   33
#define TOUCH_IRQ  36
#define TOUCH_MOSI 32
#define TOUCH_MISO 39
#define TOUCH_CLK  25   // also DAC channel 1, so audio may only use channel 2 (GPIO26)

#define LED_R 4      // RGB LED, active LOW
#define LED_G 16
#define LED_B 17

// If your picture is upside down, use 3 / 2 instead.
#define ROT_LANDSCAPE 1
#define ROT_PORTRAIT  0

// You normally pick a network on the device (MENU > WIFI SETUP).
#define DEFAULT_WIFI_SSID ""
#define DEFAULT_WIFI_PASS ""

// ---------- Sound ----------
// The CYD amplifier multiplies the DAC signal by about 14.5, so only a small part of
// the DAC range is usable. 0.20 is roughly where the amplifier starts to clip, and
// 0.12 is roughly 0.5 W of continuous tone into 8 ohms.
#define MAX_GAIN     0.20f
#define VOLUME_STEPS 20      // 2 dB per step, step 0 is mute
#define VOLUME_DEFAULT 11
#define VOLUME_RED   18      // steps from here up are drawn red (too much for a 0.5 W speaker)
