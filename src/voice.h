// The Oracle's recorded voice: clips from oracle.vox on the SD card, played through the
// CYD's speaker socket. Without a card (or on the SuperMini S3) everything here is silent
// and voiceOn() is false.
#pragma once
#include <Arduino.h>

struct VoiceClip { uint32_t offset, samples; uint16_t pauseMs; };

enum VoiceState { VOICE_READY, VOICE_NO_CARD, VOICE_NO_FILE, VOICE_BAD_FILE, VOICE_UNSUPPORTED };
#define VOICE_VOLUME_MAX 10

void voiceBegin();                 // mounts the card; call again to look for it once more
VoiceState voiceState();
String voiceName();                // e.g. "Irish man, Dublin"

bool voiceOn();                    // ready and switched on
bool voiceEnabled();
void voiceEnable(bool on);
int voiceVolume();                 // 1..VOICE_VOLUME_MAX
void voiceSetVolume(int v);
void voiceSaveSettings();

// Queues the recording of one sentence. `who` is the person's name: if it was not recorded,
// "seeker" is spoken instead. Returns the length in ms, or 0 if there is no recording.
uint32_t voiceSay(const String &sentence, const char *who);
void voiceSayAll(const String &text, const char *who);
bool voiceBusy();                  // speaking, or about to
void voiceStop();
float voiceLevel();                // loudness right now, 0..1, for the mouth
