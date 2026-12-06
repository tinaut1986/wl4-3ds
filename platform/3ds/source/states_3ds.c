// Save states on the SD card (states_3ds.h).

#include "states_3ds.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "os_3ds.h"
#include "screenshot_3ds.h"
#include "ui_kit_3ds.h"
#include "port/frame.h"
#include "port/rom.h"

#define STATES_DIR WL4_3DS_DATA_DIR "states"
#define MAX_STATES 256
#define JOB_DELAY_FRAMES 2      // the wait message is on screen first
#define SAVE_WAIT_FRAMES 120    // how long a save waits for the game to reach its main loop
#define THUMB_PIXELS (STATES3DS_THUMB_W * STATES3DS_THUMB_H)

static struct States3dsEntry sEntries[MAX_STATES];  // newest (highest id) first
static int sCount;
static bool sScanned;

static enum States3dsJob sJob;
static uint32_t sJobId;
static uint32_t sJobFrame;

static uint16_t sThumb[THUMB_PIXELS];
static uint32_t sThumbId;
static bool sThumbReady;

static char sMessage[40];
static uint32_t sMessageFrame;

static void Message(const char *text)
{
    snprintf(sMessage, sizeof(sMessage), "%s", text);
    sMessageFrame = UiFrame();
}

static void PathFor(uint32_t id, const char *extension, char *path, size_t cap)
{
    snprintf(path, cap, STATES_DIR "/state-%lu.%s", (unsigned long)id, extension);
}

// --- Reading files -----------------------------------------------------------------------------

static uint32_t Get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// Walks a state file's chunk headers. Returns the chunk's offset and size, or false.
static bool FileFindChunk(FILE *file, const char tag[4], long *offset, uint32_t *size)
{
    uint8_t header[8];
    long pos = 12;  // after the magic and the version

    for (;;) {
        if (fseek(file, pos, SEEK_SET) != 0 || fread(header, 1, 8, file) != 8)
            return false;
        if (memcmp(header, "END ", 4) == 0)
            return false;
        if (memcmp(header, tag, 4) == 0) {
            *offset = pos + 8;
            *size = Get32(header + 4);
            return true;
        }
        pos += 8 + (long)Get32(header + 4);
    }
}

static bool ReadEntry(uint32_t id, struct States3dsEntry *entry)
{
    char path[128];
    uint8_t head[512];
    size_t n;
    long offset;
    uint32_t size;
    FILE *file;

    PathFor(id, "wl4s", path, sizeof(path));
    if ((file = fopen(path, "rb")) == NULL)
        return false;
    n = fread(head, 1, sizeof(head), file);
    memset(entry, 0, sizeof(*entry));
    entry->id = id;
    if (PortStateReadInfo(head, n, &entry->info)) {
        fclose(file);
        return false;
    }
    entry->loadable = entry->info.version <= PORT_STATE_VERSION && memcmp(entry->info.romMd5, PORT_ROM_MD5, 32) == 0;
    entry->hasThumb = FileFindChunk(file, "THMB", &offset, &size) && size == 4 + THUMB_PIXELS * 2;
    fclose(file);
    return true;
}

static void *ReadWhole(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    uint8_t *data = NULL;
    long n = 0;

    if (file == NULL)
        return NULL;
    if (fseek(file, 0, SEEK_END) == 0 && (n = ftell(file)) > 0 && fseek(file, 0, SEEK_SET) == 0
        && (data = malloc((size_t)n)) != NULL && fread(data, 1, (size_t)n, file) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(file);
    *size = (size_t)n;
    return data;
}

// --- The list ----------------------------------------------------------------------------------

static void Insert(const struct States3dsEntry *entry)
{
    int i = 0;

    if (sCount == MAX_STATES)
        return;
    while (i < sCount && sEntries[i].id > entry->id)
        i++;
    if (i < sCount && sEntries[i].id == entry->id) {
        sEntries[i] = *entry;
        return;
    }
    memmove(&sEntries[i + 1], &sEntries[i], (size_t)(sCount - i) * sizeof(sEntries[0]));
    sEntries[i] = *entry;
    sCount++;
}

static void Remove(uint32_t id)
{
    int i;

    for (i = 0; i < sCount && sEntries[i].id != id; i++)
        ;
    if (i == sCount)
        return;
    memmove(&sEntries[i], &sEntries[i + 1], (size_t)(sCount - i - 1) * sizeof(sEntries[0]));
    sCount--;
}

// The number the player sees: the position in the list, oldest first, as 1, 2, 3...
static unsigned Number(uint32_t id)
{
    int i;

    for (i = 0; i < sCount; i++)
        if (sEntries[i].id == id)
            return (unsigned)(sCount - i);
    return 0;
}

static void Scan(void)
{
    DIR *dir = opendir(STATES_DIR);
    struct dirent *e;

    sCount = 0;
    sScanned = true;
    if (dir == NULL)
        return;
    while ((e = readdir(dir)) != NULL) {
        unsigned long id;
        char rest[8];
        struct States3dsEntry entry;

        if (sscanf(e->d_name, "state-%lu.%7s", &id, rest) != 2 || strcmp(rest, "wl4s") != 0 || id == 0)
            continue;
        if (ReadEntry((uint32_t)id, &entry))
            Insert(&entry);
    }
    closedir(dir);
}

// --- Jobs --------------------------------------------------------------------------------------

static bool Save(uint32_t id, char *error, size_t cap)
{
    static uint16_t thumb[2 + THUMB_PIXELS];  // width and height, then the pixels
    struct PortStateChunk extra = { { 'T', 'H', 'M', 'B' }, thumb, 0 };
    char path[128], tmp[128];
    uint8_t *data;
    size_t size;
    FILE *file;
    bool ok;
    unsigned count = 0;

    thumb[0] = STATES3DS_THUMB_W;
    thumb[1] = STATES3DS_THUMB_H;
    if (Screenshot3dsTopThumb(thumb + 2, STATES3DS_THUMB_W, STATES3DS_THUMB_H)) {
        extra.size = sizeof(thumb);
        count = 1;
    }
    if (PortStateSave(&data, &size, WL4_3DS_VERSION, (uint64_t)time(NULL), &extra, count)) {
        snprintf(error, cap, "CANNOT TAKE A STATE NOW");
        return false;
    }
    mkdir(STATES_DIR, 0777);
    PathFor(id, "tmp", tmp, sizeof(tmp));
    PathFor(id, "wl4s", path, sizeof(path));
    file = fopen(tmp, "wb");
    ok = file != NULL && fwrite(data, 1, size, file) == size;
    if (file != NULL && fclose(file) != 0)
        ok = false;
    free(data);
    if (ok) {
        remove(path);
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        snprintf(error, cap, "COULD NOT WRITE TO THE SD CARD");
        return false;
    }
    Os3dsLog("Save state %lu written (%lu bytes)", (unsigned long)id, (unsigned long)size);
    return true;
}

static bool Load(uint32_t id, char *error, size_t cap)
{
    char path[128], why[96];
    size_t size;
    void *data;
    int failed;

    PathFor(id, "wl4s", path, sizeof(path));
    if ((data = ReadWhole(path, &size)) == NULL) {
        snprintf(error, cap, "COULD NOT READ THE STATE");
        return false;
    }
    failed = PortStateLoad(data, size, why, sizeof(why));
    free(data);
    if (failed) {
        Os3dsLog("Save state %lu not loaded: %s", (unsigned long)id, why);
        snprintf(error, cap, "NOT LOADED: %s", why);
        for (char *c = error; *c; c++)
            if (*c >= 'a' && *c <= 'z')
                *c = (char)(*c - 'a' + 'A');
        return false;
    }
    Os3dsLog("Save state %lu loaded: frame %u, step %u", (unsigned long)id, PortFrameCount(), PortFrameSteps());
    return true;
}

static void ReadThumb(uint32_t id)
{
    char path[128];
    long offset;
    uint32_t size;
    uint8_t header[4];
    FILE *file;

    PathFor(id, "wl4s", path, sizeof(path));
    if ((file = fopen(path, "rb")) == NULL)
        return;
    if (FileFindChunk(file, "THMB", &offset, &size) && size == 4 + THUMB_PIXELS * 2
        && fseek(file, offset, SEEK_SET) == 0 && fread(header, 1, 4, file) == 4
        && header[0] == STATES3DS_THUMB_W && header[2] == STATES3DS_THUMB_H
        && fread(sThumb, 2, THUMB_PIXELS, file) == THUMB_PIXELS) {
        sThumbId = id;
        sThumbReady = true;
    }
    fclose(file);
}

static void RunJob(enum States3dsJob job, uint32_t id)
{
    char text[96], error[64];
    struct States3dsEntry entry;

    switch (job) {
    case STATES3DS_JOB_SCAN:
        Scan();
        break;
    case STATES3DS_JOB_SAVE:
        if (!sScanned)
            Scan();
        id = sCount > 0 ? sEntries[0].id + 1 : 1;
        /* fall through */
    case STATES3DS_JOB_OVERWRITE:
        if (!Save(id, error, sizeof(error))) {
            Message(error);
            break;
        }
        if (ReadEntry(id, &entry))
            Insert(&entry);
        snprintf(text, sizeof(text), "STATE %u SAVED", Number(id));
        Message(text);
        break;
    case STATES3DS_JOB_LOAD:
        if (!Load(id, error, sizeof(error))) {
            Message(error);
            break;
        }
        snprintf(text, sizeof(text), "STATE %u LOADED", Number(id));
        Message(text);
        break;
    case STATES3DS_JOB_DELETE:
        PathFor(id, "wl4s", text, sizeof(text));
        if (remove(text) != 0) {
            Message("COULD NOT DELETE IT");
            break;
        }
        snprintf(text, sizeof(text), "STATE %u DELETED", Number(id));
        Remove(id);
        Message(text);
        break;
    case STATES3DS_JOB_THUMB:
        ReadThumb(id);
        break;
    default:
        break;
    }
}

bool States3dsCanSave(void)
{
    return PortStateCanSave() != 0;
}

static void Request(enum States3dsJob job, uint32_t id)
{
    if (sJob != STATES3DS_JOB_NONE)
        return;
    sJob = job;
    sJobId = id;
    sJobFrame = UiFrame();
}

void States3dsRequestScan(void) { Request(STATES3DS_JOB_SCAN, 0); }
void States3dsRequestSave(void) { Request(STATES3DS_JOB_SAVE, 0); }
void States3dsRequestOverwrite(uint32_t id) { Request(STATES3DS_JOB_OVERWRITE, id); }
void States3dsRequestLoad(uint32_t id) { Request(STATES3DS_JOB_LOAD, id); }
void States3dsRequestDelete(uint32_t id) { Request(STATES3DS_JOB_DELETE, id); }
void States3dsRequestThumb(uint32_t id) { Request(STATES3DS_JOB_THUMB, id); }

void States3dsService(void)
{
    enum States3dsJob job = sJob;
    uint32_t waited = UiFrame() - sJobFrame;

    if (job == STATES3DS_JOB_NONE || waited < JOB_DELAY_FRAMES)
        return;
    if ((job == STATES3DS_JOB_SAVE || job == STATES3DS_JOB_OVERWRITE) && !PortStateCanSave()) {
        if (waited < SAVE_WAIT_FRAMES)
            return;
        sJob = STATES3DS_JOB_NONE;
        Message("CANNOT SAVE HERE, TRY AGAIN");
        return;
    }
    RunJob(job, sJobId);
    sJob = STATES3DS_JOB_NONE;
}

enum States3dsJob States3dsCurrentJob(void)
{
    return sJob;
}

bool States3dsScanned(void)
{
    return sScanned;
}

int States3dsCount(void)
{
    return sCount;
}

bool States3dsAt(int i, struct States3dsEntry *out)
{
    if (i < 0 || i >= sCount)
        return false;
    *out = sEntries[i];
    return true;
}

const uint16_t *States3dsTakeThumb(uint32_t *id)
{
    if (!sThumbReady)
        return NULL;
    sThumbReady = false;
    *id = sThumbId;
    return sThumb;
}

const char *States3dsMessage(uint32_t *frame)
{
    *frame = sMessageFrame;
    return sMessage;
}

// --- The FTP remote control ----------------------------------------------------------------------

void States3dsSaveNow(char *reply, unsigned cap)
{
    if (!PortStateCanSave()) {
        snprintf(reply, cap, "450 The game is not in its main loop now; try again.");
        return;
    }
    RunJob(STATES3DS_JOB_SAVE, 0);
    snprintf(reply, cap, "200 %s (id %lu).", sMessage, sCount > 0 ? (unsigned long)sEntries[0].id : 0ul);
}

void States3dsLoadNow(uint32_t id, char *reply, unsigned cap)
{
    if (!sScanned)
        Scan();
    RunJob(STATES3DS_JOB_LOAD, id);
    snprintf(reply, cap, "%s %s", strstr(sMessage, "LOADED") ? "200" : "550", sMessage);
}

void States3dsList(char *reply, unsigned cap)
{
    int n, i;

    Scan();
    n = snprintf(reply, cap, "200 %d states:", sCount);
    for (i = 0; i < sCount && n > 0 && (unsigned)n < cap; i++)
        n += snprintf(reply + n, cap - (unsigned)n, " %lu=%u/%d/%d%s", (unsigned long)sEntries[i].id,
                      sEntries[i].info.frames, sEntries[i].info.mainMode, sEntries[i].info.subMode,
                      sEntries[i].loadable ? "" : "(no)");
}
