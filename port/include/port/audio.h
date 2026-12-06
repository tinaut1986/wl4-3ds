#ifndef GUARD_PORT_AUDIO_H
#define GUARD_PORT_AUDIO_H

// The GBA's sound hardware: the four PSG channels and the two Direct Sound FIFOs, which DMA 1
// and 2 fill from the sound engine's buffer, mixed as SOUNDCNT and SOUNDBIAS set them.
//
// gba_io.c passes on the bytes the game writes to the sound registers (0x060-0x0A7) and moves
// the hardware on with the display. The registers in the host view then read as on the GBA,
// and as mGBA keeps them: write-only bits read as 0, SOUNDCNT_X shows which PSG channels are
// playing, and wave RAM shows the bank that is not playing.

#include <stddef.h>
#include <stdint.h>

// Samples per second: SOUNDBIAS's 8-bit resolution, or (a build may choose it) the GBA's
// default 9-bit resolution, 32768 Hz, which halves the work (the 3DS, for the Old 3DS).
#ifndef PORT_AUDIO_RATE
#define PORT_AUDIO_RATE 65536
#endif
#define PORT_AUDIO_CYCLES_PER_SAMPLE (16777216 / PORT_AUDIO_RATE)

// Puts the sound hardware in the state the BIOS leaves.
void PortAudioReset(void);

// A byte the game wrote to a sound register, at an offset in the I/O page.
void PortAudioWrite(unsigned int offset, uint8_t value);

// DMA 1 or 2 started (source != 0) or stopped (0) feeding FIFO A (0) or B (1).
void PortAudioSetFifoDma(int fifo, uint32_t source);

// Moves the hardware on by a number of CPU cycles. The samples are made later, in one go, by
// PortAudioFlush(): the registers hold still until the game touches one, and producing them a
// line at a time cost the 3DS a SetUpTimers and the loop set-up 912 times a frame.
void PortAudioRun(unsigned int cycles);

// Makes the samples for the cycles run so far. Called before anything that changes or reads
// what the hardware does (a sound, timer or FIFO DMA register; gba_io.c and PortAudioWrite see
// to it), before PortAudioTake, and at each VBlank (frame.c), so the FIFO DMA reads the sound
// engine's buffer no later than in the frame it was meant for.
void PortAudioFlush(void);

// Copies out up to maxFrames stereo frames (left, right) produced since the last call, and
// returns how many. Frames not taken before the buffer fills are dropped, oldest first.
size_t PortAudioTake(int16_t *frames, size_t maxFrames);

#endif  // GUARD_PORT_AUDIO_H
