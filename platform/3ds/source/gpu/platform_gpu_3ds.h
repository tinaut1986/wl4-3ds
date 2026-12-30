#pragma once
/* The top-screen presenter (present_3ds.c), as the imported renderer calls it. */
#include <stdbool.h>
#include <stdint.h>

/* Starts the citro3d frame the renderer draws into. False when the GPU is still busy. */
bool PlatformGpu3DS_BeginCustomTop(void);
/* The GPU starts on the commands written so far, before the end of the frame. */
void PlatformGpu3DS_StartEarly(void);
/* The renderer's debug readback; not supported here (returns false). */
bool PlatformGpu3DS_QueueRgba5551Readback(void* texture, uint16_t* pixels);
