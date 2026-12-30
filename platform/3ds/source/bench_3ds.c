// The frame rate bench (bench_3ds.h).

#include "bench_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "os_3ds.h"
#include "port/bench.h"
#include "port/frame.h"
#include "port/gba_io.h"
#include "port/save.h"
#include "port/view.h"
#include "screenshot_3ds.h"
#include "settings_3ds.h"
#include "stereo_3ds.h"
#include "video_3ds.h"

#ifdef PPU_GPU3DS_PROFILE
#include "gpu/port_ppu_gpu_3ds_model.h"
#endif

#define BENCH_PATH WL4_3DS_DATA_DIR "debug/bench.csv"
#define START_PATH WL4_3DS_DATA_DIR "bench.txt"
#define START_FRAME 600
#define SHOT_FRAME 100  // of the sweep
#define REFRESH_TICKS 4481136ull  // the top screen's, 59.83 Hz

struct Sums {
    unsigned frames;
    unsigned missed;  // refreshes with no new frame
    uint64_t elapsed, game, video, wait, audio, workMax;
    struct Drops3dsFrame worst;
};

static bool sActive;
static FILE *sFile;
static struct Bench3dsOptions sOptions;
static enum PortBenchPhase sPhase, sTimed;
static unsigned sRoomIndex, sFailedBefore;
static struct PortBenchRoom sRoom;
static struct Sums sSums;
static volatile unsigned sAt, sOf;
#ifdef PPU_GPU3DS_PROFILE
static double sPhasesBefore[PPU_GPU3DS_PHASE_COUNT];
#endif

static unsigned Hundredths(uint64_t ticks)
{
    return (unsigned)(ticks * 100 / CPU_TICKS_PER_MSEC);
}

// A phase ends: its line in the file. The card is written between two phases, never in one.
static void EndPhase(void)
{
    unsigned gpuAverage, gpuWorst, n = sSums.frames, fps;
    struct Video3dsStats video;

    if (sTimed != PORT_BENCH_STAND && sTimed != PORT_BENCH_SWEEP)
        return;
    Video3dsTakeGpuTimes(&gpuAverage, &gpuWorst);
    Video3dsGetStats(&video);
    if (n > 0 && sFile != NULL) {
        fps = (unsigned)((uint64_t)n * 100 * SYSCLOCK_ARM11 / sSums.elapsed);
        fprintf(sFile, "%d,%d,%d,%d,%d,%d,%s,%u,%u.%02u,%u,%lu", sRoom.passage, sRoom.stage, sRoom.room, sRoom.door,
                sRoom.width, sRoom.height, sTimed == PORT_BENCH_STAND ? "stand" : "sweep", n, fps / 100, fps % 100,
                sSums.missed, (unsigned long)(video.failed - sFailedBefore));
        {
            const uint64_t v[] = { sSums.game / n, sSums.video / n, sSums.wait / n, sSums.audio / n, sSums.workMax,
                                   sSums.worst.game, sSums.worst.video, sSums.worst.wait };
            for (unsigned i = 0; i < sizeof(v) / sizeof(v[0]); i++)
                fprintf(sFile, ",%u.%02u", Hundredths(v[i]) / 100, Hundredths(v[i]) % 100);
        }
        fprintf(sFile, ",%u.%u,%u.%u", gpuAverage / 10, gpuAverage % 10, gpuWorst / 10, gpuWorst % 10);
#ifdef PPU_GPU3DS_PROFILE
        // The renderer's phases, the average ms (SITE PHASES' names and order).
        for (unsigned i = 0; i < PPU_GPU3DS_PHASE_COUNT; i++)
            fprintf(sFile, ",%.2f", (gPpuGpu3DSPhase[i] - sPhasesBefore[i]) / CPU_TICKS_PER_MSEC / n);
        // Then why each BG is not drawn from its ring (0: it is), and the last frame's registers.
        {
            const uint16_t *io = (const uint16_t *)PortIoHost();
            fprintf(sFile, ",ring %lu %lu %lu %lu,bands %lu,batches %lu,dispcnt %04x,cnt %04x %04x %04x %04x",
                    (unsigned long)gPpuGpu3DSRingWhy[0], (unsigned long)gPpuGpu3DSRingWhy[1],
                    (unsigned long)gPpuGpu3DSRingWhy[2], (unsigned long)gPpuGpu3DSRingWhy[3],
                    (unsigned long)gPpuGpu3DSLastBands, (unsigned long)gPpuGpu3DSLastBatches, io[0], io[4], io[5], io[6],
                    io[7]);
        }
#endif
        fputc('\n', sFile);
        fflush(sFile);
    }
    sTimed = PORT_BENCH_IDLE;
}

static void BeginPhase(void)
{
    unsigned average, worst;
    struct Video3dsStats video;

    Video3dsTakeGpuTimes(&average, &worst);
    Video3dsGetStats(&video);
    sFailedBefore = (unsigned)video.failed;
#ifdef PPU_GPU3DS_PROFILE
    memcpy(sPhasesBefore, gPpuGpu3DSPhase, sizeof(sPhasesBefore));
#endif
    memset(&sSums, 0, sizeof(sSums));
    sTimed = sPhase;
}

void Bench3dsParse(const char *text, struct Bench3dsOptions *options)
{
    options->stageId = strncasecmp(text, "ALL", 3) ? atoi(text) : -1;
    options->fullView = strstr(text, " FV") != NULL;
    options->stereo = strstr(text, " 3D") != NULL;
    options->escape = strstr(text, " ESCAPE") != NULL;
    options->shots = strstr(text, " SHOTS") != NULL;
    options->fast = strstr(text, " FAST") != NULL;
}

static void StartFromFile(void)
{
    struct Bench3dsOptions options;
    char text[64] = "", reply[128];
    FILE *f = fopen(START_PATH, "r");

    if (f == NULL)
        return;
    if (fgets(text, sizeof(text), f) == NULL)
        text[0] = 0;
    fclose(f);
    remove(START_PATH);
    if (text[0] == 0)
        return;
    Bench3dsParse(text, &options);
    Bench3dsStart(&options, reply, sizeof(reply));
    Os3dsLog("Bench: %s", reply);
}

void Bench3dsStart(const struct Bench3dsOptions *options, char *reply, unsigned cap)
{
    unsigned count;

    Bench3dsStop();
    // From here on SRAM is the bench's: what the player had is written now and the file is closed.
    if (PortSaveSuspend()) {
        snprintf(reply, cap, "550 The save file could not be written; not started.");
        return;
    }
    mkdir(WL4_3DS_DATA_DIR "debug", 0777);
    if ((sFile = fopen(BENCH_PATH, "w")) == NULL) {
        snprintf(reply, cap, "550 Could not write debug/bench.csv.");
        return;
    }
    sOptions = *options;
    PortViewSetFullView(options->fullView);
    Stereo3DS_SetForce(options->stereo);
    if (options->fast)
        osSetSpeedupEnable(true);
    fprintf(sFile, "# %s fullview=%d stereo=%d escape=%d fast=%d\n", WL4_3DS_VERSION, options->fullView, options->stereo,
            options->escape, options->fast);
    fprintf(sFile, "passage,stage,room,door,width,height,phase,frames,fps,missed,failed,game,video,wait,audio,"
                   "worst,worst_game,worst_video,worst_wait,gpu,gpu_worst\n");
    count = PortBenchStart(options->stageId, options->escape);
    sAt = 0;
    sOf = count;
    sRoomIndex = 0;
    sPhase = sTimed = PORT_BENCH_IDLE;
    sActive = count > 0;
    snprintf(reply, cap, "200 %u rooms; the save file is closed until SITE RESTART.", count);
    if (!sActive)
        Bench3dsStop();
}

void Bench3dsStop(void)
{
    if (sActive)
        PortBenchStop();
    sActive = false;
    if (sFile != NULL) {
        fclose(sFile);
        sFile = NULL;
        PortViewSetFullView(Settings3dsGet()->fullView);
        Stereo3DS_SetForce(false);
    }
}

bool Bench3dsActive(void)
{
    return sActive;
}

void Bench3dsStatus(char *reply, unsigned cap)
{
    snprintf(reply, cap, "200 %s, room %u of %u (debug/bench.csv)", sActive ? "running" : "not running", sAt, sOf);
}

void Bench3dsBefore(void)
{
    enum PortBenchPhase phase;
    const struct PortBenchRoom *room;
    unsigned index;
    static bool sLooked;

    if (!sLooked && PortFrameCount() >= START_FRAME) {
        sLooked = true;
        StartFromFile();
    }
    if (!sActive)
        return;
    phase = PortBenchStep();
    room = PortBenchCurrent(&index, NULL);
    if (phase != sPhase || index != sRoomIndex) {
        EndPhase();
        if (index != sRoomIndex && PortBenchCutShort() && sFile != NULL)
            fprintf(sFile, "# cut short: %d/%d room %d\n", sRoom.passage, sRoom.stage, sRoom.room);
        sRoomIndex = index;
        sAt = index + 1 < sOf ? index + 1 : sOf;
        sPhase = phase;
        if (phase == PORT_BENCH_STAND || phase == PORT_BENCH_SWEEP)
            BeginPhase();
    }
    sRoom = *room;
    if (phase == PORT_BENCH_IDLE) {
        fprintf(sFile, "# end\n");
        Bench3dsStop();
        Os3dsLog("Bench finished");
    }
}

void Bench3dsAfter(const struct Drops3dsFrame *frame)
{
    uint64_t work = frame->input + frame->game + frame->video + frame->audio + frame->save;

    if (!sActive || sTimed != sPhase || sTimed == PORT_BENCH_IDLE)
        return;
    // The first pass's gap holds the last phase's end and the line written for it.
    if (sSums.frames > 0 || sSums.elapsed > 0) {
        sSums.elapsed += frame->gap;
        if (frame->gap > REFRESH_TICKS * 3 / 2)
            sSums.missed += (unsigned)((frame->gap + REFRESH_TICKS / 2) / REFRESH_TICKS) - 1;
        sSums.frames++;
    } else {
        sSums.elapsed = 1;
        return;
    }
    if (sOptions.shots && sTimed == PORT_BENCH_SWEEP && sSums.frames == SHOT_FRAME) {
        char path[96];

        snprintf(path, sizeof(path), WL4_3DS_DATA_DIR "debug/bench-%d-%d-%d.bmp", sRoom.passage, sRoom.stage,
                 sRoom.room);
        Screenshot3dsSave(path, NULL);
    }
    sSums.game += frame->game;
    sSums.video += frame->video;
    sSums.wait += frame->wait;
    sSums.audio += frame->audio + frame->save;
    if (work > sSums.workMax) {
        sSums.workMax = work;
        sSums.worst = *frame;
    }
}
