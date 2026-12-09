#ifndef WL4_3DS_PPU_LINES_3DS_H
#define WL4_3DS_PPU_LINES_3DS_H

#include <stdint.h>

// The display registers as each visible line was drawn, for the last complete frame
// (ppu_lines_3ds.c), in the layout the GPU renderer reads (gpu/port_ppu_gpu_3ds_model.h): a row of
// PPU_LINES_3DS_ROW bytes per line, of which the display registers DISPCNT..BLDY (the first
// PPU_LINES_3DS_IO_BYTES) are filled. The affine reference points per line, as the hardware's
// internal registers held them, are kept apart.
#define PPU_LINES_3DS_ROW 0x400
#define PPU_LINES_3DS_IO_BYTES 0x58

struct PpuLines3dsFrame {
    const uint8_t *io;           // `height` rows of PPU_LINES_3DS_ROW bytes
    const uint16_t *dispcnt;     // DISPCNT per line
    const int32_t *bg2x, *bg2y;  // BG2's reference point per line
    const int32_t *bg3x, *bg3y;
    int uniform;                 // every line saw the same registers
    int height;                  // view lines: 160, or 240 in a Full View level (port/view.h)
    int centred;                 // a centred scene (PortViewCentredWide, which one): 240 lines, the GBA's at 40-199
};

// The last complete frame. Valid until the next frame completes.
void PpuLines3dsLast(struct PpuLines3dsFrame *out);
unsigned int PpuLines3dsFrames(void);

#endif  // WL4_3DS_PPU_LINES_3DS_H
