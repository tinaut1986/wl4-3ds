#pragma once
/* Remote control of the running game, carried as SITE commands over the in-game FTP server
 * (ftp_server_3ds.h), as Minish Cap's debug link (a subset of it):
 *
 *   SITE KEYS <A+B+LEFT|NONE> [frames]   hold 3DS buttons for N frames (default 1)
 *   SITE SHOT                             write debug/shot-top.bmp and debug/shot-bottom.bmp in the
 *                                         data folder, the screens as shown
 *   SITE STATE                            one line: frame, steps, fps, Full View, the game's mode
 *   SITE PEEK <address> <length>          hex of up to 256 bytes; GBA addresses (0x02..., 0x03...)
 *                                         are translated into the GBA block, as the game does
 *   SITE POKE <address> <hex bytes>       write them (main thread, between frames)
 *   SITE STATESAVE                        take a save state now (states_3ds.h); replies its id
 *   SITE STATELOAD <id>                   load that state
 *   SITE STATELIST                        the states: id=frame/mode/submode each
 *
 * Anything that touches the game runs on the main thread between frames (DebugLink_Poll); the
 * FTP thread waits for it. */
#include <stdbool.h>
#include <stdint.h>

/* FTP thread. Handles `verb` (upper case) with `args`; writes the whole reply line, code
 * included, into `reply`. False when the verb is not ours. */
bool DebugLink_Command(const char *verb, const char *args, char *reply, unsigned cap);

/* Main thread, once a frame after hidScanInput: adds injected buttons to `held` / `down` (3DS
 * KEY_* masks) and runs the queued request, if any. */
void DebugLink_Poll(uint32_t *held, uint32_t *down);

/* Main thread: the frames shown per second over the last second, for SITE STATE. */
// Game steps and frames drawn in the last second.
void DebugLink_SetFps(unsigned fps, unsigned shown);
// Milliseconds of the last second spent in the game logic, the video's own work, waiting for the
// GPU frame and the audio (SITE STATE).
void DebugLink_SetTimes(unsigned gameMs, unsigned videoMs, unsigned waitMs, unsigned audioMs);
#ifdef PPU_GPU3DS_PROFILE
// Once a frame after the video, with its CPU ticks: the renderer's phases (PROFILE=1 builds) for
// SITE PHASES, summed over the second and those of the second's slowest video frame.
void DebugLink_FramePhases(unsigned long long videoTicks);
#endif
// The last second's worst frame of CPU work (and the game's part of it), frames that came late, and the GPU's average and
// worst drawing time (tenths of a ms) for SITE STATE.
void DebugLink_SetFrameStats(unsigned worstTenths, unsigned worstGameTenths, unsigned late, unsigned gpuAverageTenths, unsigned gpuWorstTenths);
