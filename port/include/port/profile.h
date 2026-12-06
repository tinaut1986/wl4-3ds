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
    PORT_PROFILE_COUNT
};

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
