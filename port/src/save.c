#include "port/save.h"
#include "port/host_address.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "port/gba_memory.h"
#include "port/os.h"

#define SAVE_SIZE 0x8000u
#define QUIET_FRAMES 30
#define RETRY_FRAMES 300  // at most one automatic attempt per five seconds of game frames
#define SRAM ((uint8_t *)PortHostAddress(GBA_SRAM_BASE))

static char sPath[1024];
static char sError[1792];
static int sOpen;
static uint8_t sWritten[SAVE_SIZE];  // last successfully persisted SRAM
static uint32_t sSeenWords[SAVE_SIZE / 4];  // latest SRAM, including changes made during a failure
#define sSeen ((uint8_t *)sSeenWords)
static unsigned int sQuietFrames, sRetryFrames;
static int sPending;  // sSeen may differ from sWritten (saves comparing them every frame)

const char *PortSaveError(void)
{
    return sError[0] ? sError : NULL;
}

const char *PortSavePath(void)
{
    return sPath;
}

static void Recovered(void)
{
    if (sError[0])
        fprintf(stderr, "Save recovered: %s\n", sPath);
    sError[0] = 0;
    sRetryFrames = 0;
}

static int Write(void)
{
    char reason[384];
    int firstFailure = !sError[0];

    if (memcmp(sSeen, sWritten, SAVE_SIZE) == 0) {
        Recovered();
        return 0;
    }
    if (PortOsWriteFileAtomic(sPath, sSeen, SAVE_SIZE, reason, sizeof(reason))) {
        snprintf(sError, sizeof(sError),
                 "Cannot save progress to:\n%s\n\n%s\n\n"
                 "Progress is still in memory, but has not been saved to disk.\n"
                 "Check the location and permissions. Automatic retries continue while playing.",
                 sPath, reason);
        if (firstFailure)
            fprintf(stderr, "%s\n", sError);
        sRetryFrames = RETRY_FRAMES;
        return -1;
    }
    memcpy(sWritten, sSeen, SAVE_SIZE);
    Recovered();
    return 0;
}

int PortSaveOpen(const char *path)
{
    // Read into a separate buffer so a bad/partial read cannot replace pending SRAM.
    uint8_t loaded[SAVE_SIZE + 1];
    char message[1280];
    int missing;
    long n;

    if (sOpen) {
        PortOsWriteError("A save is already open. Save pending progress before opening another file.\n");
        return -1;
    }
    if (strlen(path) >= sizeof(sPath)) {
        PortOsWriteError("Cannot open the save: its path is too long. Choose a shorter save path.\n");
        return -1;
    }
    n = PortOsReadFile(path, loaded, sizeof(loaded), &missing);
    if (n < 0 && !missing) {
        snprintf(message, sizeof(message), "Cannot read the save file:\n%s\nThe file will not be overwritten.\n", path);
        PortOsWriteError(message);
        return -1;
    }
    if (n >= 0 && n != (long)SAVE_SIZE) {
        snprintf(message, sizeof(message),
                 "Cannot load the save file:\n%s\nExpected exactly 32768 bytes; read %ld%s.\n"
                 "The file will not be overwritten. Back it up before repairing it.\n",
                 path, n, n > SAVE_SIZE ? " or more" : "");
        PortOsWriteError(message);
        return -1;
    }
    if (missing)
        memset(SRAM, 0xFF, SAVE_SIZE);
    else
        memcpy(SRAM, loaded, SAVE_SIZE);
    strcpy(sPath, path);
    memcpy(sWritten, SRAM, SAVE_SIZE);
    memcpy(sSeen, SRAM, SAVE_SIZE);
    sQuietFrames = QUIET_FRAMES;
    sRetryFrames = 0;
    sPending = 0;
    sError[0] = 0;
    sOpen = 1;
    printf("Save file: %s%s\n", path, missing ? " (none yet)" : "");
    return 0;
}

// SRAM is looked at a slice a frame. The 3DS build takes eighths (PORT_SAVE_SLICES 8 in its
// Makefile): reading all 32 KiB and its copy every frame took it ~0.5 ms, memory bound. A save
// is written after QUIET_FRAMES without a change, by which time every slice has been looked at
// three times or more. Elsewhere all of it each frame, the timing the save tests check.
#ifndef PORT_SAVE_SLICES
#define PORT_SAVE_SLICES 1
#endif
#define SLICES PORT_SAVE_SLICES
#define SLICE_WORDS (SAVE_SIZE / 4 / SLICES)
static unsigned int sSlice;

// Whether this frame's slice of SRAM still holds what was seen; if not, it is taken as seen.
static int SliceUnchanged(void)
{
    const uint32_t *a = (const uint32_t *)SRAM + sSlice * SLICE_WORDS;
    uint32_t *b = sSeenWords + sSlice * SLICE_WORDS;
    unsigned int i;

    sSlice = (sSlice + 1) % SLICES;
    for (i = 0; i < SLICE_WORDS; i += 4)
        if ((a[i] ^ b[i]) | (a[i + 1] ^ b[i + 1]) | (a[i + 2] ^ b[i + 2]) | (a[i + 3] ^ b[i + 3])) {
            memcpy(b, a, SLICE_WORDS * 4);
            return 0;
        }
    return 1;
}

void PortSaveFrame(void)
{
    if (!sOpen)
        return;
    if (sRetryFrames)
        sRetryFrames--;
    if (!SliceUnchanged()) {
        sQuietFrames = 0;
        sPending = 1;
    } else if (sQuietFrames < QUIET_FRAMES) {
        sQuietFrames++;
    }
    if (!sPending) {
        if (sError[0])
            Recovered();
    } else if (sQuietFrames >= QUIET_FRAMES && !sRetryFrames) {
        if (Write() == 0)
            sPending = 0;  // written, or back to what was written
    }
}

int PortSaveClose(void)
{
    if (!sOpen)
        return 0;
    memcpy(sSeen, SRAM, SAVE_SIZE);
    if (Write())
        return -1;  // keep the session and latest SRAM for retry or return to gameplay
    sOpen = 0;
    return 0;
}

int PortSaveSuspend(void)
{
    return PortSaveClose();
}
