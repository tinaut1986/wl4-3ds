#include "port/save_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/frame.h"
#include "port/gba_memory.h"
#include "port/host_address.h"
#include "port/rom.h"

// The game's globals shown in a state's INFO.
extern int16_t gMainGameMode, gSubGameMode;
extern uint8_t gCurrentPassage, gCurrentStageNumber;

// Where the game halts between main loop steps (port/src/frame.c).
int PortFrameInMainHalt(void);
// Puts the game back into that halt, on a new coroutine (port/src/frame.c).
int PortFrameResumeInMainHalt(void);

static const char kMagic[8] = { 'W', 'L', '4', 'S', 'T', 'A', 'T', 'E' };

// GBA memory, in the order of the MEM chunk.
static const struct {
    uint32_t base, size;
} kMemory[] = {
    { GBA_EWRAM_BASE, GBA_EWRAM_SIZE },
    { GBA_IWRAM_BASE, GBA_IWRAM_SIZE },
    { GBA_PLTT_BASE, GBA_PLTT_SIZE },
    { GBA_VRAM_BASE, GBA_VRAM_SIZE },
    { GBA_OAM_BASE, GBA_OAM_SIZE },
    { GBA_SRAM_BASE, 0x8000 },  // the 32 KiB the cartridge has
};

// --- Values in and out of a chunk ------------------------------------------------------------

static int Reserve(struct PortStateIo *io, size_t n)
{
    size_t capacity = io->capacity ? io->capacity : 4096;
    uint8_t *p;

    if (io->failed)
        return -1;
    if (io->pos + n <= io->capacity)
        return 0;
    while (capacity < io->pos + n)
        capacity *= 2;
    if ((p = realloc(io->data, capacity)) == NULL) {
        io->failed = 1;
        return -1;
    }
    io->data = p;
    io->capacity = capacity;
    return 0;
}

void PortStateBytes(struct PortStateIo *io, void *p, size_t n)
{
    if (io->saving) {
        if (Reserve(io, n))
            return;
        memcpy(io->data + io->pos, p, n);
        io->pos += n;
        if (io->pos > io->size)
            io->size = io->pos;
    } else if (io->pos + n > io->size) {
        io->shortRead = 1;
        io->pos = io->size;
    } else {
        memcpy(p, io->data + io->pos, n);
        io->pos += n;
    }
}

static void Value(struct PortStateIo *io, void *v, unsigned int bytes, int isSigned)
{
    uint8_t b[4] = { 0 };
    uint32_t u = 0;
    unsigned int i;

    if (io->saving) {
        switch (bytes) {
        case 1: u = *(uint8_t *)v; break;
        case 2: u = *(uint16_t *)v; break;
        default: u = *(uint32_t *)v; break;
        }
        for (i = 0; i < bytes; i++)
            b[i] = (uint8_t)(u >> (8 * i));
        PortStateBytes(io, b, bytes);
        return;
    }
    if (io->pos + bytes > io->size) {
        io->shortRead = 1;
        io->pos = io->size;
        return;
    }
    PortStateBytes(io, b, bytes);
    for (i = 0; i < bytes; i++)
        u |= (uint32_t)b[i] << (8 * i);
    (void)isSigned;  // the store below keeps the bits; the type of *v gives the sign
    switch (bytes) {
    case 1: *(uint8_t *)v = (uint8_t)u; break;
    case 2: *(uint16_t *)v = (uint16_t)u; break;
    default: *(uint32_t *)v = u; break;
    }
}

void PortStateU8(struct PortStateIo *io, uint8_t *v) { Value(io, v, 1, 0); }
void PortStateU16(struct PortStateIo *io, uint16_t *v) { Value(io, v, 2, 0); }
void PortStateU32(struct PortStateIo *io, uint32_t *v) { Value(io, v, 4, 0); }
void PortStateS8(struct PortStateIo *io, int8_t *v) { Value(io, v, 1, 1); }
void PortStateS16(struct PortStateIo *io, int16_t *v) { Value(io, v, 2, 1); }
void PortStateS32(struct PortStateIo *io, int32_t *v) { Value(io, v, 4, 1); }

void PortStateInt(struct PortStateIo *io, int *v)
{
    int32_t x = (int32_t)*v;

    PortStateS32(io, &x);
    *v = (int)x;
}

void PortStateUInt(struct PortStateIo *io, unsigned int *v)
{
    uint32_t x = (uint32_t)*v;

    PortStateU32(io, &x);
    *v = (unsigned int)x;
}

void PortStateSize(struct PortStateIo *io, size_t *v)
{
    uint32_t x = (uint32_t)*v;

    PortStateU32(io, &x);
    *v = (size_t)x;
}

// --- Chunks ------------------------------------------------------------------------------------

static void Put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t Get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// The chunk header goes in first, its size is filled in by EndChunk.
static size_t BeginChunk(struct PortStateIo *io, const char tag[4])
{
    uint8_t header[8];
    size_t at = io->pos;

    memcpy(header, tag, 4);
    Put32(header + 4, 0);
    PortStateBytes(io, header, sizeof(header));
    return at;
}

static void EndChunk(struct PortStateIo *io, size_t at)
{
    if (!io->failed)
        Put32(io->data + at + 4, (uint32_t)(io->pos - at - 8));
}

int PortStateFindChunk(const uint8_t *data, size_t size, const char tag[4], const uint8_t **chunk,
                       size_t *chunkSize)
{
    size_t pos = sizeof(kMagic) + 4;

    if (size < pos || memcmp(data, kMagic, sizeof(kMagic)) != 0)
        return -1;
    while (pos + 8 <= size) {
        uint32_t n = Get32(data + pos + 4);

        if (n > size - pos - 8)
            return -1;  // cut short
        if (memcmp(data + pos, "END ", 4) == 0)
            return -1;
        if (memcmp(data + pos, tag, 4) == 0) {
            *chunk = data + pos + 8;
            *chunkSize = n;
            return 0;
        }
        pos += 8 + n;
    }
    return -1;
}

// INFO, both ways.
static void InfoSync(struct PortStateIo *io, struct PortStateInfo *info)
{
    uint32_t timeLow = (uint32_t)info->time, timeHigh = (uint32_t)(info->time >> 32);

    PortStateBytes(io, info->romMd5, 32);
    PortStateBytes(io, info->build, 32);
    PortStateU32(io, &info->frames);
    PortStateU32(io, &info->steps);
    PortStateS16(io, &info->mainMode);
    PortStateS16(io, &info->subMode);
    PortStateU8(io, &info->passage);
    PortStateU8(io, &info->level);
    PortStateU32(io, &timeLow);
    PortStateU32(io, &timeHigh);
    info->time = (uint64_t)timeHigh << 32 | timeLow;
}

static void MemorySync(struct PortStateIo *io)
{
    unsigned int i;

    for (i = 0; i < sizeof(kMemory) / sizeof(kMemory[0]); i++)
        PortStateBytes(io, (void *)PortHostAddress(kMemory[i].base), kMemory[i].size);
}

static const struct {
    char tag[4];
    void (*sync)(struct PortStateIo *io);
} kDevices[] = {
    { { 'F', 'R', 'A', 'M' }, PortFrameStateSync },
    { { 'I', 'O', ' ', ' ' }, PortIoStateSync },
    { { 'A', 'U', 'D', 'I' }, PortAudioStateSync },
    { { 'R', 'A', 'M', 'F' }, PortRamFunctionsStateSync },
    { { 'V', 'I', 'E', 'W' }, PortViewStateSync },
};

#define DEVICES (sizeof(kDevices) / sizeof(kDevices[0]))

// --- Saving ------------------------------------------------------------------------------------

int PortStateCanSave(void)
{
    return PortFrameInMainHalt();
}

int PortStateSave(uint8_t **data, size_t *size, const char *build, uint64_t time,
                  const struct PortStateChunk *extra, unsigned int count)
{
    struct PortStateIo io = { 1 };
    struct PortStateInfo info;
    uint8_t version[4];
    size_t at;
    unsigned int i;

    *data = NULL;
    *size = 0;
    if (!PortStateCanSave())
        return -1;

    memset(&info, 0, sizeof(info));
    info.version = PORT_STATE_VERSION;
    memcpy(info.romMd5, PORT_ROM_MD5, 32);
    if (build != NULL)
        strncpy(info.build, build, 32);
    info.frames = PortFrameCount();
    info.steps = PortFrameSteps();
    info.mainMode = gMainGameMode;
    info.subMode = gSubGameMode;
    info.passage = gCurrentPassage;
    info.level = gCurrentStageNumber;
    info.time = time;

    PortStateBytes(&io, (void *)kMagic, sizeof(kMagic));
    Put32(version, PORT_STATE_VERSION);
    PortStateBytes(&io, version, 4);

    at = BeginChunk(&io, "INFO");
    InfoSync(&io, &info);
    EndChunk(&io, at);

    at = BeginChunk(&io, "MEM ");
    MemorySync(&io);
    EndChunk(&io, at);

    for (i = 0; i < DEVICES; i++) {
        at = BeginChunk(&io, kDevices[i].tag);
        kDevices[i].sync(&io);
        EndChunk(&io, at);
    }
    for (i = 0; i < count; i++) {
        at = BeginChunk(&io, extra[i].tag);
        PortStateBytes(&io, (void *)extra[i].data, extra[i].size);
        EndChunk(&io, at);
    }
    at = BeginChunk(&io, "END ");
    EndChunk(&io, at);

    if (io.failed) {
        free(io.data);
        return -1;
    }
    *data = io.data;
    *size = io.size;
    return 0;
}

// --- Loading -----------------------------------------------------------------------------------

int PortStateReadInfo(const uint8_t *data, size_t size, struct PortStateInfo *info)
{
    struct PortStateIo io = { 0 };
    const uint8_t *chunk;
    size_t chunkSize;

    memset(info, 0, sizeof(*info));
    if (size < sizeof(kMagic) + 4 || memcmp(data, kMagic, sizeof(kMagic)) != 0)
        return -1;
    info->version = Get32(data + sizeof(kMagic));
    if (PortStateFindChunk(data, size, "INFO", &chunk, &chunkSize))
        return -1;
    io.data = (uint8_t *)chunk;
    io.size = chunkSize;
    InfoSync(&io, info);
    info->romMd5[32] = '\0';
    info->build[32] = '\0';
    return 0;
}

static int Fail(char *error, size_t errorSize, const char *message)
{
    if (error != NULL && errorSize > 0)
        snprintf(error, errorSize, "%s", message);
    return -1;
}

int PortStateLoad(const uint8_t *data, size_t size, char *error, size_t errorSize)
{
    struct PortStateInfo info;
    const uint8_t *chunk;
    size_t chunkSize, memorySize = 0;
    unsigned int i;

    if (PortStateReadInfo(data, size, &info))
        return Fail(error, errorSize, "Not a save state");
    if (info.version > PORT_STATE_VERSION)
        return Fail(error, errorSize, "Saved by a newer version");
    if (memcmp(info.romMd5, PORT_ROM_MD5, 32) != 0)
        return Fail(error, errorSize, "Saved with another ROM");
    for (i = 0; i < sizeof(kMemory) / sizeof(kMemory[0]); i++)
        memorySize += kMemory[i].size;
    if (PortStateFindChunk(data, size, "MEM ", &chunk, &chunkSize) || chunkSize != memorySize)
        return Fail(error, errorSize, "The state's memory is missing or cut short");
    for (i = 0; i < DEVICES; i++)
        if (PortStateFindChunk(data, size, kDevices[i].tag, &chunk, &chunkSize))
            return Fail(error, errorSize, "The state is incomplete");

    // Everything is there: from here on the game is replaced.
    PortStateFindChunk(data, size, "MEM ", &chunk, &chunkSize);
    {
        struct PortStateIo io = { 0 };

        io.data = (uint8_t *)chunk;
        io.size = chunkSize;
        MemorySync(&io);
    }
    for (i = 0; i < DEVICES; i++) {
        struct PortStateIo io = { 0 };

        PortStateFindChunk(data, size, kDevices[i].tag, &chunk, &chunkSize);
        io.data = (uint8_t *)chunk;
        io.size = chunkSize;
        kDevices[i].sync(&io);
    }
    PortWideRoomStateReset();
    if (PortFrameResumeInMainHalt())
        return Fail(error, errorSize, "Cannot restart the game coroutine");
    return 0;
}
