#ifndef WL4_3DS_BENCH_3DS_H
#define WL4_3DS_BENCH_3DS_H

#include <stdbool.h>

#include "drops_3ds.h"

// The frame rate bench (bench_3ds.c): goes through every room of the levels by itself
// (port/bench.h) and times the frames of each, into debug/bench.csv. Started by SITE BENCH. The
// save file is written and closed first, and nothing the bench does reaches it; the game must be
// restarted afterwards (SITE RESTART).

struct Bench3dsOptions {
    int stageId;    // -1: every level
    bool fullView;  // the levels at 400x240
    bool stereo;    // both eyes, as with the 3D slider up
    bool escape;    // with the frog switch pressed
    bool shots;     // a picture of each room, in the middle of its sweep
    bool fast;      // New 3DS: 804 MHz and the L2 cache even with no-speedup.flag, until the game restarts
};

// "<stage id|ALL> [FV] [3D] [ESCAPE] [SHOTS] [FAST]", as SITE BENCH and bench.txt take it.
void Bench3dsParse(const char *text, struct Bench3dsOptions *options);
// Main thread, between two frames. The reply line of the SITE command goes to `reply`.
void Bench3dsStart(const struct Bench3dsOptions *options, char *reply, unsigned cap);
void Bench3dsStop(void);
bool Bench3dsActive(void);
// Any thread: one line on how far it is.
void Bench3dsStatus(char *reply, unsigned cap);

// Before the game's step (it also starts the bench once, ten seconds in, when the data folder has a
// bench.txt with the options; the file is removed first, so the next start is a normal one), and after the pass, with its times.
void Bench3dsBefore(void);
void Bench3dsAfter(const struct Drops3dsFrame *frame);

#endif  // WL4_3DS_BENCH_3DS_H
