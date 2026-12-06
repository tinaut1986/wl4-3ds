#ifndef WL4_3DS_DROPS_3DS_H
#define WL4_3DS_DROPS_3DS_H

#include <stdbool.h>
#include <stdint.h>

// The frame drop log (drops_3ds.c): each second in which the game fell behind, a frame came late
// or a frame was not drawn, with where the game was and what the slowest frame spent its time on.
// Kept in memory (an SD write in the middle of play would make its own drop): SITE DROPS and the
// game's exit write it to debug/drops.txt.

// Times of one main-loop pass, in CPU ticks; gap is from the previous pass's start to this one's.
struct Drops3dsFrame {
    uint64_t input, game, video, wait, audio, save, gap;
};

// Once a pass, after the save step.
void Drops3dsFrame(const struct Drops3dsFrame *frame);
// Once a second: the game steps run and frames drawn in it. Ends the second.
void Drops3dsSecond(unsigned steps, unsigned shown);
// Writes the kept seconds, oldest first. Returns how many, -1 when the file cannot be written.
int Drops3dsWrite(const char *path);

#endif  // WL4_3DS_DROPS_3DS_H
