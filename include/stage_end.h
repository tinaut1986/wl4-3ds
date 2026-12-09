#ifndef STAGE_END_H
#define STAGE_END_H

#include "types.h"

typedef s32 (*StageEndUpdateFunc)(void);

s32 UpdateStageExitSequence(void);
s32 UpdateStageEndSequence(void);

extern StageEndUpdateFunc sStageEndUpdateFunctions[];

#ifdef PORTABLE
// Full View: the boss door's zoom on the room's own layers (src/stage_end.c); 0 without it.
int PortStageEndWideZoom(void);
#endif

#endif  // STAGE_END_H
