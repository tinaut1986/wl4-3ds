#ifndef PORT_BENCH_H
#define PORT_BENCH_H

// The frame rate bench: goes through every room of the levels on its own, so that the frontend
// can time each one (the 3DS: SITE BENCH, platform/3ds/source/bench_3ds.c) or check that it runs
// (the PC: --bench). For each room: enter it, let it settle, stand still, then sweep the camera
// over the room. Deterministic: the same rooms, the same path, each time.
//
// It rewrites the game's state and does not put it back: the caller suspends the save file
// first (PortSaveSuspend) and starts the game again afterwards.

enum PortBenchPhase {
    PORT_BENCH_IDLE,    // not running, or finished
    PORT_BENCH_ENTER,   // the room loads and fades in; not to be timed
    PORT_BENCH_SETTLE,  // the first frames after that; not to be timed
    PORT_BENCH_STAND,   // Wario stands at the room's door, the game's own logic for him running
    PORT_BENCH_SWEEP,   // Wario is carried across the room, back and forth and top to bottom
};

struct PortBenchRoom {
    int passage, stage, room, door;
    int width, height;  // in 16-pixel blocks, once the room is loaded
};

// stageId < 0: every level, bosses included. escape: with the frog switch pressed (the timer,
// the music, the background's ripple and its colours). Returns the number of rooms, 0 for none.
unsigned int PortBenchStart(int stageId, int escape);
void PortBenchStop(void);

// Before each PortFrameRun(). Returns the phase the next frame belongs to.
enum PortBenchPhase PortBenchStep(void);

// The room of the current phase, its place in the list and how many there are.
const struct PortBenchRoom *PortBenchCurrent(unsigned int *index, unsigned int *count);
// Nonzero when the room before the current one (the last one, once finished) was left before its
// time (Wario defeated or taken through a door) or never started: what was timed is not all of it.
int PortBenchCutShort(void);

#endif  // PORT_BENCH_H
