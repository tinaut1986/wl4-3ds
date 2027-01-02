// The display registers as each visible line was drawn, for the GPU renderer.
//
// With Full View (port/include/port/view.h) a level's view is 240 lines tall. The game still
// runs the GBA's 160 lines, so each GBA line's registers stand for the view lines it covers,
// as on the PC's PPU (port/src/ppu.c, DrawLine): GBA line L covers view lines L*H/160 up to
// (L+1)*H/160.
//
// port/src/frame.c calls PortPpuHBlank() at the start of each line's HBlank, before that
// line's HBlank DMA, as the PC's software PPU expects. Here nothing is drawn: the registers the
// picture depends on are recorded per line, so the GPU renderer can draw the frame at once at
// VBlank with the game's per-line effects (HBlank DMA and HBlank interrupts that change scroll,
// affine parameters, windows and blending between lines).

#include <string.h>

#include "port/gba_io.h"
#include "port/ppu.h"
#include "port/view.h"
#include "ppu_lines_3ds.h"

#define VIEW_LINES PORT_VIEW_FULL_HEIGHT

static uint8_t sLines[2][VIEW_LINES][PPU_LINES_3DS_ROW] __attribute__((aligned(4)));
static uint16_t sDispcnt[2][VIEW_LINES];
static int sUniform[2];
static int sHeight[2];    // the view lines of each buffer's frame
// A centred scene (PortViewCentredWide): GBA line L is view line L + CENTRED_TOP of a 240-line
// view, the lines above and below repeat the first and last line's registers, and the affine
// reference points are those of a 400x240 view centred on the GBA's screen.
#define CENTRED_LEFT ((PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2)
#define CENTRED_TOP ((PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 2)
static int sCentred[2];
static int sBuilding;     // the buffer lines are recorded into
static unsigned int sFrames;
// The affine reference points are latched at the start of the frame and advanced by PB/PD each
// line, unless the game writes them: what the renderer needs per line is the latched value.
// Indexed [buffer][register: BG2X, BG2Y, BG3X, BG3Y][line].
static int32_t sRef[2][4][VIEW_LINES] __attribute__((aligned(4)));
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
    memset(sDispcnt, 0, sizeof(sDispcnt));
    sBuilding = 0;
}

// One GBA line of a centred scene into view line line + CENTRED_TOP; the first and the last also
// fill the view lines above and below with their registers, the reference points going on by
// (PB, PD) a line as the hardware's would. A view pixel x shows what GBA pixel x - CENTRED_LEFT
// would, so each reference point moves back by PA (PC) times CENTRED_LEFT.
static void RecordCentred(const uint8_t *io, unsigned int line)
{
    static const unsigned int kMatrix[2] = { 0x20, 0x30 };  // BG2PA, BG3PA
    const unsigned int v = line + CENTRED_TOP;
    int32_t ref[4], step[4];
    unsigned int i, u;

    for (i = 0; i < 4; i++) {
        const unsigned int m = kMatrix[i / 2];
        // X: PA (shift) and PB (line step); Y: PC and PD.
        ref[i] = sLatch[i] - Read16s(io, m + (i & 1) * 4) * CENTRED_LEFT;
        step[i] = Read16s(io, m + 2 + (i & 1) * 4);
    }
    memcpy(sLines[sBuilding][v], io, PPU_LINES_3DS_IO_BYTES);
    sDispcnt[sBuilding][v] = (uint16_t)(io[0] | io[1] << 8);
    for (i = 0; i < 4; i++)
        sRef[sBuilding][i][v] = ref[i];
    if (line == 0) {
        sUniform[sBuilding] = 1;
        for (u = 0; u < CENTRED_TOP; u++) {
            memcpy(sLines[sBuilding][u], io, PPU_LINES_3DS_IO_BYTES);
            sDispcnt[sBuilding][u] = sDispcnt[sBuilding][v];
            for (i = 0; i < 4; i++)
                sRef[sBuilding][i][u] = ref[i] - step[i] * (int32_t)(CENTRED_TOP - u);
        }
    } else if (sUniform[sBuilding] && memcmp(sLines[sBuilding][v], sLines[sBuilding][0], PPU_LINES_3DS_IO_BYTES) != 0) {
        sUniform[sBuilding] = 0;
    }
    if (line == PORT_SCREEN_HEIGHT - 1)
        for (u = v + 1; u < PORT_VIEW_FULL_HEIGHT; u++) {
            memcpy(sLines[sBuilding][u], io, PPU_LINES_3DS_IO_BYTES);
            sDispcnt[sBuilding][u] = sDispcnt[sBuilding][v];
            for (i = 0; i < 4; i++)
                sRef[sBuilding][i][u] = ref[i] + step[i] * (int32_t)(u - v);
        }
    sLatch[0] += step[0];
    sLatch[1] += step[1];
    sLatch[2] += step[2];
    sLatch[3] += step[3];
}

void PortPpuHBlank(unsigned int line)
{
    static const unsigned int kRef[4] = { 0x28, 0x2C, 0x38, 0x3C };
    const uint8_t *io = PortIoHost();
    unsigned int writes = PortIoTakeAffineWrites(), i;

    if (line == 0) {
        for (i = 0; i < 4; i++)
            sLatch[i] = Read28(io, kRef[i]);
        sHeight[sBuilding] = PortViewHeight();
        if (sHeight[sBuilding] > VIEW_LINES || sHeight[sBuilding] < PORT_SCREEN_HEIGHT)
            sHeight[sBuilding] = PORT_SCREEN_HEIGHT;
        sCentred[sBuilding] = sHeight[sBuilding] == PORT_SCREEN_HEIGHT ? PortViewCentredWide() : 0;
        if (sCentred[sBuilding])
            sHeight[sBuilding] = PORT_VIEW_FULL_HEIGHT;
    } else {
        for (i = 0; i < 4; i++)
            if (writes & (1u << i))
                sLatch[i] = Read28(io, kRef[i]);
    }
    if (line < PORT_SCREEN_HEIGHT && sCentred[sBuilding]) {
        RecordCentred(io, line);
    } else if (line < PORT_SCREEN_HEIGHT) {
        unsigned int height = (unsigned int)sHeight[sBuilding];
        unsigned int first = line * height / PORT_SCREEN_HEIGHT;
        unsigned int end = (line + 1) * height / PORT_SCREEN_HEIGHT, v;

        memcpy(sLines[sBuilding][first], io, PPU_LINES_3DS_IO_BYTES);
        sDispcnt[sBuilding][first] = (uint16_t)(io[0] | io[1] << 8);
        if (line == 0)
            sUniform[sBuilding] = 1;
        else if (sUniform[sBuilding] && memcmp(sLines[sBuilding][first], sLines[sBuilding][0], PPU_LINES_3DS_IO_BYTES) != 0)
            sUniform[sBuilding] = 0;
        // The internal reference points move on by dmx (PB) and dmy (PD) after each line drawn:
        // each view line, as on the PC's PPU, so an affine picture keeps its scale in a taller view.
        int32_t step[4];

        step[0] = Read16s(io, 0x22);
        step[1] = Read16s(io, 0x26);
        step[2] = Read16s(io, 0x32);
        step[3] = Read16s(io, 0x36);
        for (i = 0; i < 4; i++)
            sRef[sBuilding][i][first] = sLatch[i];
        for (v = first + 1; v < end; v++) {
            memcpy(sLines[sBuilding][v], sLines[sBuilding][first], PPU_LINES_3DS_IO_BYTES);
            sDispcnt[sBuilding][v] = sDispcnt[sBuilding][first];
            for (i = 0; i < 4; i++)
                sRef[sBuilding][i][v] = sLatch[i] + step[i] * (int32_t)(v - first);
        }
        for (i = 0; i < 4; i++)
            sLatch[i] += step[i] * (int32_t)(end - first);
    }
    // Complete with its last line: the frame is drawn at the start of line 160, before that line's
    // HBlank, and with VRAM, OAM and the palette as they are then. Completed any later, it would be
    // drawn with the registers of the frame before.
    if (line == PORT_SCREEN_HEIGHT - 1) {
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

int PortPpuFrameWidth(void)
{
    return PORT_SCREEN_WIDTH;
}

int PortPpuFrameHeight(void)
{
    return PORT_SCREEN_HEIGHT;
}

void PpuLines3dsLast(struct PpuLines3dsFrame *out)
{
    int b = sBuilding ^ 1;

    out->io = &sLines[b][0][0];
    out->dispcnt = sDispcnt[b];
    out->bg2x = sRef[b][0];
    out->bg2y = sRef[b][1];
    out->bg3x = sRef[b][2];
    out->bg3y = sRef[b][3];
    out->uniform = sUniform[b];
    out->centred = sCentred[b];
    out->height = sHeight[b] ? sHeight[b] : PORT_SCREEN_HEIGHT;
}

unsigned int PpuLines3dsFrames(void)
{
    return sFrames;
}
