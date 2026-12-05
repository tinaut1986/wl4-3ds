#ifndef WL4_3DS_AUDIO_3DS_H
#define WL4_3DS_AUDIO_3DS_H

#include <stdbool.h>

// Sound through NDSP (audio_3ds.c).

// Starts NDSP; false (and silence) when the DSP firmware is missing.
bool Audio3dsInit(void);
// Queues the samples the frame just run produced. Call once per game frame.
void Audio3dsFrame(void);
bool Audio3dsActive(void);
unsigned long Audio3dsDropped(void);
void Audio3dsExit(void);

#endif  // WL4_3DS_AUDIO_3DS_H
