#ifndef GUARD_PORT_PROFILE_H
#define GUARD_PORT_PROFILE_H

// Where a frame's time goes, by part, on the 3DS (SITE STATE in platform/3ds). Elsewhere the
// macros expand to nothing.

#include <stdint.h>

enum PortProfileSlot {
    PORT_PROFILE_SOUND_MAIN,  // the m4a mixer (SoundMain)
    PORT_PROFILE_APU,         // the sound hardware model (unused: timing each of its ~460 runs a frame cost too much)
    PORT_PROFILE_HBLANK,      // the per-line handler (unused, likewise)
    PORT_PROFILE_VIDEO_BUILD, // 3DS: the renderer's preflight and commit (the GPU commands)
    PORT_PROFILE_VIDEO_DRAW,  // 3DS: the top screen's quad
    PORT_PROFILE_VIDEO_BOTTOM,// 3DS: the bottom screen
    PORT_PROFILE_GAME_LOGIC,  // the game coroutine, from resume to its next halt (with its interrupts)
    PORT_PROFILE_COUNT
};

// Measuring by taking a part away (SITE PERF on the 3DS): each bit skips a piece of the frame's
// work, which breaks the game's sound or picture; for measuring only. 0 normally.
enum {
    PORT_PERF_SKIP_APU = 1,     // the sound hardware model during the line advance
    PORT_PERF_SKIP_HBLANK = 2,  // the per-line handler (the renderer's line recording)
    PORT_PERF_SKIP_DMA = 4,     // HBlank and VBlank timed DMA
};
extern unsigned int gPortPerfSkip;

#ifdef WL4_3DS
uint64_t PortProfileTicks(void);
void PortProfileAdd(enum PortProfileSlot slot, uint64_t ticks);
#define PORT_PROFILE_BEGIN(var) uint64_t var = PortProfileTicks()
#define PORT_PROFILE_END(slot, var) PortProfileAdd((slot), PortProfileTicks() - (var))
#else
#define PORT_PROFILE_BEGIN(var) ((void)0)
#define PORT_PROFILE_END(slot, var) ((void)0)
#endif

#endif  // GUARD_PORT_PROFILE_H
