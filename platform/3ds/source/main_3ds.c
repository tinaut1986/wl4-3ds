// Wario Land 4 on the 3DS: start-up, the frame loop and the bottom-screen status.
//
// This is the P2 skeleton (docs/PLAN.md): it loads the player's ROM, runs the game on its
// coroutine with the PC port's I/O, DMA and interrupt model, and shows on the bottom screen how
// the run goes; the top screen is drawn by the GPU renderer (video_3ds.c), the sound goes to
// NDSP (audio_3ds.c).

#include <3ds.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#include "gba/gba_hw.h"
#include "os_3ds.h"
#include "port/audio.h"
#include "drops_3ds.h"
#include "port/frame.h"
#include "port/gba_functions.h"
#include "port/gba_io.h"
#include "port/gba_memory.h"
#include "port/host_address.h"
#include "port/ppu.h"
#include "port/rom.h"
#include "port/save.h"
#include "port/view.h"
#include "ppu_lines_3ds.h"
#include "video_3ds.h"
#include "audio_3ds.h"
#include "bench_3ds.h"
#include "bottom_3ds.h"
#include "bottom_game_3ds.h"
#include "settings_3ds.h"
#include "states_3ds.h"
#include "debug_link_3ds.h"
#include "ftp_server_3ds.h"
#include "port/input_script.h"

#define REG_KEYINPUT 0x130
#define KEYS_ALL 0x3FF

static PrintConsole sConsole;
static int sConsoleReady;
static FILE *sLog;
static bool sReplay;  // input.keys is pressed (main)
static LightLock sLogLock = 1; // LightLock_Init's value

// While the game runs, log lines go to a buffer and a thread writes them: a write to the SD card
// waits ~11 ms for the card, which on the main thread made a frame late at every key change
// (LogPath). The thread is above the main one, so a main thread stuck in a loop does not hold the
// lines back; while it waits for the card, the main thread runs. Before the thread starts and
// after it stops, lines are written at once.
#define LOG_PENDING 8192
static char sLogPending[LOG_PENDING];
static unsigned sLogPendingLength;
static LightLock sLogFileLock = 1;  // the file and sLog: one writer at a time
static LightEvent sLogEvent;
static volatile bool sLogWriterRun;
static Thread sLogWriter;

static void LogOpen(void)
{
    if (sLog == NULL) {
        // The last run's log survives one start, for a run that froze the console.
        remove(WL4_3DS_DATA_DIR "log-prev.txt");
        rename(WL4_3DS_DATA_DIR "log.txt", WL4_3DS_DATA_DIR "log-prev.txt");
        sLog = fopen(WL4_3DS_DATA_DIR "log.txt", "w");
    }
}

// Writes the buffered lines; they are taken from the buffer first, so sLogLock is not held
// while the card is written.
static void LogFlushPending(void)
{
    static char chunk[LOG_PENDING];
    unsigned length;

    LightLock_Lock(&sLogFileLock);
    LightLock_Lock(&sLogLock);
    length = sLogPendingLength;
    memcpy(chunk, sLogPending, length);
    sLogPendingLength = 0;
    LightLock_Unlock(&sLogLock);
    if (length > 0) {
        LogOpen();
        if (sLog != NULL) {
            fwrite(chunk, 1, length, sLog);
            fflush(sLog);
        }
    }
    LightLock_Unlock(&sLogFileLock);
}

static void LogWriter(void *arg)
{
    (void)arg;
    while (sLogWriterRun) {
        LightEvent_Wait(&sLogEvent);
        LogFlushPending();
    }
    LogFlushPending();
}

static void LogWriterStart(void)
{
    s32 priority = 0x30;

    LightEvent_Init(&sLogEvent, RESET_ONESHOT);
    sLogWriterRun = true;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    sLogWriter = threadCreate(LogWriter, NULL, 8 * 1024, priority > 0x18 ? priority - 1 : 0x18, 0, false);
    if (sLogWriter == NULL)
        sLogWriterRun = false;
}

static void LogWriterStop(void)
{
    if (sLogWriter != NULL) {
        sLogWriterRun = false;
        LightEvent_Signal(&sLogEvent);
        threadJoin(sLogWriter, U64_MAX);
        threadFree(sLogWriter);
        sLogWriter = NULL;
    }
    LogFlushPending();
}

static void LogToFile(const char *format, va_list args)
{
    char line[256];
    int n = vsnprintf(line, sizeof(line) - 1, format, args);

    if (n < 0)
        return;
    if (n > (int)sizeof(line) - 2)
        n = sizeof(line) - 2;
    line[n++] = '\n';
    LightLock_Lock(&sLogLock);
    if (sLogWriterRun && sLogPendingLength + n <= LOG_PENDING) {
        memcpy(sLogPending + sLogPendingLength, line, n);
        sLogPendingLength += n;
        LightLock_Unlock(&sLogLock);
        LightEvent_Signal(&sLogEvent);
        return;
    }
    LightLock_Unlock(&sLogLock);
    // No writer, or the buffer is full: the buffered lines, then this one, now.
    LogFlushPending();
    LightLock_Lock(&sLogFileLock);
    LogOpen();
    if (sLog != NULL) {
        fwrite(line, 1, n, sLog);
        fflush(sLog);
    }
    LightLock_Unlock(&sLogFileLock);
}

void Os3dsLogQuiet(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    LogToFile(format, args);
    va_end(args);
}

void Os3dsLog(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    LogToFile(format, args);
    va_end(args);
    if (Bottom3dsActive()) {
        char line[96];
        va_start(args, format);
        vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        Bottom3dsLogLine(line);
    } else if (sConsoleReady) {
        va_start(args, format);
        vprintf(format, args);
        va_end(args);
        putchar('\n');
    }
}

void Os3dsCrashReport(const char *text)
{
    FILE *f;

    // The buffered log lines, unless the crash came while the log was being written.
    if (LightLock_TryLock(&sLogFileLock) == 0) {
        if (LightLock_TryLock(&sLogLock) == 0) {
            LightLock_Unlock(&sLogLock);
            LightLock_Unlock(&sLogFileLock);
            LogFlushPending();
        } else {
            LightLock_Unlock(&sLogFileLock);
        }
    }
    f = fopen(WL4_3DS_DATA_DIR "crash.txt", "w");

    if (f != NULL) {
        fputs(text, f);
        fclose(f);
    }
    if (sConsoleReady) {
        // The GPU may have had the bottom screen (bottom_3ds.c): the console takes it back.
        if (Bottom3dsActive())
            consoleInit(GFX_BOTTOM, &sConsole);
        consoleSelect(&sConsole);
        printf("\x1b[2J\x1b[0;0H%s\nSaved to crash.txt. Hold START+SELECT to quit.\n", text);
        gfxFlushBuffers();
        gfxSwapBuffers();
        for (;;) {
            hidScanInput();
            if ((hidKeysHeld() & (KEY_START | KEY_SELECT)) == (KEY_START | KEY_SELECT))
                break;
            gspWaitForVBlank();
        }
    }
    svcExitProcess();
}

// --- The game -----------------------------------------------------------------------------------

void AgbMain(void);
void irq_handler(void);

// What crt0's _start does after setting up the stacks: it points the interrupt vector at
// irq_handler in the ROM, calls AgbMain, and starts again if AgbMain returns.
static void GameEntry(void)
{
    for (;;) {
        *(volatile uint32_t *)PortHostAddress(0x03007FFCu) = PortNativeFunctionToGba(irq_handler) & ~1u;
        AgbMain();
    }
}

// GBA KEYINPUT has the same ten bits, in the same order, as the 3DS's A, B, SELECT, START,
// D-pad, R and L. The Circle Pad doubles the D-pad; X and Y double A and B.
static uint16_t ReadKeys(u32 held)
{
    uint16_t keys = (uint16_t)(held & KEYS_ALL);

    if (held & KEY_CPAD_RIGHT)
        keys |= KEY_DRIGHT;
    if (held & KEY_CPAD_LEFT)
        keys |= KEY_DLEFT;
    if (held & KEY_CPAD_UP)
        keys |= KEY_DUP;
    if (held & KEY_CPAD_DOWN)
        keys |= KEY_DDOWN;
    if (held & KEY_X)
        keys |= KEY_A;
    if (held & KEY_Y)
        keys |= KEY_B;
    return keys;
}

// The way the game went, in log.txt: each change of the keys, as a line of the PC build's input
// script (port/include/port/input_script.h: "STEP KEYS", main-loop steps), and each change of
// the game mode, passage, stage or room. Enough to replay a console crash on the PC.
static void LogPath(uint16_t keys)
{
    static const char *const kNames[10] = { "A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L" };
    static uint16_t sKeys;
    static struct BottomGame sLast;
    static bool sLastValid;
    struct BottomGame game;

    if (keys != sKeys) {
        char text[64];
        int n = 0, i;
        for (i = 0; i < 10; i++)
            if (keys & (1u << i))
                n += snprintf(text + n, sizeof(text) - n, "%s%s", n ? "+" : "", kNames[i]);
        Os3dsLogQuiet("%u %s", PortFrameSteps() + 1, n ? text : "-");
        sKeys = keys;
    }
    BottomGameRead(&game);
    if (!sLastValid || game.mainMode != sLast.mainMode || game.passage != sLast.passage || game.stage != sLast.stage
        || game.room != sLast.room) {
        Os3dsLogQuiet("# step %u mode %d/%d passage %u stage %u room %u", PortFrameSteps(), game.mainMode,
                      game.subMode, game.passage, game.stage, game.room);
        sLast = game;
        sLastValid = true;
    }
}

// The ROM: rom.gba in the data folder, or else the first .gba file there.
static int FindRom(char *path, size_t size)
{
    struct stat st;
    struct dirent *entry;
    DIR *dir;

    snprintf(path, size, "%srom.gba", WL4_3DS_DATA_DIR);
    if (stat(path, &st) == 0)
        return 0;
    dir = opendir(WL4_3DS_DATA_DIR);
    if (dir == NULL)
        return -1;
    while ((entry = readdir(dir)) != NULL) {
        size_t n = strlen(entry->d_name);
        if (n > 4 && strcasecmp(entry->d_name + n - 4, ".gba") == 0) {
            snprintf(path, size, "%s%s", WL4_3DS_DATA_DIR, entry->d_name);
            closedir(dir);
            return 0;
        }
    }
    closedir(dir);
    return -1;
}

static void WaitToQuit(void)
{
    printf("\nPress START to quit.\n");
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START)
            break;
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
}

// The bottom screen as text, before the GPU UI (bottom_3ds.c) has it or when it could not start.
static void ConsoleStatus(unsigned int frames, unsigned long traps, unsigned long long uptime)
{
    uint32_t log[4][2];
    unsigned int n = Os3dsRedirectLog(log, 4), i;
    printf("\x1b[8;0H");
    printf("frame %-8u steps %-8u     \n", PortFrameCount(), PortFrameSteps());
    printf("fps %-4u  I/O traps/frame %-6lu    \n", frames, frames ? traps / frames : 0);
    printf("untranslated accesses %-8lu     \n", Os3dsRedirectCount());
    for (i = 0; i < n; i++)
        printf(" pc exe+%06lX addr %08lX      \n", (unsigned long)(log[i][0] - 0x00100000u),
               (unsigned long)log[i][1]);
    {
        struct PpuLines3dsFrame lines;
        struct Video3dsStats video;
        PpuLines3dsLast(&lines);
        Video3dsGetStats(&video);
        printf("DISPCNT %04X%s          \n", (unsigned)lines.dispcnt[0], lines.uniform ? "" : " (per line)");
        printf("GPU drawn %lu failed %lu busy %lu  \n", video.drawn, video.failed, video.dropped);
        printf("unsupported %lu                \n", video.buildUnsupported);
        printf("sound %s, late frames %lu      \n", Audio3dsActive() ? "on" : "OFF", Audio3dsDropped());
    }
    printf("uptime %llus\n", uptime);
#ifdef WL4_3DS_FTP
    {
        char address[48], notice[48];
        unsigned sent, received;
        bool connected;
        FtpServer_Address(address, sizeof(address));
        FtpServer_Stats(&sent, &received, &connected);
        printf("\nFTP %s%s     \n", address, connected ? " (client)" : "");
        printf("%-36s\n", FtpServer_Notice(notice, sizeof(notice)) ? notice : "");
    }
#endif
    // The console writes the bottom framebuffer through the CPU cache.
    gfxFlushBuffers();
}

#define TRACE_FRAMES 1800u

// The watchdog: a thread above the main one (it preempts a game stuck in a loop on the same
// core) that writes to log.txt where the game was when frames stop for 3 seconds. The HOME
// menu stops frames too; the line is then harmless.
static volatile bool sWatchdogRun = true;
volatile uint8_t gMain3dsPhase;
static const char *const kMainPhases[MAIN3DS_PHASES] = {
    "input", "game", "video build", "video begin (GPU frame)", "video commit", "video draw",
    "video end (bottom, FrameEnd)", "audio", "save", "stats",
};

static void Watchdog(void *arg)
{
    unsigned lastFrames = 0, still = 0;
    bool reported = false;

    (void)arg;
    while (sWatchdogRun) {
        unsigned frames;

        svcSleepThread(500000000LL);
        frames = PortFrameCount();
        if (frames != lastFrames) {
            lastFrames = frames;
            still = 0;
            reported = false;
            continue;
        }
        // Also before the first frame: the start-up hangs seen so far stopped at frame 0 or soon after.
        if (++still >= 6 && !reported) {
            struct BottomGame game;
            uint32_t pc, lr;

            BottomGameRead(&game);
            Os3dsLastTrap(&pc, &lr);
            Os3dsLogQuiet("watchdog: no frame for 3 s at frame %u step %u, mode %d/%d room %u; "
                          "last I/O at exe+%lX (lr exe+%lX); main thread in %s",
                          frames, PortFrameSteps(), game.mainMode, game.subMode, game.room,
                          (unsigned long)(pc - 0x00100000u), (unsigned long)(lr - 0x00100000u),
                          gMain3dsPhase < MAIN3DS_PHASES ? kMainPhases[gMain3dsPhase] : "?");
            reported = true;
        }
    }
}

// Frame skip (settings_3ds.h), as MZM's (port/port_bios.c there). The game steps 60 times a second
// whatever is drawn; a clock of where game time has got to, one refresh a step, decides:
//   AUTO: draw while the game is not behind real time; while it is behind, skip the drawing and
//         go straight to the next step, so the game catches up: the picture judders, the game
//         does not slow down.
//   30:   draw every other step; on the skipped one, sleep until real time reaches the clock, so a
//         pair lasts two refreshes however long the drawing took.
// After a stall (the HOME menu, a slow SD write) the clock starts again from now instead of
// chasing it. A step is counted a little longer than the 3DS refresh (4481136 ticks), so a scene
// that keeps 60 never falls behind the clock by rounding and never skips.
#define FRAME_SKIP_STEP_TICKS 4482000LL

static u64 sSkipClock;
static unsigned sSkipParity;

// Decides for the step that just ran; true skips its drawing. *sleptTicks: the pacing sleep.
static bool FrameSkipThisStep(unsigned mode, u64 *sleptTicks)
{
    u64 now = svcGetSystemTick();
    s64 drift;

    *sleptTicks = 0;
    if (mode == SETTINGS3DS_SKIP_OFF) {
        sSkipClock = 0;
        return false;
    }
    if (sSkipClock == 0)
        sSkipClock = now;
    sSkipClock += FRAME_SKIP_STEP_TICKS;
    drift = (s64)(sSkipClock - now);  // > 0: the game is ahead of real time
    if (drift < -4 * FRAME_SKIP_STEP_TICKS || drift > 4 * FRAME_SKIP_STEP_TICKS) {
        sSkipClock = now;
        sSkipParity = 0;
        return false;
    }
    if (mode == SETTINGS3DS_SKIP_30) {
        sSkipParity ^= 1;
        if (sSkipParity == 0)
            return false;
        if (drift > 0) {
            svcSleepThread(drift * 1000000000LL / SYSCLOCK_ARM11);
            *sleptTicks = (u64)drift;
        }
        return true;
    }
    // AUTO: each step waits for the screen (Video3dsPaceToScreen), so the game is never ahead for long; a lead is dropped,
    // and only a step more than half a refresh late is skipped.
    if (drift > 0) {
        sSkipClock = now;
        return false;
    }
    return drift < -FRAME_SKIP_STEP_TICKS / 2;
}

#ifdef WL4_3DS_FTP
// The crash screen's way out (Os3dsSetCrashRestart): the teardown main() does, then the restart.
static bool CrashRestart(void)
{
    if (!FtpServer_RelaunchDue())
        return false;
    Os3dsLog("Restarting after the crash");
    FtpServer_Stop();
    aptSetChainloaderToSelf();
    LogWriterStop();
    if (sLog != NULL)
        fclose(sLog);
    Audio3dsExit();
    exit(0);
}
#endif

int main(void)
{
    char romPath[256];
    u64 started, last, gameTicks, videoTicks, audioTicks;
    unsigned int lastFrames = 0, shownFrames = 0;
    unsigned long lastTraps = 0;
    int running = 1;
    int relaunch = 0;
    FILE *trace;
    unsigned ftpRetry = 0;
    unsigned traceStart = 0, traceCount = 0;
    Thread watchdog;

    // Each start-up step is logged: a start that hangs before the screens show anything
    // (both black) leaves where it stopped.
    Os3dsLogQuiet("Wario Land 4 3DS %s: starting", WL4_3DS_VERSION);
    Os3dsInstallExceptionHandler();
    Os3dsLogQuiet("start: exception handler and patch pool ready");
#ifdef WL4_3DS_FTP
    Os3dsSetCrashRestart(CrashRestart);
#endif
    // New 3DS: 804 MHz and the L2 cache (no effect on the original models). no-speedup.flag in the
    // data folder leaves it off, to measure an Old 3DS's speed on a New 3DS.
    {
        FILE *flag = fopen(WL4_3DS_DATA_DIR "no-speedup.flag", "r");
        if (flag)
            fclose(flag);
        else
            osSetSpeedupEnable(true);
    }
    gfxInitDefault();
    Os3dsLogQuiet("start: graphics ready");
    consoleInit(GFX_BOTTOM, &sConsole);
    sConsoleReady = 1;
    mkdir("sdmc:/3ds", 0777);
    mkdir(WL4_3DS_DATA_DIR, 0777);

    printf("Wario Land 4 3DS %s\n\n", WL4_3DS_VERSION);
    if (FindRom(romPath, sizeof(romPath))) {
        printf("No ROM found.\n\nPut your Wario Land 4 (USA/Europe)\nROM in\n  %s\nas rom.gba.\n", WL4_3DS_DATA_DIR);
        WaitToQuit();
        gfxExit();
        return 0;
    }
    Os3dsLog("ROM: %s", romPath);
    if (PortLoadRom(romPath)) {
        printf("\nThat ROM cannot be used: it must be\nWario Land 4 (USA, Europe), MD5\n%s.\n", PORT_ROM_MD5);
        WaitToQuit();
        gfxExit();
        return 0;
    }
    Os3dsLog("ROM loaded at 0x%08X, %u game functions", (unsigned)WL4_3DS_ROM_HOST, gGbaFunctionCount);

    if (PortIoMap()) {
        Os3dsLog("Cannot set up the I/O registers");
        WaitToQuit();
        gfxExit();
        return 1;
    }
    PortPpuReset(PORT_PPU_COLORS_GBA);
    if (PortSaveOpen(WL4_3DS_DATA_DIR "wl4.sav"))
        Os3dsLog("The save file cannot be used; playing without saving");
    if (PortFrameStart(GameEntry)) {
        Os3dsLog("Cannot start the game");
        WaitToQuit();
        gfxExit();
        return 1;
    }
    Audio3dsInit();
    Settings3dsLoad();
    if (!Video3dsInit())
        Os3dsLog("No GPU renderer: the top screen stays black");
    else if (!Bottom3dsInit())
        Os3dsLog("No bottom screen UI: the text console stays");
    Os3dsLog("Running. START+SELECT+L+R quits; SELECT+L changes the picture size, SELECT+R Full View.");
#ifdef WL4_3DS_FTP
    if (FtpServer_Start()) {
        char address[48];
        FtpServer_Address(address, sizeof(address));
        Os3dsLog("FTP server on %s", address);
    } else {
        char reason[48];
        FtpServer_Address(reason, sizeof(reason));
        Os3dsLog("No FTP server: %s", reason);
    }
#endif

    // input.keys in the data folder: the PC build's --input script (log.txt's key lines are one),
    // pressed on top of the buttons, to replay a run on the console.
    {
        FILE *script = fopen(WL4_3DS_DATA_DIR "input.keys", "r");
        if (script) {
            fclose(script);
            if (PortInputScriptLoad(WL4_3DS_DATA_DIR "input.keys"))
                Os3dsLog("input.keys cannot be read");
            else {
                Os3dsLog("Replaying input.keys");
                sReplay = true;
            }
        }
    }

    // iwram-trace.flag in the data folder: IWRAM, then EWRAM, after each frame whose main-loop
    // step is in [START, START + COUNT) ("START COUNT" in the file; empty: the first 1800 frames),
    // to compare with the PC build's --dump (debug/iwram.bin: frame and step, then the 32 KiB of
    // IWRAM and the 256 KiB of EWRAM, per frame).
    trace = fopen(WL4_3DS_DATA_DIR "iwram-trace.flag", "r");
    if (trace) {
        if (fscanf(trace, "%u %u", &traceStart, &traceCount) != 2) {
            traceStart = 0;
            traceCount = TRACE_FRAMES;
        }
        fclose(trace);
        mkdir(WL4_3DS_DATA_DIR "debug", 0777);
        trace = fopen(WL4_3DS_DATA_DIR "debug/iwram.bin", "wb");
        Os3dsLog("Tracing IWRAM and EWRAM for steps %u to %u", traceStart, traceStart + traceCount - 1);
    }

    {
        s32 priority = 0x30;
        svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
        watchdog = threadCreate(Watchdog, NULL, 16 * 1024, priority > 0x18 ? priority - 1 : 0x18, 0, false);
    }
    LogWriterStart();

    started = last = osGetTime();
    gameTicks = videoTicks = audioTicks = 0;
    while (running && aptMainLoop()) {
        u64 now, tIn, t0, t1, t2, t3, tSave;
        static u64 lastT0, worstWork, worstGame;
        static unsigned lateFrames;
        static bool skippedLast;
        u32 held, down;

        // 60 steps a second from the screen: the GPU frame no longer waits for the refresh. Not
        // after a step whose drawing was skipped: the frame skip skips because the game is behind
        // the clock, and only steps that do not wait catch it up (waiting, the game stayed behind
        // and every frame was skipped: a black screen after a slow room change).
        if (!skippedLast)
            Video3dsPaceToScreen();
        tIn = svcGetSystemTick();
        gMain3dsPhase = MAIN3DS_INPUT;
        hidScanInput();
        held = hidKeysHeld();
        down = hidKeysDown();
#ifdef WL4_3DS_FTP
        DebugLink_Poll(&held, &down);
        if (FtpServer_RelaunchDue()) {
            relaunch = 1;
            break;
        }
#endif
        if ((held & (KEY_START | KEY_SELECT | KEY_L | KEY_R)) == (KEY_START | KEY_SELECT | KEY_L | KEY_R))
            break;
        if ((held & KEY_SELECT) && (down & KEY_L))
            Settings3dsSetPixelPerfect(!Settings3dsGet()->pixelPerfect);
        if ((held & KEY_SELECT) && (down & KEY_R)) {
            Settings3dsSetFullView(!Settings3dsGet()->fullView);
            Os3dsLog("Full View %s", Settings3dsGet()->fullView ? "on" : "off");
        }
        Bottom3dsInput(down, &held);
        States3dsService();  // a save state job, between two frames
        {
            uint16_t keys = ReadKeys(held);
            if (sReplay)
                keys |= PortInputScriptKeys(PortFrameSteps() + 1);
            LogPath(keys);
            PortIoWrite16(REG_KEYINPUT, (uint16_t)(~keys & KEYS_ALL));
        }
        Bench3dsBefore();
        t0 = svcGetSystemTick();
        gMain3dsPhase = MAIN3DS_GAME;
        if (!PortFrameRun()) {
            Os3dsLog("The game stopped after %u frames", PortFrameCount());
            break;
        }
        if (trace && PortFrameSteps() >= traceStart) {
            uint32_t header[2] = { PortFrameCount(), PortFrameSteps() };
            fwrite(header, sizeof(header), 1, trace);
            fwrite((const void *)WL4_3DS_IWRAM_HOST, 0x8000, 1, trace);
            fwrite((const void *)WL4_3DS_EWRAM_HOST, 0x40000, 1, trace);
            fflush(trace);
            if (PortFrameSteps() + 1 >= traceStart + traceCount) {
                fclose(trace);
                trace = NULL;
                Os3dsLog("IWRAM trace written");
            }
        }
        t1 = svcGetSystemTick();
        {
            // The bench draws every frame: what it times is the real rate.
            unsigned skipMode = Bench3dsActive() ? SETTINGS3DS_SKIP_OFF : Settings3dsGet()->frameSkip;
            u64 slept;

            if (skipMode != SETTINGS3DS_SKIP_OFF)
                Video3dsOamTick();
            skippedLast = FrameSkipThisStep(skipMode, &slept);
            if (skippedLast) {
                Video3dsSkipFrame(slept);
            } else {
                Video3dsRenderFrame();
                shownFrames++;
            }
        }
        t2 = svcGetSystemTick();
#if defined(WL4_3DS_FTP) && defined(PPU_GPU3DS_PROFILE)
        DebugLink_FramePhases(t2 - t1 - Video3dsFrameWaitTicks());
#endif
        gMain3dsPhase = MAIN3DS_AUDIO;
        Audio3dsFrame();
        tSave = svcGetSystemTick();
        gMain3dsPhase = MAIN3DS_SAVE;
        PortSaveFrame();
        gMain3dsPhase = MAIN3DS_STATS;
        t3 = svcGetSystemTick();
        gameTicks += t1 - t0;
        videoTicks += t2 - t1;
        audioTicks += t3 - t2;
        {
            // The frame's CPU work without the GPU wait, and frames that took more than one
            // refresh from start to start (1.5 refreshes, for the jitter).
            u64 work = t3 - t0 - Video3dsFrameWaitTicks();
            if (work > worstWork) {
                worstWork = work;
                worstGame = t1 - t0;
            }
            if (lastT0 != 0 && t0 - lastT0 > CPU_TICKS_PER_MSEC * 25)
                lateFrames++;
            {
                struct Drops3dsFrame frame;
                u64 wait = Video3dsFrameWaitTicks();
                frame.input = t0 - tIn;
                frame.game = t1 - t0;
                frame.video = t2 - t1 - wait;
                frame.wait = wait;
                frame.audio = tSave - t2;
                frame.save = t3 - tSave;
                frame.gap = lastT0 != 0 ? t0 - lastT0 : 0;
                Drops3dsFrame(&frame);
                Bench3dsAfter(&frame);
            }
            lastT0 = t0;
        }

        now = osGetTime();
        if (now - last >= 1000) {
            unsigned int frames = PortFrameCount() - lastFrames;
            unsigned long traps = Os3dsTrapCount() - lastTraps;
#ifdef WL4_3DS_FTP
            DebugLink_SetFps(frames, shownFrames);
            // Where each second went, in ms: game logic, video, audio and saves.
            {
                u64 wait = Video3dsTakeWaitTicks();
                unsigned gpuAverage, gpuWorst;
                DebugLink_SetTimes((unsigned)(gameTicks / CPU_TICKS_PER_MSEC),
                                   (unsigned)((videoTicks - wait) / CPU_TICKS_PER_MSEC),
                                   (unsigned)(wait / CPU_TICKS_PER_MSEC), (unsigned)(audioTicks / CPU_TICKS_PER_MSEC));
                if (Bench3dsActive())
                    gpuAverage = gpuWorst = 0;  // the bench takes them, by room
                else
                    Video3dsTakeGpuTimes(&gpuAverage, &gpuWorst);
                DebugLink_SetFrameStats((unsigned)(worstWork * 10 / CPU_TICKS_PER_MSEC),
                                        (unsigned)(worstGame * 10 / CPU_TICKS_PER_MSEC), lateFrames, gpuAverage, gpuWorst);
                worstWork = 0;
                lateFrames = 0;
            }
            gameTicks = videoTicks = audioTicks = 0;
            // The console joins Wi-Fi a few seconds after an application starts: until the
            // server is up, try again every 3 seconds.
            if (!FtpServer_Running() && ++ftpRetry >= 3) {
                ftpRetry = 0;
                if (FtpServer_Start()) {
                    char address[48];
                    FtpServer_Address(address, sizeof(address));
                    Os3dsLog("FTP server on %s", address);
                }
            }
#endif
            if (Bottom3dsActive())
                Bottom3dsSetRates(frames, shownFrames, frames ? traps / frames : 0);
            else
                ConsoleStatus(frames, traps, (unsigned long long)((now - started) / 1000));
            Drops3dsSecond(frames, shownFrames);
            lastFrames = PortFrameCount();
            lastTraps = Os3dsTrapCount();
            shownFrames = 0;
            // The first untranslated accesses (a GBA address the game used as it is), in the log
            // with the step: each is a pointer that missed its translation.
            {
                static unsigned int logged;
                uint32_t redirects[8][2];
                unsigned int n = Os3dsRedirectLog(redirects, 8);
                for (; logged < n; logged++)
                    Os3dsLogQuiet("untranslated access at step %u: pc exe+%06lX address %08lX", PortFrameSteps(),
                                  (unsigned long)(redirects[logged][0] - 0x00100000u),
                                  (unsigned long)redirects[logged][1]);
            }
            last = now;
        }
    }

    LogWriterStop();
    sWatchdogRun = false;
    if (watchdog) {
        threadJoin(watchdog, U64_MAX);
        threadFree(watchdog);
    }
    Bench3dsStop();
    if (PortSaveClose())
        Os3dsLog("The last save could not be written");
    mkdir(WL4_3DS_DATA_DIR "debug", 0777);
    if (Drops3dsWrite(WL4_3DS_DATA_DIR "debug/drops.txt") < 0)
        Os3dsLogQuiet("drops: cannot write debug/drops.txt");
#ifdef WL4_3DS_FTP
    FtpServer_Stop();
    if (relaunch) {
        // A build installed over FTP: the system starts this title again once the process has
        // exited through the normal path (as Minish Cap; jumping before the teardown hung there).
        Os3dsLog("Restarting into the build just installed");
        aptSetChainloaderToSelf();
    }
#endif
    // The log stays open until the end: each step is written, so an exit that never completes
    // shows where it stopped.
    Audio3dsExit();
    Os3dsLogQuiet("exit: audio done");
    Video3dsExit();
    gfxExit();
    Os3dsLogQuiet("exit: graphics done");
    if (sLog != NULL)
        fclose(sLog);
    return 0;
}
