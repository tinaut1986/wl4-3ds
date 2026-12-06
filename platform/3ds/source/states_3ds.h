#pragma once
// Save states on the SD card (port/include/port/save_state.h has what a state holds), as in the
// Metroid: Zero Mission and Minish Cap ports: an open-ended list, each state in its own file
// states/state-<id>.wl4s in the data folder, with a picture of the top screen. The ids start at
// 1 and are not reused while the file exists; the list shows the newest first.
//
// A state does not depend on the build that wrote it: any later build loads it (the format is
// versioned and only ever extended), so states survive updates.
//
// Everything that touches the SD card is a job: the bottom screen asks for it, and main runs it
// between frames a couple of frames later, once the screen shows the wait message. One job at a
// time; a request while one is pending is ignored.

#include <stdbool.h>
#include <stdint.h>

#include "port/save_state.h"

#define STATES3DS_THUMB_W 200
#define STATES3DS_THUMB_H 120

enum States3dsJob {
    STATES3DS_JOB_NONE,
    STATES3DS_JOB_SCAN,
    STATES3DS_JOB_SAVE,       // a new state
    STATES3DS_JOB_OVERWRITE,  // the same id, new contents
    STATES3DS_JOB_LOAD,
    STATES3DS_JOB_DELETE,
    STATES3DS_JOB_THUMB,      // read a state's picture
};

struct States3dsEntry {
    uint32_t id;
    struct PortStateInfo info;
    bool loadable;  // the same ROM and a format this build reads
    bool hasThumb;
};

// Whether the game is at a point where a state can be taken (PortStateCanSave).
bool States3dsCanSave(void);

void States3dsRequestScan(void);
void States3dsRequestSave(void);
void States3dsRequestOverwrite(uint32_t id);
void States3dsRequestLoad(uint32_t id);
void States3dsRequestDelete(uint32_t id);
void States3dsRequestThumb(uint32_t id);

// Main thread, once a frame between two PortFrameRun()s: runs the job that is due.
void States3dsService(void);

enum States3dsJob States3dsCurrentJob(void);
bool States3dsScanned(void);
int States3dsCount(void);
// The i-th state, newest first; false past the end.
bool States3dsAt(int i, struct States3dsEntry *out);
// The picture the last THUMB job read, once (NULL otherwise), and the state it belongs to.
const uint16_t *States3dsTakeThumb(uint32_t *id);
// The result of the last job ("STATE 3 SAVED"), and the UiFrame() it came at.
const char *States3dsMessage(uint32_t *frame);

// For the FTP remote control (debug_link_3ds.h): run a save or load now, on the main thread
// between frames. The reply is a whole FTP line.
void States3dsSaveNow(char *reply, unsigned cap);
void States3dsLoadNow(uint32_t id, char *reply, unsigned cap);
void States3dsList(char *reply, unsigned cap);
