// The frame drop log (drops_3ds.h).

#include "drops_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "bottom_game_3ds.h"
#include "port/frame.h"
#include "port/view.h"
#include "settings_3ds.h"

#define DROPS_KEPT 256
// A pass that started more than 1.5 refreshes after the one before it came late.
#define LATE_TICKS (CPU_TICKS_PER_MSEC * 25)

struct DropSecond {
    uint32_t seconds;  // since the game started
    uint32_t step;     // the game step at the end of the second
    uint16_t steps, shown, late;
    uint16_t gapMax;   // the longest start-to-start, in tenths of a ms
    int16_t mainMode, subMode;
    uint8_t passage, stage, room, inLevel, fullView, frameSkip;
    // The slowest pass (CPU work, without the GPU wait), in tenths of a ms, by part.
    uint16_t worst, input, game, video, wait, audio, save;
    // The second's totals, in ms.
    uint16_t gameMs, videoMs, waitMs, audioMs;
};

static struct DropSecond sKept[DROPS_KEPT];
static unsigned sNext, sCount;
static LightLock sLock;
static bool sLockReady;
static uint64_t sStart;
// This second so far.
static struct Drops3dsFrame sWorst;
static uint64_t sWorstWork, sGapMax, sGame, sVideo, sWait, sAudio;
static unsigned sLate;

static uint16_t Tenths(uint64_t ticks)
{
    uint64_t t = ticks * 10 / CPU_TICKS_PER_MSEC;
    return t > 0xFFFF ? 0xFFFF : (uint16_t)t;
}

static uint16_t Ms(uint64_t ticks)
{
    uint64_t t = ticks / CPU_TICKS_PER_MSEC;
    return t > 0xFFFF ? 0xFFFF : (uint16_t)t;
}

void Drops3dsFrame(const struct Drops3dsFrame *frame)
{
    uint64_t work = frame->input + frame->game + frame->video + frame->audio + frame->save;

    if (sStart == 0)
        sStart = svcGetSystemTick();
    if (work > sWorstWork) {
        sWorstWork = work;
        sWorst = *frame;
    }
    if (frame->gap > sGapMax)
        sGapMax = frame->gap;
    if (frame->gap > LATE_TICKS)
        sLate++;
    sGame += frame->game;
    sVideo += frame->video;
    sWait += frame->wait;
    sAudio += frame->audio + frame->save;
}

void Drops3dsSecond(unsigned steps, unsigned shown)
{
    // A second is kept when the game ran slow, a frame was not drawn (in 30 FPS mode, one more
    // than every other) or one came late.
    unsigned expected = Settings3dsGet()->frameSkip == SETTINGS3DS_SKIP_30 ? steps / 2 : steps;

    if (steps < 59 || shown + 1 < expected || sLate > 0) {
        struct DropSecond d;
        struct BottomGame game;

        BottomGameRead(&game);
        memset(&d, 0, sizeof(d));
        d.seconds = (uint32_t)((svcGetSystemTick() - sStart) / SYSCLOCK_ARM11);
        d.step = PortFrameSteps();
        d.steps = (uint16_t)steps;
        d.shown = (uint16_t)shown;
        d.late = (uint16_t)sLate;
        d.gapMax = Tenths(sGapMax);
        d.mainMode = game.mainMode;
        d.subMode = game.subMode;
        d.passage = game.passage;
        d.stage = game.stage;
        d.room = game.room;
        d.inLevel = game.inLevel;
        d.fullView = (uint8_t)PortViewFullViewOption();
        d.frameSkip = Settings3dsGet()->frameSkip;
        d.worst = Tenths(sWorstWork);
        d.input = Tenths(sWorst.input);
        d.game = Tenths(sWorst.game);
        d.video = Tenths(sWorst.video);
        d.wait = Tenths(sWorst.wait);
        d.audio = Tenths(sWorst.audio);
        d.save = Tenths(sWorst.save);
        d.gameMs = Ms(sGame);
        d.videoMs = Ms(sVideo);
        d.waitMs = Ms(sWait);
        d.audioMs = Ms(sAudio);
        if (!sLockReady) {
            LightLock_Init(&sLock);
            sLockReady = true;
        }
        LightLock_Lock(&sLock);
        sKept[sNext] = d;
        sNext = (sNext + 1) % DROPS_KEPT;
        if (sCount < DROPS_KEPT)
            sCount++;
        LightLock_Unlock(&sLock);
    }
    memset(&sWorst, 0, sizeof(sWorst));
    sWorstWork = sGapMax = sGame = sVideo = sWait = sAudio = 0;
    sLate = 0;
}

int Drops3dsWrite(const char *path)
{
    static struct DropSecond copy[DROPS_KEPT];
    unsigned count, first, i;
    FILE *f;

    if (!sLockReady) {
        LightLock_Init(&sLock);
        sLockReady = true;
    }
    LightLock_Lock(&sLock);
    count = sCount;
    first = (sNext + DROPS_KEPT - sCount) % DROPS_KEPT;
    for (i = 0; i < count; i++)
        copy[i] = sKept[(first + i) % DROPS_KEPT];
    LightLock_Unlock(&sLock);

    f = fopen(path, "w");
    if (f == NULL)
        return -1;
    fprintf(f, "# Seconds with a slow game, an undrawn frame or a late one (drops_3ds.c), oldest first.\n"
               "# time step | steps shown late gap | mode passage/stage/room | fv skip | slowest pass ms: "
               "input game video wait audio save | second ms: game video wait audio\n");
    for (i = 0; i < count; i++) {
        const struct DropSecond *d = &copy[i];
        fprintf(f,
                "%5lus %7lu | %2u %2u %2u %3u.%u | %d/%d %s%u/%u/%u | fv%u skip%u | %3u.%u: %u.%u %u.%u %u.%u %u.%u "
                "%u.%u %u.%u | %u %u %u %u\n",
                (unsigned long)d->seconds, (unsigned long)d->step, d->steps, d->shown, d->late, d->gapMax / 10,
                d->gapMax % 10, d->mainMode, d->subMode, d->inLevel ? "L" : "", d->passage, d->stage, d->room,
                d->fullView, d->frameSkip, d->worst / 10, d->worst % 10, d->input / 10, d->input % 10,
                d->game / 10, d->game % 10, d->video / 10, d->video % 10, d->wait / 10, d->wait % 10,
                d->audio / 10, d->audio % 10, d->save / 10, d->save % 10, d->gameMs, d->videoMs, d->waitMs,
                d->audioMs);
    }
    if (fclose(f) != 0)
        return -1;
    return (int)count;
}
