#ifndef WL4_3DS_BOTTOM_3DS_H
#define WL4_3DS_BOTTOM_3DS_H

#include <stdbool.h>
#include <stdint.h>

// The bottom screen while the game runs (docs/PLAN.md P6.1), drawn by the GPU with citro2d in
// the same frame as the top screen. Three tabs, chosen by touch:
//   LEVEL    the level being played: its treasures (jewel pieces, CD, Keyzer), hearts and coins,
//            and what the passage's other levels hold
//   OPTIONS  Full View and the picture size, kept in settings.cfg (settings_3ds.h)
//   DEBUG    what the text console showed: frames, fps, I/O traps, the renderer's and sound's
//            counters, the FTP server, the last log lines
// Before it starts (no ROM, a bad ROM) and on a crash, the text console has the screen.

// After Video3dsInit: takes the bottom screen from the text console. False if it cannot (the
// console then stays).
bool Bottom3dsInit(void);
bool Bottom3dsActive(void);
// Main thread, once a frame: taps on the tabs and buttons.
void Bottom3dsInput(uint32_t down, uint32_t held);
// Main thread, once a second: the counters the DEBUG tab shows that main measures.
void Bottom3dsSetRates(unsigned fps, unsigned long trapsPerFrame);
// Main thread: a line of the log, for the DEBUG tab (Os3dsLog sends them here).
void Bottom3dsLogLine(const char *line);
// video_3ds.c, inside the frame (between C3D_FrameBegin and C3D_FrameEnd): draws the screen if
// anything on it changed.
void Bottom3dsDraw(void);

#endif  // WL4_3DS_BOTTOM_3DS_H
