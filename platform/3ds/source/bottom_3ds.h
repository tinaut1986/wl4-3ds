#ifndef WL4_3DS_BOTTOM_3DS_H
#define WL4_3DS_BOTTOM_3DS_H

#include <stdbool.h>
#include <stdint.h>

// The bottom screen while the game runs (docs/PLAN.md P6.1), drawn by the GPU with citro2d in
// the same frame as the top screen, in the look of the other ports (ui_kit_3ds.h). Four tabs in
// an icon bar with the clock and battery, chosen by touch:
//   STATUS   Wario: hearts, the heart gauge, coins, the escape timer; the level being played and
//            the treasures found so far (jewel pieces, CD, Keyzer); score, difficulty, PAUSE
//   MAP      the six passages as buttons; the chosen one's levels with what the save holds
//   OPTIONS  Full View and the picture size, kept in settings.cfg (settings_3ds.h)
//   DEBUG    fps, I/O traps, the renderer's and sound's counters, the FTP server, the last log
//            lines, and a SCREENSHOT button
// Before it starts (no ROM, a bad ROM) and on a crash, the text console has the screen.

// After Video3dsInit: takes the bottom screen from the text console. False if it cannot (the
// console then stays).
bool Bottom3dsInit(void);
bool Bottom3dsActive(void);
// Main thread, once a frame: taps on the tabs and buttons. Adds the keys a button presses for
// the game (PAUSE holds START for a few frames) to *held.
void Bottom3dsInput(uint32_t down, uint32_t *held);
// A tap at (x, y), as the touch screen gives it (Bottom3dsInput, or SITE TOUCH).
void Bottom3dsTap(int x, int y);
// Main thread, once a second: the counters the DEBUG tab shows that main measures.
void Bottom3dsSetRates(unsigned fps, unsigned shown, unsigned long trapsPerFrame);
// Main thread: a line of the log, for the DEBUG tab (Os3dsLog sends them here).
void Bottom3dsLogLine(const char *line);
// video_3ds.c, inside the frame (between C3D_FrameBegin and C3D_FrameEnd): draws the screen if
// anything on it changed.
void Bottom3dsDraw(void);

#endif  // WL4_3DS_BOTTOM_3DS_H
