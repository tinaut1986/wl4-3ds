// The display registers as each visible line was drawn, for the GPU renderer.
//
// port/src/frame.c calls PortPpuHBlank() at the start of each line's HBlank, before that
// line's HBlank DMA, as the PC's software PPU expects. Here nothing is drawn: the registers the
// picture depends on are recorded per line, so the GPU renderer can draw the frame at once at
// VBlank with the game's per-line effects (HBlank DMA and HBlank interrupts that change scroll,
// affine parameters, windows and blending between lines).

#include <string.h>

#include "port/gba_io.h"
#include "port/ppu.h"
#include "ppu_lines_3ds.h"

static uint8_t sLines[2][PORT_SCREEN_HEIGHT][PPU_LINES_3DS_IO_BYTES] __attribute__((aligned(4)));
static int sBuilding;     // the buffer lines are recorded into
static unsigned int sFrames;
// The affine reference points are latched at the start of the frame and advanced by PB/PD each
// line, unless the game writes them: what the renderer needs per line is the latched value.
static int32_t sRef[2][PORT_SCREEN_HEIGHT][4] __attribute__((aligned(4)));
static int32_t sLatch[4];

static int32_t Read28(const uint8_t *io, unsigned int offset)
{
    uint32_t v = io[offset] | (uint32_t)io[offset + 1] << 8 | (uint32_t)io[offset + 2] << 16
               | (uint32_t)io[offset + 3] << 24;
    return (int32_t)(v << 4) >> 4;
}

static int16_t Read16s(const uint8_t *io, unsigned int offset)
{
    return (int16_t)(io[offset] | io[offset + 1] << 8);
}

void PortPpuReset(enum PortPpuColors colors)
{
    (void)colors;
    memset(sLines, 0, sizeof(sLines));
    sBuilding = 0;
}

void PortPpuHBlank(unsigned int line)
{
    static const unsigned int kRef[4] = { 0x28, 0x2C, 0x38, 0x3C };
    const uint8_t *io = PortIoHost();
    unsigned int writes = PortIoTakeAffineWrites(), i;

    if (line == 0) {
        for (i = 0; i < 4; i++)
            sLatch[i] = Read28(io, kRef[i]);
    } else {
        for (i = 0; i < 4; i++)
            if (writes & (1u << i))
                sLatch[i] = Read28(io, kRef[i]);
    }
    if (line < PORT_SCREEN_HEIGHT) {
        memcpy(sLines[sBuilding][line], io, PPU_LINES_3DS_IO_BYTES);
        for (i = 0; i < 4; i++)
            sRef[sBuilding][line][i] = sLatch[i];
        // After the line: the internal reference points move on by dmx (PB) and dmy (PD).
        sLatch[0] += Read16s(io, 0x22);
        sLatch[1] += Read16s(io, 0x26);
        sLatch[2] += Read16s(io, 0x32);
        sLatch[3] += Read16s(io, 0x36);
    } else if (line == PORT_SCREEN_HEIGHT) {
        sBuilding ^= 1;
        sFrames++;
    }
}

const uint32_t *PortPpuFrame(void)
{
    // Only port/src/frame.c's PortFrameShot asks; the 3DS has no CPU-side picture.
    static const uint32_t kBlank[PORT_SCREEN_WIDTH * PORT_SCREEN_HEIGHT];
    return kBlank;
}

const uint8_t (*PpuLines3dsIo(void))[PPU_LINES_3DS_IO_BYTES]
{
    return (const uint8_t (*)[PPU_LINES_3DS_IO_BYTES])sLines[sBuilding ^ 1];
}

const int32_t (*PpuLines3dsAffine(void))[4]
{
    return (const int32_t (*)[4])sRef[sBuilding ^ 1];
}

unsigned int PpuLines3dsFrames(void)
{
    return sFrames;
}
