#ifndef GUARD_PORT_SAVE_STATE_H
#define GUARD_PORT_SAVE_STATE_H

#include <stddef.h>
#include <stdint.h>

// Save states: a snapshot of the running game that a later run, of this build or another one,
// can go back to.
//
// What makes a state independent of the build: everything the game keeps is in GBA memory at
// fixed addresses (the 3DS block in include/gba/gba_hw.h is at constant addresses too), ROM
// data is read at its ROM address, and function pointers in GBA memory hold GBA addresses
// (include/gba/gba_ptr.h). The one native thing left, the game's stack, is empty where a state
// is taken: between two steps of AgbMain's main loop, while it halts for VBlank. A loaded state
// starts a new game coroutine that goes straight back into that halt (src/main.c).
//
// The port's own device state (the display line, DMA, the sound chip, functions copied to RAM,
// Full View's OAM notes) is written field by field, so a change of struct layout does not
// matter. SRAM is part of a state, as in emulators and the owner's other ports: the game keeps a
// working copy of it in EWRAM, and the two must agree. Loading a state therefore puts its save
// back as well, and the frontend writes it to the save file as it does any change.
//
// File format, little-endian: the 8 bytes "WL4STATE", a u32 format version, then chunks, each a
// 4-character tag, a u32 size and that many bytes, up to an "END " chunk. A reader skips the
// chunks it does not know, and fields are only ever appended to a chunk, so a reader takes what
// is there and leaves the rest at defaults. Frontends add their own chunks (a thumbnail, say).

#define PORT_STATE_VERSION 1u

// Appended to a state by a frontend: a chunk with any tag but the port's own (INFO, MEM ,
// IO  , FRAM, AUDI, RAMF, VIEW, END ).
struct PortStateChunk {
    char tag[4];
    const void *data;
    size_t size;
};

// What INFO holds, for a list of states.
struct PortStateInfo {
    uint32_t version;
    char romMd5[33];
    char build[33];   // the version string of the build that saved it
    uint32_t frames;  // PortFrameCount() then
    uint32_t steps;   // PortFrameSteps() then
    int16_t mainMode, subMode;  // gMainGameMode, gSubGameMode
    uint8_t passage, level;     // gCurrentRoomHeaderPassage..., when in a level (see save_state.c)
    uint64_t time;              // seconds since 1970, from the frontend; 0 if unknown
};

// Whether a state can be taken now: the game is halted in its main loop, waiting for VBlank.
// It is, after PortFrameRun() returns, nearly always; not in the middle of some transitions.
int PortStateCanSave(void);

// Writes a state to a new malloc'd buffer. extra (count of them) are appended; build is the
// frontend's version string and time the wall clock, both only for display. Returns nonzero
// when no state can be taken now or memory runs out.
int PortStateSave(uint8_t **data, size_t *size, const char *build, uint64_t time,
                  const struct PortStateChunk *extra, unsigned int count);

// Checks a state and, only if it is valid, puts the game in it. The next PortFrameRun()
// continues from there. On failure the game is unchanged and error says why.
int PortStateLoad(const uint8_t *data, size_t size, char *error, size_t errorSize);

// Reads INFO from a state, without loading it. Returns nonzero if it is not a state.
int PortStateReadInfo(const uint8_t *data, size_t size, struct PortStateInfo *info);

// Finds a chunk; returns nonzero if there is none.
int PortStateFindChunk(const uint8_t *data, size_t size, const char tag[4], const uint8_t **chunk,
                       size_t *chunkSize);

// --- For the modules whose state goes in a state -------------------------------------------

// Writes values to a chunk, or reads them back: the same function does both, so the two cannot
// drift apart. Reading past the end of a chunk (one an older build wrote) leaves the value as it
// is and sets short.
struct PortStateIo {
    int saving;
    uint8_t *data;
    size_t size, pos, capacity;
    int failed;  // out of memory while saving
    int shortRead;
};

void PortStateBytes(struct PortStateIo *io, void *p, size_t n);
void PortStateU8(struct PortStateIo *io, uint8_t *v);
void PortStateU16(struct PortStateIo *io, uint16_t *v);
void PortStateU32(struct PortStateIo *io, uint32_t *v);
void PortStateS8(struct PortStateIo *io, int8_t *v);
void PortStateS16(struct PortStateIo *io, int16_t *v);
void PortStateS32(struct PortStateIo *io, int32_t *v);
void PortStateInt(struct PortStateIo *io, int *v);            // as a signed 32-bit value
void PortStateUInt(struct PortStateIo *io, unsigned int *v);  // as an unsigned 32-bit value
void PortStateSize(struct PortStateIo *io, size_t *v);        // as an unsigned 32-bit value

// Each module's part (in its own file). On loading, each is called after GBA memory is back.
void PortFrameStateSync(struct PortStateIo *io);    // FRAM, port/src/frame.c
void PortIoStateSync(struct PortStateIo *io);       // IO  , port/src/gba_io.c
void PortAudioStateSync(struct PortStateIo *io);    // AUDI, port/src/audio.c
void PortRamFunctionsStateSync(struct PortStateIo *io);  // RAMF, port/src/gba_functions.c
void PortViewStateSync(struct PortStateIo *io);     // VIEW, port/src/view.c
// Full View's streamed room layers are drawn again on the next frame.
void PortWideRoomStateReset(void);  // port/src/wide_room.c

#endif  // GUARD_PORT_SAVE_STATE_H
