#ifndef WL4_3DS_VIDEO_3DS_H
#define WL4_3DS_VIDEO_3DS_H

#include <stdbool.h>

// The top screen (video_3ds.c): the GPU renderer and the presenter.

enum Video3dsStyle {
    VIDEO3DS_SCALED,         // 1.5x, the full height of the screen
    VIDEO3DS_PIXEL_PERFECT,  // 1:1, centred
};

struct Video3dsStats {
    unsigned long frames;    // frames asked for
    unsigned long drawn;     // frames the GPU drew
    unsigned long failed;    // frames the renderer could not express (screen kept)
    unsigned long dropped;   // frames the GPU was too busy to start
    unsigned long skipped;   // frames not drawn (frame skip)
    unsigned long gpuFallbacks, buildUnsupported;  // the renderer's own counters
};

// Starts citro3d/citro2d and the renderer. Call after gfxInitDefault and the bottom console.
bool Video3dsInit(void);
// Draws the frame the game just finished (at VBlank) and presents it.
void Video3dsRenderFrame(void);
// A game frame that is not drawn (frame skip): the screen keeps the last picture.
void Video3dsSkipFrame(unsigned long long waitTicks);
// After each game step while frames may be skipped: folds the step's OAM into the one the next
// drawn frame uses, so a sprite the game blinks on and off is not lost in the skipped frames.
void Video3dsOamTick(void);
// Microseconds of extra work for each drawn frame (SITE SLOW): a slow scene on demand.
extern volatile unsigned gVideo3dsExtraUs;
void Video3dsSetStyle(enum Video3dsStyle style);
enum Video3dsStyle Video3dsStyle(void);
void Video3dsGetStats(struct Video3dsStats *out);
// CPU ticks spent waiting for the GPU frame since the last call (the profile in main_3ds.c).
unsigned long long Video3dsTakeWaitTicks(void);
// The part of that in the last Video3dsRenderFrame.
unsigned long long Video3dsFrameWaitTicks(void);
// Before each game step: waits for the screen's refresh unless one came since the last call.
void Video3dsPaceToScreen(void);
// The GPU's drawing time per frame since the last call, average and worst, in tenths of a ms.
void Video3dsTakeGpuTimes(unsigned *averageTenths, unsigned *worstTenths);
void Video3dsExit(void);

#endif  // WL4_3DS_VIDEO_3DS_H
