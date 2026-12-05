#ifndef WL4_3DS_PPU_LINES_3DS_H
#define WL4_3DS_PPU_LINES_3DS_H

#include <stdint.h>

// The display registers DISPCNT..BLDY (0x00-0x55) as each of the 160 visible lines was drawn,
// for the last complete frame (ppu_lines_3ds.c). The affine reference points per line, as the
// hardware's internal registers held them, are kept apart: BG2X, BG2Y, BG3X, BG3Y.
#define PPU_LINES_3DS_IO_BYTES 0x58

const uint8_t (*PpuLines3dsIo(void))[PPU_LINES_3DS_IO_BYTES];
const int32_t (*PpuLines3dsAffine(void))[4];
unsigned int PpuLines3dsFrames(void);

#endif  // WL4_3DS_PPU_LINES_3DS_H
