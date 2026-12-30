// SITE commands of the in-game FTP server (debug_link_3ds.h). After Minish Cap's
// debug_link_3ds.c: the request hand-over to the main thread, KEYS, PEEK and POKE are its code.

#include "debug_link_3ds.h"

#include "bench_3ds.h"
#include "bottom_3ds.h"
#include "drops_3ds.h"

#include "ftp_server_3ds.h"
#include "os_3ds.h"
#include "port/frame.h"
#include "port/gba_io.h"
#include "port/host_address.h"
#include "port/profile.h"
#include "port/view.h"
#include "screenshot_3ds.h"
#include "video_3ds.h"
#include "states_3ds.h"
#include "stereo_3ds.h"
#include "gpu/port_ppu_gpu_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* A request the main thread never takes (game hung). Not an enum: 5e9 does not fit in an int. */
#define LINK_WAIT_NS 5000000000LL
#define LINK_WAIT_SLICE_NS 50000000LL

// The game's modes (port/generated/gba_symbols.s), for SITE STATE.
#define GBA_MAIN_GAME_MODE 0x03000C3Au
#define GBA_SUB_GAME_MODE 0x03000C3Cu

enum {
    LINK_PEEK_MAX = 256,
    LINK_RESULT_MAX = 600,
};

typedef enum LinkOp {
    LINK_OP_NONE,
    LINK_OP_SHOT,
    LINK_OP_POKE,
    LINK_OP_TOUCH,
    LINK_OP_STATE_SAVE,
    LINK_OP_STATE_LOAD,
    LINK_OP_STATE_LIST,
    LINK_OP_BENCH,
    LINK_OP_BENCH_STOP,
} LinkOp;

/* One request at a time: the FTP server serves one client and one command. */
static LightLock sLock = 1; /* LightLock_Init's value, so no init call is needed */
static LightEvent sDone;
static bool sDoneReady;
static volatile LinkOp sOp;
static uintptr_t sPokeAddress;
static uint8_t sPokeBytes[LINK_PEEK_MAX];
static unsigned sPokeLength;
static int sTouchX, sTouchY;
static uint32_t sStateId;
static struct Bench3dsOptions sBench;
static char sResult[LINK_RESULT_MAX];
static volatile unsigned sFps, sShown, sGameMs, sVideoMs, sWaitMs, sAudioMs;
// port/profile.h: the parts' ticks, summed over a second and then shown (in ms) by SITE STATE.
static uint64_t sProfileTicks[PORT_PROFILE_COUNT];
static volatile unsigned sProfileMs[PORT_PROFILE_COUNT];
// The last second's worst frame of CPU work, frames late (more than a refresh), and the GPU's
// average and worst drawing time, in tenths of a ms.
static volatile unsigned sWorstTenths, sWorstGame, sLate, sGpuAverage, sGpuWorst;

#ifdef PPU_GPU3DS_PROFILE
#include "port_ppu_gpu_3ds.h"
#include "port_ppu_gpu_3ds_model.h"

static const char *const kPhaseNames[PPU_GPU3DS_PHASE_COUNT] = {
    "bands", "merge", "maps", "mapsig", "mapretain", "scene", "objwin", "regions", "bg", "obj", "decode",
    "ringdigest", "ringcells",
};
static double sPhaseLast[PPU_GPU3DS_PHASE_COUNT], sPhaseSum[PPU_GPU3DS_PHASE_COUNT],
    sPhaseWorst[PPU_GPU3DS_PHASE_COUNT];
static unsigned long long sPhaseWorstVideo;
// What SITE PHASES shows: the last whole second, in microseconds.
static volatile unsigned sPhaseSumUs[PPU_GPU3DS_PHASE_COUNT], sPhaseWorstUs[PPU_GPU3DS_PHASE_COUNT],
    sPhaseWorstVideoUs;

void DebugLink_FramePhases(unsigned long long videoTicks)
{
    double frame[PPU_GPU3DS_PHASE_COUNT];
    unsigned int i;

    for (i = 0; i < PPU_GPU3DS_PHASE_COUNT; i++) {
        frame[i] = gPpuGpu3DSPhase[i] - sPhaseLast[i];
        sPhaseLast[i] = gPpuGpu3DSPhase[i];
        sPhaseSum[i] += frame[i];
    }
    if (videoTicks > sPhaseWorstVideo) {
        sPhaseWorstVideo = videoTicks;
        memcpy(sPhaseWorst, frame, sizeof(frame));
    }
}

static void PhasesSecond(void)
{
    unsigned int i;

    for (i = 0; i < PPU_GPU3DS_PHASE_COUNT; i++) {
        sPhaseSumUs[i] = (unsigned)(sPhaseSum[i] * 1000.0 / CPU_TICKS_PER_MSEC);
        sPhaseWorstUs[i] = (unsigned)(sPhaseWorst[i] * 1000.0 / CPU_TICKS_PER_MSEC);
        sPhaseSum[i] = sPhaseWorst[i] = 0.0;
    }
    sPhaseWorstVideoUs = (unsigned)(sPhaseWorstVideo * 1000 / CPU_TICKS_PER_MSEC);
    sPhaseWorstVideo = 0;
}
#endif



/* Injected buttons, written by the FTP thread, read by the main thread. */
static volatile uint32_t sKeysMask;
static volatile uint32_t sKeysFrames; /* frames still to hold, set by KEYS */
static volatile bool sKeysNew;        /* KEYS arrived: start counting from the next poll */
static uint32_t sKeysLeft;
static uint32_t sKeysWasHeld;

static const struct {
    const char *name;
    uint32_t mask;
} kKeys[] = {
    { "A", KEY_A },         { "B", KEY_B },           { "X", KEY_X },    { "Y", KEY_Y },
    { "L", KEY_L },         { "R", KEY_R },           { "ZL", KEY_ZL },  { "ZR", KEY_ZR },
    { "START", KEY_START }, { "SELECT", KEY_SELECT }, { "UP", KEY_DUP }, { "DOWN", KEY_DDOWN },
    { "LEFT", KEY_DLEFT },  { "RIGHT", KEY_DRIGHT },
};

/* "A+B+LEFT" or "NONE", up to the first space. */
static bool ParseKeys(const char *text, uint32_t *mask)
{
    *mask = 0;
    if (!strncasecmp(text, "NONE", 4) && (text[4] == 0 || text[4] == ' '))
        return true;
    while (*text && *text != ' ') {
        size_t n = strcspn(text, "+ ");
        bool found = false;
        for (unsigned i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++) {
            if (strlen(kKeys[i].name) == n && !strncasecmp(text, kKeys[i].name, n)) {
                *mask |= kKeys[i].mask;
                found = true;
            }
        }
        if (!found)
            return false;
        text += n;
        if (*text == '+')
            text++;
    }
    return *mask != 0;
}

/* Is the whole range mapped (and writable, for POKE) in this process? */
static bool MemoryOk(uintptr_t address, unsigned length, bool write)
{
    uintptr_t end = address + length;

    while (address < end) {
        MemInfo info;
        PageInfo page;
        if (R_FAILED(svcQueryMemory(&info, &page, address)) || info.state == MEMSTATE_FREE
            || !(info.perm & MEMPERM_READ) || (write && !(info.perm & MEMPERM_WRITE)))
            return false;
        address = info.base_addr + info.size;
    }
    return true;
}

static int ParseHex(const char *text, uint8_t *out, unsigned cap)
{
    unsigned n = 0;
    while (text[0] && text[1] && n < cap) {
        unsigned value;
        if (sscanf(text, "%2x", &value) != 1)
            return -1;
        out[n++] = (uint8_t)value;
        text += 2;
    }
    return text[0] ? -1 : (int)n;
}

/* Hands the request to the main thread and waits for its result line. */
static void RunOnMainThread(LinkOp op, char *reply, unsigned cap)
{
    bool done = false;

    LightLock_Lock(&sLock);
    if (!sDoneReady) {
        LightEvent_Init(&sDone, RESET_ONESHOT);
        sDoneReady = true;
    }
    LightEvent_Clear(&sDone);
    sResult[0] = 0;
    __atomic_store_n(&sOp, op, __ATOMIC_RELEASE);
    /* In slices, giving up as soon as the server stops (FtpServer_Stop runs on the main thread). */
    for (long long waited = 0; waited < LINK_WAIT_NS && FtpServer_Running(); waited += LINK_WAIT_SLICE_NS) {
        if (LightEvent_WaitTimeout(&sDone, LINK_WAIT_SLICE_NS) == 0) {
            done = true;
            break;
        }
    }
    if (!done) {
        __atomic_store_n(&sOp, LINK_OP_NONE, __ATOMIC_RELEASE);
        snprintf(reply, cap, "451 The game did not take the request (stopped?).");
    } else {
        snprintf(reply, cap, "%s", sResult);
    }
    LightLock_Unlock(&sLock);
}

// SITE CORE1 <limit %> <work ms> [runs]: how long a piece of work takes on core 1 under the
// app's time limit there, against the same work on core 0 (measured first, at a priority above
// the game's). Experimental, for planning work on the second core of an Old 3DS.
static volatile uint32_t sProbeSink;

static void ProbeBusy(void *arg)
{
    uint32_t n = (uint32_t)(uintptr_t)arg, x = 1;
    for (uint32_t i = 0; i < n; i++)
        x = x * 1664525u + 1013904223u;
    sProbeSink = x;
}

static u64 ProbeRun(int core, s32 priority, uint32_t iterations)
{
    u64 t0 = svcGetSystemTick();
    Thread thread = threadCreate(ProbeBusy, (void *)(uintptr_t)iterations, 8 * 1024, priority, core, false);
    if (thread == NULL)
        return 0;
    threadJoin(thread, U64_MAX);
    threadFree(thread);
    return svcGetSystemTick() - t0;
}

static void Core1Probe(const char *args, char *reply, unsigned cap)
{
    unsigned limit = 30, ms = 3, runs = 5, n = 0;
    u32 before = 0;
    s32 main = 0x30;
    Result rc;
    u64 calibrate;
    uint32_t perMs;
    int used;

    sscanf(args, "%u %u %u", &limit, &ms, &runs);
    if (runs > 20)
        runs = 20;
    APT_GetAppCpuTimeLimit(&before);
    rc = APT_SetAppCpuTimeLimit(limit);
    svcGetThreadPriority(&main, CUR_THREAD_HANDLE);
    // 2^20 iterations on core 0, above the game, for the iterations a millisecond.
    calibrate = ProbeRun(0, 0x18, 1u << 20);
    if (calibrate == 0) {
        snprintf(reply, cap, "451 No probe thread on core 0.");
        return;
    }
    perMs = (uint32_t)((((u64)1 << 20) * CPU_TICKS_PER_MSEC) / calibrate);
    used = snprintf(reply, cap, "200 limit %lu->%u rc=%08lX core0 %lu it/ms; core1 %u ms of work took (us):",
                    (unsigned long)before, limit, (unsigned long)rc, (unsigned long)perMs, ms);
    for (n = 0; n < runs && used > 0 && (unsigned)used < cap; n++) {
        u64 t = ProbeRun(1, 0x18, perMs * ms);
        if (t == 0) {
            used += snprintf(reply + used, cap - used, " no thread");
            break;
        }
        used += snprintf(reply + used, cap - used, " %lu", (unsigned long)(t * 1000u / CPU_TICKS_PER_MSEC));
    }
}

bool DebugLink_Command(const char *verb, const char *args, char *reply, unsigned cap)
{
    if (!args)
        args = "";
    if (!strcmp(verb, "KEYS")) {
        uint32_t mask;
        const char *frames;
        long n;
        if (!ParseKeys(args, &mask)) {
            snprintf(reply, cap, "501 KEYS <A+B+LEFT...|NONE> [frames]");
            return true;
        }
        frames = strchr(args, ' ');
        n = frames ? strtol(frames + 1, NULL, 10) : 1;
        if (n < 1)
            n = 1;
        sKeysMask = mask;
        sKeysFrames = (uint32_t)n;
        __atomic_store_n(&sKeysNew, true, __ATOMIC_RELEASE);
        snprintf(reply, cap, "200 Holding %s for %ld frames.", args, n);
        return true;
    }
    if (!strcmp(verb, "SHOT")) {
        RunOnMainThread(LINK_OP_SHOT, reply, cap);
        return true;
    }
    if (!strcmp(verb, "STEREO")) {
        int on;
        if (sscanf(args, "%d", &on) != 1) {
            snprintf(reply, cap, "501 STEREO <0|1>");
            return true;
        }
        Stereo3DS_SetForce(on != 0);
        snprintf(reply, cap, "200 3D slider %s", on ? "forced up" : "as it is");
        return true;
    }
    if (!strcmp(verb, "GPU")) {
        // The frames the renderer could not build (the screen kept the last picture), and why.
        struct Video3dsStats video;
        PortPpuGpu3DSStats gpu;
        Video3dsGetStats(&video);
        PortPpuGpu3DS_GetStats(&gpu);
        snprintf(reply, cap,
                 "200 frames=%lu drawn=%lu failed=%lu dropped=%lu skipped=%lu | build failures: arguments %llu"
                 " unsupported %llu capacity %llu atlas %llu geometry %llu",
                 video.frames, video.drawn, video.failed, video.dropped, video.skipped,
                 (unsigned long long)gpu.buildFailures[PPU_GPU3DS_BUILD_ARGUMENTS],
                 (unsigned long long)gpu.buildFailures[PPU_GPU3DS_BUILD_UNSUPPORTED],
                 (unsigned long long)gpu.buildFailures[PPU_GPU3DS_BUILD_CAPACITY],
                 (unsigned long long)gpu.buildFailures[PPU_GPU3DS_BUILD_ATLAS_FULL],
                 (unsigned long long)gpu.buildFailures[PPU_GPU3DS_BUILD_GEOMETRY]);
        return true;
    }
    if (!strcmp(verb, "STATE")) {
        unsigned long back[3], kernelTraps, patched, unpatched;
        Os3dsFaultBack(back);
        Os3dsPatchStats(&kernelTraps, &patched, &unpatched);
        const volatile uint8_t *main = (const volatile uint8_t *)PortHostAddress(GBA_MAIN_GAME_MODE);
        const volatile uint8_t *sub = (const volatile uint8_t *)PortHostAddress(GBA_SUB_GAME_MODE);
        snprintf(reply, cap,
                 "200 frame=%u steps=%u fps=%u shown=%u fullview=%d view=%dx%d mode=%u submode=%u 3d=%d%s ms/s game=%u video=%u wait=%u audio=%u"
                 " | sound=%u apu=%u hblank=%u build=%u draw=%u bottom=%u logic=%u | ktraps=%lu patched=%lu"
                 " unpatched=%lu skip=%u | worst=%u.%u (game %u.%u) late=%u gpu=%u.%u gpuworst=%u.%u | fault pc+0 %lu -8 %lu -4 %lu",
                 PortFrameCount(), PortFrameSteps(), sFps, sShown, PortViewFullViewOption(), PortViewWidth(),
                 PortViewHeight(), *main, *sub, Stereo3DS_Active() ? (Stereo3DS_HasDepth() ? 2 : 1) : 0,
                 Stereo3DS_Forced() ? "f" : "", sGameMs, sVideoMs, sWaitMs, sAudioMs,
                 sProfileMs[PORT_PROFILE_SOUND_MAIN], sProfileMs[PORT_PROFILE_APU], sProfileMs[PORT_PROFILE_HBLANK],
                 sProfileMs[PORT_PROFILE_VIDEO_BUILD], sProfileMs[PORT_PROFILE_VIDEO_DRAW],
                 sProfileMs[PORT_PROFILE_VIDEO_BOTTOM], sProfileMs[PORT_PROFILE_GAME_LOGIC], kernelTraps, patched,
                 unpatched, gPortPerfSkip, sWorstTenths / 10, sWorstTenths % 10, sWorstGame / 10, sWorstGame % 10, sLate, sGpuAverage / 10,
                 sGpuAverage % 10, sGpuWorst / 10, sGpuWorst % 10, back[0], back[1], back[2]);
        return true;
    }
    if (!strcmp(verb, "PEEK")) {
        unsigned long address = 0, length = 0;
        const uint8_t *p;
        int n;
        if (sscanf(args, "%lx %lu", &address, &length) != 2 || length == 0 || length > LINK_PEEK_MAX) {
            snprintf(reply, cap, "501 PEEK <hex address> <length 1-%d>", LINK_PEEK_MAX);
            return true;
        }
        if (address >= 0x04000000ul && address + length <= 0x04000000ul + PORT_IO_SIZE)
            address = (unsigned long)(uintptr_t)(PortIoHost() + (address - 0x04000000ul)); /* never traps */
        else
            address = PortHostAddress(address);
        if (!MemoryOk((uintptr_t)address, (unsigned)length, false)) {
            snprintf(reply, cap, "550 Not readable.");
            return true;
        }
        n = snprintf(reply, cap, "200 ");
        p = (const uint8_t *)(uintptr_t)address;
        for (unsigned long i = 0; i < length && (unsigned)n + 3 < cap; ++i)
            n += snprintf(reply + n, cap - (unsigned)n, "%02x", p[i]);
        return true;
    }
    if (!strcmp(verb, "POKE")) {
        unsigned long address = 0;
        char hex[2 * LINK_PEEK_MAX + 1];
        int length;
        if (sscanf(args, "%lx %512s", &address, hex) != 2 || (length = ParseHex(hex, sPokeBytes, LINK_PEEK_MAX)) <= 0) {
            snprintf(reply, cap, "501 POKE <hex address> <hex bytes>");
            return true;
        }
        address = PortHostAddress(address);
        if (!MemoryOk((uintptr_t)address, (unsigned)length, true)) {
            snprintf(reply, cap, "550 Not writable.");
            return true;
        }
        sPokeAddress = (uintptr_t)address;
        sPokeLength = (unsigned)length;
        RunOnMainThread(LINK_OP_POKE, reply, cap);
        return true;
    }
    if (!strcmp(verb, "PHASES")) {
#ifdef PPU_GPU3DS_PROFILE
        int n = snprintf(reply, cap, "200 us, last second (slowest video frame %u):", sPhaseWorstVideoUs);
        unsigned int i;
        for (i = 0; i < PPU_GPU3DS_PHASE_COUNT && n > 0 && (unsigned)n < cap; i++)
            n += snprintf(reply + n, cap - n, " %s=%u(%u)", kPhaseNames[i], sPhaseSumUs[i], sPhaseWorstUs[i]);
        if (n > 0 && (unsigned)n < cap)
        {
            // Totals since the start: map rebuilds by reason (new, tilemap, palette, tiles, window).
            PortPpuGpu3DSStats gpu;
            PortPpuGpu3DS_GetStats(&gpu);
            if (n > 0 && (unsigned)n < cap)
                n += snprintf(reply + n, cap - n, " commitus=%llu", (unsigned long long)(gpu.flushTicks / CPU_TICKS_PER_USEC));
            if (n > 0 && (unsigned)n < cap)
                n += snprintf(reply + n, cap - n, " miss=%lu,%lu,%lu,%lu,%lu,%lu refreshes=%lu patches=%lu rebuilds=%lu,%lu,%lu,%lu,%lu",
                              (unsigned long)gPpuGpu3DSPatchMiss[0], (unsigned long)gPpuGpu3DSPatchMiss[1],
                              (unsigned long)gPpuGpu3DSPatchMiss[2], (unsigned long)gPpuGpu3DSPatchMiss[3],
                              (unsigned long)gPpuGpu3DSPatchMiss[4], (unsigned long)gPpuGpu3DSPatchMiss[5],
                              (unsigned long)gpu.mapRefreshes, (unsigned long)gPpuGpu3DSMapPatches,
                              (unsigned long)gpu.mapRebuildReason[0], (unsigned long)gpu.mapRebuildReason[1],
                              (unsigned long)gpu.mapRebuildReason[2], (unsigned long)gpu.mapRebuildReason[3],
                              (unsigned long)gpu.mapRebuildReason[4]);
            // The last frame's bands and vertices, and the batches drawn since the start.
            if (n > 0 && (unsigned)n < cap)
                n += snprintf(reply + n, cap - n, " bandsn=%lu verts=%lu batches=%llu",
                              (unsigned long)gpu.lastBands, (unsigned long)gpu.lastVertices,
                              (unsigned long long)gpu.batches);
            // Ring cells looked at, decoded (of them copied from the memo) and chunks gone stale, since the start.
            if (n > 0 && (unsigned)n < cap)
                n += snprintf(reply + n, cap - n, " ring rowskips=%lu visits=%lu cells=%lu memo=%lu stale=%lu",
                              (unsigned long)gPpuGpu3DSRingRowSkips, (unsigned long)gPpuGpu3DSRingVisits, (unsigned long)gPpuGpu3DSRingCells,
                              (unsigned long)gPpuGpu3DSRingMemoHits, (unsigned long)gPpuGpu3DSRingStale);
            {
                extern void PortPpuGpu3DS_BatchHistogram(uint32_t out[9]);
                uint32_t h[9];
                PortPpuGpu3DS_BatchHistogram(h);
                if (n > 0 && (unsigned)n < cap)
                    n += snprintf(reply + n, cap - n, " last=%lu bg=%lu,%lu,%lu,%lu obj=%lu bd=%lu fx=%lu same=%lu",
                                  (unsigned long)h[8], (unsigned long)h[0], (unsigned long)h[1], (unsigned long)h[2],
                                  (unsigned long)h[3], (unsigned long)h[4], (unsigned long)h[5], (unsigned long)h[6],
                                  (unsigned long)h[7]);
            }
        }
        if (n > 0 && (unsigned)n < cap)
            snprintf(reply + n, cap - n, " ringwhy=%u%u%u%u", (unsigned)gPpuGpu3DSRingWhy[0],
                     (unsigned)gPpuGpu3DSRingWhy[1], (unsigned)gPpuGpu3DSRingWhy[2], (unsigned)gPpuGpu3DSRingWhy[3]);
#else
        snprintf(reply, cap, "502 A PROFILE=1 build has the renderer's phases.");
#endif
        return true;
    }
#ifdef PPU_GPU3DS_PROFILE
    if (!strcmp(verb, "RINGS")) {
        gPpuGpu3DSRingDisable = (uint8_t)strtoul(args, NULL, 0);
        snprintf(reply, cap, "200 BG rings off for layers 0x%x.", (unsigned)gPpuGpu3DSRingDisable);
        return true;
    }
#endif
    if (!strcmp(verb, "PERF")) {
        gPortPerfSkip = (unsigned)strtoul(args, NULL, 0);
        snprintf(reply, cap, "200 Skipping 0x%x (1 APU, 2 HBlank handler, 4 timed DMA).", gPortPerfSkip);
        return true;
    }
    if (!strcmp(verb, "STATESAVE")) {
        RunOnMainThread(LINK_OP_STATE_SAVE, reply, cap);
        return true;
    }
    if (!strcmp(verb, "STATELIST")) {
        RunOnMainThread(LINK_OP_STATE_LIST, reply, cap);
        return true;
    }
    if (!strcmp(verb, "STATELOAD")) {
        unsigned long id = strtoul(args, NULL, 10);
        if (id == 0) {
            snprintf(reply, cap, "501 STATELOAD <id> (SITE STATELIST gives them)");
            return true;
        }
        sStateId = (uint32_t)id;
        RunOnMainThread(LINK_OP_STATE_LOAD, reply, cap);
        return true;
    }
    if (!strcmp(verb, "DROPS")) {
        // The frame drop log, written from this thread (drops_3ds.c keeps it under a lock).
        int n;
        mkdir(WL4_3DS_DATA_DIR "debug", 0777);
        n = Drops3dsWrite(WL4_3DS_DATA_DIR "debug/drops.txt");
        if (n < 0)
            snprintf(reply, cap, "550 Could not write debug/drops.txt.");
        else
            snprintf(reply, cap, "200 %d seconds in /3ds/Wario Land 4 3DS/debug/drops.txt", n);
        return true;
    }
    if (!strcmp(verb, "BENCH")) {
        // SITE BENCH: how far it is. SITE BENCH <stage id|ALL> [FV] [3D] [ESCAPE]: starts it.
        if (args[0] == 0) {
            Bench3dsStatus(reply, cap);
        } else if (!strncasecmp(args, "STOP", 4)) {
            RunOnMainThread(LINK_OP_BENCH_STOP, reply, cap);
        } else {
            Bench3dsParse(args, &sBench);
            RunOnMainThread(LINK_OP_BENCH, reply, cap);
        }
        return true;
    }
    if (!strcmp(verb, "CORE1")) {
        Core1Probe(args, reply, cap);
        return true;
    }
    if (!strcmp(verb, "SLOW")) {
        // Extra work for each drawn frame, to try the frame skip on a scene that cannot keep 60.
        gVideo3dsExtraUs = (unsigned)strtoul(args, NULL, 0);
        snprintf(reply, cap, "200 Each drawn frame takes %u us more.", gVideo3dsExtraUs);
        return true;
    }
    if (!strcmp(verb, "TOUCH")) {
        if (sscanf(args, "%d %d", &sTouchX, &sTouchY) != 2 || sTouchX < 0 || sTouchX > 319 || sTouchY < 0
            || sTouchY > 239) {
            snprintf(reply, cap, "501 TOUCH <x 0-319> <y 0-239>");
            return true;
        }
        RunOnMainThread(LINK_OP_TOUCH, reply, cap);
        return true;
    }
    return false;
}

static void RunRequest(LinkOp op)
{
    switch (op) {
    case LINK_OP_SHOT:
        mkdir(WL4_3DS_DATA_DIR "debug", 0777);
        if (Screenshot3dsSave(WL4_3DS_DATA_DIR "debug/shot-top.bmp", WL4_3DS_DATA_DIR "debug/shot-bottom.bmp"))
            snprintf(sResult, sizeof(sResult), "200 /3ds/Wario Land 4 3DS/debug/shot-top.bmp shot-bottom.bmp");
        else
            snprintf(sResult, sizeof(sResult), "550 Could not write the screenshots.");
        break;
    case LINK_OP_POKE:
        memcpy((void *)sPokeAddress, sPokeBytes, sPokeLength);
        snprintf(sResult, sizeof(sResult), "200 Wrote %u bytes.", sPokeLength);
        break;
    case LINK_OP_TOUCH:
        Bottom3dsTap(sTouchX, sTouchY);
        snprintf(sResult, sizeof(sResult), "200 Tapped %d,%d.", sTouchX, sTouchY);
        break;
    case LINK_OP_STATE_SAVE:
        States3dsSaveNow(sResult, sizeof(sResult));
        break;
    case LINK_OP_STATE_LOAD:
        States3dsLoadNow(sStateId, sResult, sizeof(sResult));
        break;
    case LINK_OP_BENCH:
        Bench3dsStart(&sBench, sResult, sizeof(sResult));
        break;
    case LINK_OP_BENCH_STOP:
        Bench3dsStop();
        snprintf(sResult, sizeof(sResult), "200 Stopped; SITE RESTART gives the game back.");
        break;
    case LINK_OP_STATE_LIST:
        States3dsList(sResult, sizeof(sResult));
        break;
    default:
        return;
    }
}

void DebugLink_Poll(uint32_t *held, uint32_t *down)
{
    uint32_t inject;
    LinkOp op;

    if (__atomic_exchange_n(&sKeysNew, false, __ATOMIC_ACQ_REL)) {
        sKeysLeft = sKeysFrames;
        sKeysWasHeld = 0; /* a new KEYS presses again, even the same buttons */
    }
    inject = sKeysLeft ? sKeysMask : 0;
    if (sKeysLeft)
        sKeysLeft--;
    *held |= inject;
    *down |= inject & ~sKeysWasHeld;
    sKeysWasHeld = inject;

    op = __atomic_exchange_n(&sOp, LINK_OP_NONE, __ATOMIC_ACQ_REL);
    if (op != LINK_OP_NONE) {
        RunRequest(op);
        LightEvent_Signal(&sDone);
    }
}

void DebugLink_SetFps(unsigned fps, unsigned shown)
{
    sFps = fps;
    sShown = shown;
}

uint64_t PortProfileTicks(void)
{
    return svcGetSystemTick();
}

void PortProfileAdd(enum PortProfileSlot slot, uint64_t ticks)
{
    sProfileTicks[slot] += ticks;
}

void DebugLink_SetFrameStats(unsigned worstTenths, unsigned worstGameTenths, unsigned late, unsigned gpuAverageTenths,
                             unsigned gpuWorstTenths)
{
    sWorstTenths = worstTenths;
    sWorstGame = worstGameTenths;
    sLate = late;
    sGpuAverage = gpuAverageTenths;
    sGpuWorst = gpuWorstTenths;
}

void DebugLink_SetTimes(unsigned gameMs, unsigned videoMs, unsigned waitMs, unsigned audioMs)
{
    unsigned int i;

#ifdef PPU_GPU3DS_PROFILE
    PhasesSecond();
#endif

    for (i = 0; i < PORT_PROFILE_COUNT; i++) {
        sProfileMs[i] = (unsigned)(sProfileTicks[i] / CPU_TICKS_PER_MSEC);
        sProfileTicks[i] = 0;
    }
    sWaitMs = waitMs;
    sGameMs = gameMs;
    sVideoMs = videoMs;
    sAudioMs = audioMs;
}
