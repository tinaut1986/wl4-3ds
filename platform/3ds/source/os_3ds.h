#ifndef WL4_3DS_OS_3DS_H
#define WL4_3DS_OS_3DS_H

#include <stdint.h>

// The 3DS side of port/include/port/os.h (os_3ds.c) and the app's log (main_3ds.c).

// Sets the exception handler that runs the trapped I/O accesses and reports crashes. Call it
// first thing in main, on the thread that runs the game.
void Os3dsInstallExceptionHandler(void);

// I/O accesses trapped so far, and untranslated GBA addresses reached (each one a bug to fix
// at its source: Os3dsRedirectLog gives the first few, as {pc, address}).
unsigned long Os3dsTrapCount(void);
// The code address and lr of the last trapped I/O access.
void Os3dsLastTrap(uint32_t *pc, uint32_t *lr);

// Where the main thread is in its frame, for the watchdog's report (main_3ds.c's kMainPhases).
enum {
    MAIN3DS_INPUT,
    MAIN3DS_GAME,
    MAIN3DS_VIDEO_BUILD,
    MAIN3DS_VIDEO_BEGIN,
    MAIN3DS_VIDEO_COMMIT,
    MAIN3DS_VIDEO_DRAW,
    MAIN3DS_VIDEO_END,
    MAIN3DS_AUDIO,
    MAIN3DS_SAVE,
    MAIN3DS_STATS,
    MAIN3DS_PHASES
};
extern volatile uint8_t gMain3dsPhase;
// The traps the kernel delivered, and the trapping instructions patched to skip it (os_3ds.c).
void Os3dsPatchStats(unsigned long *kernelTraps, unsigned long *patched, unsigned long *unpatched);
unsigned long Os3dsRedirectCount(void);
unsigned int Os3dsRedirectLog(uint32_t (*out)[2], unsigned int max);

// The app's data folder, with a trailing slash.
#define WL4_3DS_DATA_DIR "sdmc:/3ds/Wario Land 4 3DS/"

// Appends a line to the log file in the data folder and prints it on the bottom screen.
void Os3dsLog(const char *format, ...) __attribute__((format(printf, 1, 2)));
// The same, to the log file only: for other threads (the FTP server), which must not print on
// the bottom screen's console while the main thread does.
void Os3dsLogQuiet(const char *format, ...) __attribute__((format(printf, 1, 2)));

// Writes crash.txt in the data folder and shows the text. Safe in the exception handler.
void Os3dsCrashReport(const char *text);

// After a crash, the crash screen calls restart every 0.1 s; it exits the process to start the
// game again when the FTP server asks for it (SITE RESTART), else returns false.
// How often the faulting instruction was at the kernel's pc, 8 and 4 bytes before it.
void Os3dsFaultBack(unsigned long out[3]);
void Os3dsSetCrashRestart(bool (*restart)(void));

#endif  // WL4_3DS_OS_3DS_H
