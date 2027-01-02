// The top screen: each frame is drawn by the GPU renderer (gpu/port_ppu_gpu_3ds*.c, from
// zelda-tmc-3ds) from the registers ppu_lines_3ds.c recorded per line and the GBA block's VRAM,
// palette and OAM, into a 512x256 texture; that texture is then drawn on the top screen.
//
// Full View (port/include/port/view.h): a level is drawn at its 400x240 view, one game pixel to
// one screen pixel (a room smaller than that at its own size, centred). Other scenes keep the
// picture size the player chose.

#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>

#include <math.h>
#include <string.h>

#include "bottom_3ds.h"
#include "door_art.h"
#include "dark_art.h"
#include "intro_art.h"
#include "gba/gba_hw.h"
#include "gpu/port_ppu_gpu_3ds.h"
#include "gpu/platform_gpu_3ds.h"
#include "os_3ds.h"
#include "port/gba_io.h"
#include "port/ppu.h"
#include "port/profile.h"
#include "port/view.h"
#include "ppu_lines_3ds.h"
#include "settings_3ds.h"
#include "stereo_3ds.h"
#include "video_3ds.h"

static C3D_RenderTarget *sTop;
// The right eye's screen, made the first time 3D is on and linked to the screen while it is
// (UpdateStereoOutput).
static C3D_RenderTarget *sTopRight;
static bool sStereoLinked;
static bool sReady, sFrameActive;
static enum Video3dsStyle sStyle = VIDEO3DS_SCALED;
static struct Video3dsStats sStats;
// Each OAM entry above the top of a Full View (OAM keeps 8 bits of Y: port/view.h).
static uint8_t sObjYNegative[128];
// The OAM a frame drawn after skipped ones uses (Video3dsOamTick), while sOamMergeSeeded.
static uint16_t sOamMerged[0x400 / 2];
static bool sOamMergeSeeded;
// Each OAM entry the game parked off the GBA screen (see below).
static uint8_t sObjParked[128];
static aptHookCookie sAptHook;

static void OnAptEvent(APT_HookType hook, void *param);

bool PlatformGpu3DS_BeginCustomTop(void)
{
    if (!sReady)
        return false;
    if (sFrameActive)
        return true;
    // Waits for the previous frame's GPU work (drawing and transfers) to retire, so the builder can
    // reuse its buffers; not for the screen: the loop waits for the refresh before the game step
    // (Video3dsPaceToScreen). C3D_FRAME_SYNCDRAW also waited for the next refresh here, so the
    // frame's commands and the GPU's drawing always started on a refresh and had to end before the
    // next one: with both eyes of 3D (~12 ms of GPU on an Old 3DS) that was too short and the
    // frame skip held 30 (PLAN D18).
    if (!C3D_FrameBegin(0))
        return false;
    sFrameActive = true;
    return true;
}

// citro3d's context: its first member is the queue the frame's work goes to (gxCmdQueue_s, renderqueue.c),
// which it only starts in C3D_FrameEnd.
extern u8 __C3D_Context[];
// When the frame's queue was started early (0: it was not).
static u64 sEarlyStart;
static float sEarlyMs;

// Hands the GPU the commands written so far instead of keeping them all until C3D_FrameEnd: with 3D the GPU
// needs ~15 ms a frame on an Old 3DS's heaviest rooms, and writing the commands of both eyes, which it used
// to wait for, takes ~3 (PLAN D25). What the commands read (vertices, atlas, rings) has been written back by
// then (PortPpuGpu3DS_Commit). libctru runs what is added later to a running queue as it comes.
void PlatformGpu3DS_StartEarly(void)
{
    if (!sFrameActive)
        return;
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    if (sEarlyStart == 0)
        sEarlyStart = svcGetSystemTick();
    gxCmdQueueRun((gxCmdQueue_s *)__C3D_Context);
}

extern u32 __ctru_linear_heap, __ctru_linear_heap_size;

// C3D_FrameEnd hands over the last commands first and writes the linear heap back after, which is right for a
// queue it has not started: a running one would draw at once, from citro2d vertices still in the CPU's cache.
// So then the heap is written back first, and the flag makes C3D_FrameEnd write back the commands alone.
static void EndFrame(void)
{
    if (sEarlyStart == 0) {
        sEarlyMs = 0.0f;
        C3D_FrameEnd(0);
        return;
    }
    C2D_Flush();
    GSPGPU_FlushDataCache((const void *)__ctru_linear_heap, __ctru_linear_heap_size);
    sEarlyMs = (float)(svcGetSystemTick() - sEarlyStart) / (float)CPU_TICKS_PER_MSEC;
    sEarlyStart = 0;
    C3D_FrameEnd(GX_CMDLIST_FLUSH);
}

bool PlatformGpu3DS_QueueRgba5551Readback(void *texture, uint16_t *pixels)
{
    (void)texture;
    (void)pixels;
    return false;
}

bool Video3dsInit(void)
{
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2))
        return false;
    if (!C2D_Init(4096 * 3))
        return false;
    C2D_Prepare();
    sTop = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    if (sTop == NULL)
        return false;
    sReady = true;
    aptHook(&sAptHook, OnAptEvent, NULL);
    if (!PortPpuGpu3DS_Init()) {
        Os3dsLog("The GPU renderer could not start");
        return false;
    }
    return true;
}

void Video3dsSetStyle(enum Video3dsStyle style)
{
    sStyle = style;
}

enum Video3dsStyle Video3dsStyle(void)
{
    return sStyle;
}

// Whether the frame is drawn at its Full View size: a level with the option on, recorded at the
// view's height (the scene can change between the recording and the drawing).
static bool FrameIsWide(const struct PpuLines3dsFrame *lines)
{
    return (PortViewHeight() == PORT_VIEW_FULL_HEIGHT || lines->centred) && lines->height == PORT_VIEW_FULL_HEIGHT;
}

// A centred scene (port/view.h, PortViewCentredWide): its OAM moved by the GBA screen's place in
// the 400x240 view. Each entry's position is decoded as the GBA draws it (a sprite past the right
// or bottom edge that reaches round to the left or top is there), then moved; the Y is kept in 8
// bits with the entries above the top flagged, and entries off the view (or parked by the game)
// are not drawn.
static uint16_t sOamCentred[0x400 / 2];

// The vortex's map in a centred Full View. Its BG2 is a 256x256 map of 8-bit tiles: a spiral of
// colour bands drawn out to the radius the GBA's corners reach (~72 map pixels at its zoom), then
// one colour, with the last arm cut where the map's drawing stops and a stray tile below it. At
// 400x240 the view reaches ~117: the outermost arm is continued as the spiral it is. Its outer edge
// is fitted as r = a + b*phi (phi the angle the arm turns through), and every pixel past the bands
// takes the arm's colour index within its width of that edge, a turn apart, and the background's
// elsewhere. The palette cycling acts on those indices as on the drawn ones.
static uint8_t sVortexPicture[32 * 32 * 64];
static uint8_t sVortexIndices[256 * 256];
static uint32_t sVortexDigest;
static uint8_t sVortexVersion;
static bool sVortexValid;

static bool ExtendVortex(uint8_t *px)
{
    const float cx = 128.0f, cy = 128.0f;
    const uint8_t background = px[0];
    unsigned counts[256] = { 0 };
    float outer[72];
    unsigned i, arm = 0;

    for (i = 0; i < 256 * 256; i++) {
        const float dx = (float)(i & 255) + 0.5f - cx, dy = (float)(i >> 8) + 0.5f - cy;
        if (dx * dx + dy * dy > 50.0f * 50.0f && px[i] != background)
            counts[px[i]]++;
    }
    for (i = 1; i < 256; i++)
        if (counts[i] > counts[arm])
            arm = i;
    if (counts[arm] < 200)
        return false;
    // The arm's outer edge in 5-degree bins of phi = -angle (the way it widens).
    for (i = 0; i < 72; i++)
        outer[i] = 0.0f;
    for (i = 0; i < 256 * 256; i++) {
        const float dx = (float)(i & 255) + 0.5f - cx, dy = (float)(i >> 8) + 0.5f - cy;
        float r, phi;
        unsigned bin;
        if (px[i] != arm)
            continue;
        r = sqrtf(dx * dx + dy * dy);
        if (r < 50.0f)
            continue;
        phi = -atan2f(dy, dx) * (180.0f / 3.14159265f);
        if (phi < 0.0f)
            phi += 360.0f;
        bin = (unsigned)(phi / 5.0f) % 72u;
        if (r > outer[bin])
            outer[bin] = r;
    }
    {
        // Least squares over the bins away from where the arm starts and where the map cuts it.
        float n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, a, b, pitch, width = 10.5f;
        for (i = 3; i < 60; i++) {
            const float x = (float)i * 5.0f + 2.5f;
            if (outer[i] <= 0.0f)
                continue;
            n += 1;
            sx += x;
            sy += outer[i];
            sxx += x * x;
            sxy += x * outer[i];
        }
        if (n < 20 || n * sxx - sx * sx == 0.0f)
            return false;
        b = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        a = (sy - b * sx) / n;
        pitch = 360.0f * b;
        if (pitch < 15.0f || pitch > 40.0f || a < 40.0f || a > 90.0f)
            return false;
        for (i = 0; i < 256 * 256; i++) {
            const float dx = (float)(i & 255) + 0.5f - cx, dy = (float)(i >> 8) + 0.5f - cy;
            const float r = sqrtf(dx * dx + dy * dy);
            float phi, t;
            if (r < a - 3.0f || (px[i] != background && px[i] != arm && r < a + 15.0f))
                continue;
            phi = -atan2f(dy, dx) * (180.0f / 3.14159265f);
            if (phi < 0.0f)
                phi += 360.0f;
            t = fmodf(r - (a + b * phi), pitch);
            if (t < 0.0f)
                t += pitch;
            px[i] = t >= pitch - width ? (uint8_t)arm : background;
        }
    }
    return true;
}

// The picture for the frame's BG2, or NULL: rebuilt when the map or its tiles change.
static const uint8_t *VortexPicture(uint16_t bgcnt, uint8_t *version)
{
    const uint8_t *vram = (const uint8_t *)WL4_3DS_VRAM_HOST;
    const uint32_t screenBase = ((bgcnt >> 8) & 0x1Fu) * 0x800u, charBase = ((bgcnt >> 2) & 3u) * 0x4000u;
    const uint32_t *words;
    uint32_t digest = 2166136261u;
    unsigned i, x, y;

    // 256x256, 8 bits a pixel, no wrap, no mosaic.
    if (((bgcnt >> 14) & 3u) != 1u || (bgcnt & 0x2040u) != 0 || (bgcnt & 0x80u) == 0)
        return NULL;
    words = (const uint32_t *)(vram + screenBase);
    for (i = 0; i < 1024 / 4; i++)
        digest = (digest ^ words[i]) * 16777619u;
    words = (const uint32_t *)(vram + charBase);
    for (i = 0; i < 0x4000 / 4; i++)
        digest = (digest ^ words[i]) * 16777619u;
    if (digest != sVortexDigest || sVortexVersion == 0) {
        sVortexDigest = digest;
        for (y = 0; y < 256; y++)
            for (x = 0; x < 256; x++) {
                const uint8_t tile = vram[screenBase + (y >> 3) * 32 + (x >> 3)];
                sVortexIndices[y * 256 + x] = vram[charBase + tile * 64u + (y & 7) * 8 + (x & 7)];
            }
        sVortexValid = ExtendVortex(sVortexIndices);
        for (y = 0; y < 256; y++)
            for (x = 0; x < 256; x++)
                sVortexPicture[((y >> 3) * 32 + (x >> 3)) * 64 + (y & 7) * 8 + (x & 7)] = sVortexIndices[y * 256 + x];
        sVortexVersion = (uint8_t)(sVortexVersion % 15u + 1u);
    }
    *version = sVortexVersion;
    return sVortexValid ? sVortexPicture : NULL;
}

// A level's door opening in a centred Full View (PORT_CENTRED_DOOR): mode 0, a brick wall (BG2),
// the arch in it (BG1) and the floor (BG0), 512x256 maps of which the game fills the 240x160 it
// shows, at scroll 0 but for a shake. The renderer gets a copy of VRAM whose maps hold that picture
// moved to the view's middle and continued past its edges from its own tiles: on each side the
// line of tiles at the edge is repeated with the period the lines next to it have (the bricks
// every 4 columns, every 2 rows), and the bands above and below take the left side's columns, so
// the plain wall goes on above the arch and the corridor. A side whose edge line is partly empty
// and does not repeat (the arch's top) is not continued: the wall behind it shows. The game's
// window, which opens the scene from the middle and closes it on the corridor, is scaled to the
// view (win0Lines), so it opens and closes across all of it.
enum { DOOR_COLS = 30, DOOR_ROWS = 20, DOOR_STRIP_COLS = 12, DOOR_STRIP_ROWS = 8 };

static uint8_t sDoorVram[0x18000] __attribute__((aligned(4)));
static uint16_t sDoorWin0[PORT_VIEW_FULL_HEIGHT * 2];
static uint16_t sArtDispcnt[PORT_VIEW_FULL_HEIGHT];

struct DoorBg {
    const uint8_t *vram;
    uint32_t screenBase, charBase;
    unsigned int cols, rows;
};

static uint16_t DoorEntry(const struct DoorBg *bg, int x, int y)
{
    const unsigned int tx = (unsigned int)x & (bg->cols - 1u), ty = (unsigned int)y & (bg->rows - 1u);
    const unsigned int block = (tx >> 5) + (ty >> 5) * (bg->cols >> 5);
    const uint8_t *p = bg->vram + bg->screenBase + block * 0x800u + ((ty & 31u) * 32u + (tx & 31u)) * 2u;

    return (uint16_t)(p[0] | p[1] << 8);
}

// Tile i of the edge's lines, k along it: columns (axis 0) or rows (axis 1).
static uint16_t DoorLine(const struct DoorBg *bg, int axis, int i, int k)
{
    return axis == 0 ? DoorEntry(bg, i, k) : DoorEntry(bg, k, i);
}

static bool DoorBlank(const struct DoorBg *bg, uint16_t entry)
{
    const uint8_t *tile = bg->vram + bg->charBase + (entry & 0x3FFu) * 32u;
    unsigned int i;

    if (bg->charBase + (entry & 0x3FFu) * 32u + 32u > 0x10000u)
        return true;
    for (i = 0; i < 32; i++)
        if (tile[i] != 0)
            return false;
    return true;
}

struct DoorEdge {
    int period;
    bool clear;
};

// side 0: the first line (left, top); 1: the last (right, bottom). n lines, each `along` tiles.
static struct DoorEdge DoorFindEdge(const struct DoorBg *bg, int axis, int side, int n, int along, int strip)
{
    const int edge = side == 0 ? 0 : n - 1, step = side == 0 ? 1 : -1;
    struct DoorEdge out = { 1, false };
    float best = -1.0f;
    bool blank = false, filled = false;
    int p, i, k;

    for (p = 1; p <= strip / 2; p++) {
        int equal = 0, total = 0;

        for (i = 0; i < strip - p; i++)
            for (k = 0; k < along; k++) {
                total++;
                equal += DoorLine(bg, axis, edge + step * i, k) == DoorLine(bg, axis, edge + step * (i + p), k);
            }
        if ((float)equal / (float)total > best + 0.02f) {
            best = (float)equal / (float)total;
            out.period = p;
        }
    }
    if (best >= 0.9f)
        return out;
    for (k = 0; k < along; k++) {
        if (DoorBlank(bg, DoorLine(bg, axis, edge, k)))
            blank = true;
        else
            filled = true;
    }
    if (!blank || !filled)
        return out;
    for (i = 0; i < out.period && !out.clear; i++)
        for (k = 0; k < along; k++)
            if (DoorLine(bg, axis, edge + step * i, k) != DoorLine(bg, axis, edge + step * (i + out.period), k)) {
                out.clear = true;
                break;
            }
    return out;
}

static int DoorFold(int s, int n, int left, int right)
{
    if (s < 0)
        return (s % left + left) % left;
    if (s >= n)
        return n - right + (s - n) % right;
    return s;
}

// A blank tile of the BG's character block, or -1.
static int DoorBlankTile(const struct DoorBg *bg)
{
    unsigned int t;

    for (t = 0; t < 1024u; t++)
        if (DoorBlank(bg, (uint16_t)t) && bg->charBase + t * 32u + 32u <= 0x10000u)
            return (int)t;
    return -1;
}

static void DoorExtendBg(const struct DoorBg *bg, uint8_t *out)
{
    const int left = (PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 16, top = (PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 16;
    const struct DoorEdge edge[4] = {
        DoorFindEdge(bg, 0, 0, DOOR_COLS, DOOR_ROWS, DOOR_STRIP_COLS),
        DoorFindEdge(bg, 0, 1, DOOR_COLS, DOOR_ROWS, DOOR_STRIP_COLS),
        DoorFindEdge(bg, 1, 0, DOOR_ROWS, DOOR_COLS, DOOR_STRIP_ROWS),
        DoorFindEdge(bg, 1, 1, DOOR_ROWS, DOOR_COLS, DOOR_STRIP_ROWS),
    };
    const int blank = DoorBlankTile(bg);
    unsigned int c, r;

    for (r = 0; r < bg->rows; r++)
        for (c = 0; c < bg->cols; c++) {
            // The map's column c is the view's c (scroll 0); the last few are left of (above) the view,
            // for a shake.
            const int vc = c < bg->cols - 8u ? (int)c : (int)c - (int)bg->cols;
            const int vr = r < bg->rows - 2u ? (int)r : (int)r - (int)bg->rows;
            const int s = vc - left, t = vr - top;
            const unsigned int block = (c >> 5) + (r >> 5) * (bg->cols >> 5);
            uint8_t *p = out + bg->screenBase + block * 0x800u + ((r & 31u) * 32u + (c & 31u)) * 2u;
            uint16_t entry;
            int sx, sy;

            if (((s < 0 && edge[0].clear) || (s >= DOOR_COLS && edge[1].clear) || (t < 0 && edge[2].clear) ||
                 (t >= DOOR_ROWS && edge[3].clear)) &&
                blank >= 0) {
                entry = (uint16_t)blank;
            } else {
                sy = DoorFold(t, DOOR_ROWS, edge[2].period, edge[3].period);
                sx = t < 0 || t >= DOOR_ROWS ? (s % edge[0].period + edge[0].period) % edge[0].period
                                             : DoorFold(s, DOOR_COLS, edge[0].period, edge[1].period);
                entry = DoorEntry(bg, sx, sy);
            }
            p[0] = (uint8_t)entry;
            p[1] = (uint8_t)(entry >> 8);
        }
}

// The VRAM to draw the door's frame from, or NULL when it is not as expected (then the scene is
// drawn as the vortex's: the text layers in the 240x160).
static const uint8_t *DoorVram(const struct PpuLines3dsFrame *lines)
{
    const uint8_t *vram = (const uint8_t *)WL4_3DS_VRAM_HOST;
    const uint8_t *io = lines->io + (PORT_VIEW_FULL_HEIGHT / 2) * PPU_LINES_3DS_ROW;
    const uint16_t dispcnt = lines->dispcnt[PORT_VIEW_FULL_HEIGHT / 2];
    unsigned int n;

    if ((dispcnt & 7u) != 0)
        return NULL;
    for (n = 0; n < 4; n++) {
        const uint16_t cnt = (uint16_t)(io[0x08 + n * 2] | io[0x09 + n * 2] << 8);

        // Each map 512 wide (the view is 50 tiles), 4 bits a pixel.
        if ((dispcnt & (0x100u << n)) && ((cnt & 0x4000u) == 0 || (cnt & 0x80u)))
            return NULL;
    }
    memcpy(sDoorVram, vram, sizeof(sDoorVram));
    for (n = 0; n < 4; n++) {
        const uint16_t cnt = (uint16_t)(io[0x08 + n * 2] | io[0x09 + n * 2] << 8);
        const struct DoorBg bg = {
            vram, ((cnt >> 8) & 0x1Fu) * 0x800u, ((cnt >> 2) & 3u) * 0x4000u, 64u, (cnt & 0x8000u) ? 64u : 32u,
        };

        if (dispcnt & (0x100u << n))
            DoorExtendBg(&bg, sDoorVram);
    }
    return sDoorVram;
}

// WIN0 of each view line, scaled from the GBA's screen to the view's about their middles.
static const uint16_t *DoorWindow(const struct PpuLines3dsFrame *lines)
{
    unsigned int y;

    for (y = 0; y < PORT_VIEW_FULL_HEIGHT; y++) {
        const uint8_t *io = lines->io + y * PPU_LINES_3DS_ROW;
        const int left = io[0x41], right = io[0x40], top = io[0x45], bottom = io[0x44];
        int l = 0, r = 0;

        if (left <= right && top <= bottom && right <= PORT_SCREEN_WIDTH && bottom <= PORT_SCREEN_HEIGHT) {
            const int t = PORT_VIEW_FULL_HEIGHT / 2 + (top - PORT_SCREEN_HEIGHT / 2) * PORT_VIEW_FULL_HEIGHT / PORT_SCREEN_HEIGHT;
            const int b = PORT_VIEW_FULL_HEIGHT / 2 + (bottom - PORT_SCREEN_HEIGHT / 2) * PORT_VIEW_FULL_HEIGHT / PORT_SCREEN_HEIGHT;

            if ((int)y >= t && (int)y < b) {
                l = PORT_VIEW_FULL_WIDTH / 2 + (left - PORT_SCREEN_WIDTH / 2) * PORT_VIEW_FULL_WIDTH / PORT_SCREEN_WIDTH;
                r = PORT_VIEW_FULL_WIDTH / 2 + (right - PORT_SCREEN_WIDTH / 2) * PORT_VIEW_FULL_WIDTH / PORT_SCREEN_WIDTH;
            }
        }
        sDoorWin0[y * 2] = (uint16_t)l;
        sDoorWin0[y * 2 + 1] = (uint16_t)r;
    }
    return sDoorWin0;
}

// The ride and the title (PORT_CENTRED_RIDE): the frame's lines with its layers' scrolls moved
// by the GBA screen's place in the view. The maps hold the rest of the picture (port/src/view.c,
// PortIntroRideMaps), but for the city (BG0 until the title's letters take its map, at a scroll of
// -2): its map is 256 lines tall, the road in the last 8. Above its first line the sky is that of the 32
// lines over the road, and below the GBA's screen the road goes on in the haze's plain colour, which
// is the same.
static uint8_t sRideIo[PORT_VIEW_FULL_HEIGHT * PPU_LINES_3DS_ROW] __attribute__((aligned(4)));

// The lines' registers into sRideIo, for a scene to change: only what a row holds (PPU_LINES_3DS_IO_BYTES).
// The whole rows, 240 KB, took an Old 3DS several ms a frame.
static void CopyLineIo(const uint8_t *from)
{
    unsigned int line;

    for (line = 0; line < PORT_VIEW_FULL_HEIGHT; line++)
        memcpy(sRideIo + line * PPU_LINES_3DS_ROW, from + line * PPU_LINES_3DS_ROW, PPU_LINES_3DS_IO_BYTES);
}

static void RideScroll(PpuGpu3DSFrameView *view, const struct PpuLines3dsFrame *lines)
{
    enum { LEFT = (PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2, TOP = (PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 2 };
    enum { CITY_MAX_VOFS = 95, ROAD_LINES = 8, HAZE_LINE = 112 };
    int line;
    unsigned int bg;

    CopyLineIo(lines->io);
    view->ioPerLine = sRideIo;
    for (line = 0; line < PORT_VIEW_FULL_HEIGHT; line++) {
        uint8_t *row = sRideIo + (size_t)line * PPU_LINES_3DS_ROW + 0x10;

        for (bg = 0; bg < 4; bg++, row += 4) {
            const int vofs = (row[2] | row[3] << 8) & 0x1FF;
            int h = (row[0] | row[1] << 8) - LEFT, v = vofs - TOP;

            if (bg == 0 && vofs <= CITY_MAX_VOFS) {
                view->ioUniform = false;
                if (line + v < 0)
                    v -= ROAD_LINES;
                else if (line >= TOP + PORT_SCREEN_HEIGHT)
                    v = HAZE_LINE - (TOP + PORT_SCREEN_HEIGHT);
            }
            row[0] = (uint8_t)h;
            row[1] = (uint8_t)((h >> 8) & 1);
            row[2] = (uint8_t)v;
            row[3] = (uint8_t)((v >> 8) & 1);
        }
    }
}

// The intro's car with its headlights (PORT_CENTRED_CAR): BG0 the whole car, BG1 its shadow, BG2 the light
// behind, 512x512 maps. The light is a gradient at 45 degrees, its tiles the same along each diagonal, so
// its map goes on past the GBA's screen (and under the bars above and below) by taking, for each tile,
// one of the same diagonal inside. The window that cut the bars is the whole view. The car starts 256
// pixels to the left, which in the wider view is still in sight: its way in is made longer. At the
// start of it the map's repeat would show at the right, and the window keeps the car to the left.
enum { CAR_START = 256, CAR_REPEAT = 262, CAR_CLEAR = 200 };

static int CarShift(int offset)
{
    return offset <= CAR_START ? offset * ((PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2) / CAR_START : 0;
}

// Returns how much further left than the game has it the car is drawn, for its sprites.
static int CarScene(PpuGpu3DSFrameView *view, const struct PpuLines3dsFrame *lines)
{
    enum { LEFT = (PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2, TOP = (PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 2 };
    enum { FIRST_ROW = 2, LAST_ROW = 17, LAST_COLUMN = PORT_SCREEN_WIDTH / 8 - 1 };
    const uint8_t *mid = lines->io + (PORT_VIEW_FULL_HEIGHT / 2) * PPU_LINES_3DS_ROW;
    const uint16_t cnt = (uint16_t)(mid[0x0C] | mid[0x0D] << 8);
    const struct DoorBg bg = { (const uint8_t *)WL4_3DS_VRAM_HOST, ((cnt >> 8) & 0x1Fu) * 0x800u, ((cnt >> 2) & 3u) * 0x4000u, 64u, 64u };
    const int shift = CarShift((mid[0x10] | mid[0x11] << 8) & 0x1FF);
    int line, c, r, n;

    CopyLineIo(lines->io);
    view->ioPerLine = sRideIo;
    for (line = 0; line < PORT_VIEW_FULL_HEIGHT; line++) {
        uint8_t *io = sRideIo + (size_t)line * PPU_LINES_3DS_ROW;
        int offset = 0;

        for (n = 0; n < 3; n++) {
            uint8_t *row = io + 0x10 + n * 4;
            const int h = ((row[0] | row[1] << 8) & 0x1FF) + (n < 2 ? shift : 0), v = (row[2] | row[3] << 8) - TOP;

            if (n == 0)
                offset = h;
            row[0] = (uint8_t)(h - LEFT);
            row[1] = (uint8_t)(((h - LEFT) >> 8) & 1);
            row[2] = (uint8_t)v;
            row[3] = (uint8_t)((v >> 8) & 1);
        }
        io[0x4A] = 0x34;  // WINOUT: BG2, sprites, blending
        sDoorWin0[line * 2] = 0;
        sDoorWin0[line * 2 + 1] = offset > CAR_REPEAT && offset <= CAR_START + LEFT ? CAR_CLEAR : PORT_VIEW_FULL_WIDTH;
    }
    view->win0Lines = sDoorWin0;
    if ((cnt & 0xC080u) != 0xC000u)
        return shift;
    memcpy(sDoorVram, bg.vram, sizeof(sDoorVram));
    for (r = -TOP / 8; r < (PORT_SCREEN_HEIGHT + TOP) / 8; r++)
        for (c = -LEFT / 8; c < (PORT_SCREEN_WIDTH + LEFT) / 8; c++) {
            const unsigned int tx = (unsigned int)c & 63u, ty = (unsigned int)r & 63u;
            uint8_t *p = sDoorVram + bg.screenBase + ((tx >> 5) + (ty >> 5) * 2u) * 0x800u + ((ty & 31u) * 32u + (tx & 31u)) * 2u;
            int d = c - r, row;
            uint16_t entry;

            if (d < -LAST_ROW)
                d = -LAST_ROW;
            if (d > LAST_COLUMN - FIRST_ROW)
                d = LAST_COLUMN - FIRST_ROW;
            row = r < FIRST_ROW ? FIRST_ROW : r > LAST_ROW ? LAST_ROW : r;
            if (row + d < 0)
                row = -d;
            if (row + d > LAST_COLUMN)
                row = LAST_COLUMN - d;
            entry = DoorEntry(&bg, row + d, row);
            p[0] = (uint8_t)entry;
            p[1] = (uint8_t)(entry >> 8);
        }
    view->memory.vram = sDoorVram;
    return shift;
}

// The cat seen through the crack in the wall (PORT_CENTRED_CRACK): BG1 is the picture, 256x256, and BG0 the
// bars above and below. The game slides 96 lines down it; the view holds 240 of the 256, so it
// slides the 16 that are left in the same time. The window keeps the map from repeating at the sides, where
// the picture is black up to its edges. False when the frame is not as expected.
static bool CrackScene(PpuGpu3DSFrameView *view, const struct PpuLines3dsFrame *lines)
{
    enum { LEFT = (PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2, MAP = 256, GAME_SLIDE = 96 };
    const uint8_t *mid = lines->io + (PORT_VIEW_FULL_HEIGHT / 2) * PPU_LINES_3DS_ROW;
    const int vofs = (mid[0x16] | mid[0x17] << 8) & 0x1FF;
    int line;

    if ((lines->dispcnt[PORT_VIEW_FULL_HEIGHT / 2] & 0xFF07u) != 0x0300u || (mid[0x0B] & 0xC0u) != 0 || vofs > GAME_SLIDE)
        return false;
    CopyLineIo(lines->io);
    for (line = 0; line < PORT_VIEW_FULL_HEIGHT; line++) {
        uint8_t *io = sRideIo + (size_t)line * PPU_LINES_3DS_ROW;

        sArtDispcnt[line] = (uint16_t)((lines->dispcnt[line] & ~0x0100u) | 0x2000u);
        io[0x00] = (uint8_t)sArtDispcnt[line];
        io[0x01] = (uint8_t)(sArtDispcnt[line] >> 8);
        io[0x14] = (uint8_t)-LEFT;
        io[0x15] = 1;
        io[0x16] = (uint8_t)(vofs * (MAP - PORT_VIEW_FULL_HEIGHT) / GAME_SLIDE);
        io[0x17] = 0;
        io[0x48] = 0x3F;  // WININ: everything
        io[0x4A] = 0x20;  // WINOUT: the backdrop, blending
        sDoorWin0[line * 2] = LEFT;
        sDoorWin0[line * 2 + 1] = LEFT + MAP;
    }
    view->ioPerLine = sRideIo;
    view->dispcntPerLine = sArtDispcnt;
    view->frameDispcnt = sArtDispcnt[0];
    view->win0Lines = sDoorWin0;
    return true;
}

// The car in the dark (PORT_CENTRED_DARK): BG0 the car's side and BG1 its wheels, its shadow and the road, 512x256
// maps that slide together; BG2 a black sheet that rises and uncovers the backdrop, white. The maps are
// empty above and below the GBA's screen, where the white would show: black goes on there. The car's
// maps end at its column 240, 16 pixels past the GBA's screen: its last column goes on to the right.
// The view and the slide are wider than the map together, and the columns after that one are the
// road's at the left of the screen while the car is still far to the right. The floor's light and the tail
// light, cut by the bars, go on in tiles of our own (dark_art.h), in tile numbers the scene does not use.
static bool DarkScene(PpuGpu3DSFrameView *view, const struct PpuLines3dsFrame *lines)
{
    enum { LEFT = (PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2, TOP = (PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 2 };
    enum { ROAD_ROW = 17, BLACK_ROW = 18, BODY_ROW = 8, LAST = 29, ROAD_COLUMN = 40, FLOOR = 0x180, TAIL = FLOOR + DARK_FLOOR_TILES,
           WHEEL = TAIL + DARK_TAIL_ROWS * DARK_TAIL_COLS, LIGHT_ROWS = 5, LIGHT_COLS = 3, LIGHT2_LEFT = 35 };
    static const uint16_t kSteps[DARK_FLOOR_STEPS] = { 0x109, 0x0C7, 0x0DE, 0x0F2 };
    const uint8_t *mid = lines->io + (PORT_VIEW_FULL_HEIGHT / 2) * PPU_LINES_3DS_ROW;
    const int hofs = ((mid[0x10] | mid[0x11] << 8) & 0x1FF) - 512;
    uint16_t *road = (uint16_t *)(void *)(sDoorVram + 0x9000), *sheet = (uint16_t *)(void *)(sDoorVram + 0xA000);
    uint16_t *body = (uint16_t *)(void *)(sDoorVram + 0x8000);
    uint16_t black;
    int line, c, r, n;

    if ((lines->dispcnt[PORT_VIEW_FULL_HEIGHT / 2] & 0xFF07u) != 0x0700u || mid[0x09] != 0x50 || mid[0x0B] != 0x52 ||
        mid[0x0D] != 0x14)
        return false;
    memcpy(sDoorVram, (const uint8_t *)WL4_3DS_VRAM_HOST, sizeof(sDoorVram));
    black = road[BLACK_ROW * 32];
    for (c = LAST + 1; c < ROAD_COLUMN; c++) {
        uint16_t *to = road + (c >> 5) * 0x400 + (c & 31);

        if (c * 8 - hofs + LEFT < PORT_VIEW_FULL_WIDTH)
            for (r = BODY_ROW; r < ROAD_ROW; r++)
                to[r * 32] = road[r * 32 + LAST];
        else
            to[ROAD_ROW * 32] = road[0x400 + ROAD_ROW * 32 + (ROAD_COLUMN & 31)];
    }
    // The first tile of the road tells the step.
    for (r = 0; r < DARK_FLOOR_STEPS - 1 && (road[ROAD_ROW * 32] & 0x3FF) != kSteps[r]; r++) {}
    memcpy(sDoorVram + FLOOR * 32, gDarkFloorTiles[r * DARK_FLOOR_TILES], DARK_FLOOR_TILES * 32);
    memcpy(sDoorVram + TAIL * 32, gDarkTailTiles, sizeof(gDarkTailTiles));
    for (c = 0; c < 64; c++) {
        // The columns past the road's first ones, and those past the car that show at the left.
        const bool left = c >= ROAD_COLUMN || (c > LAST && c * 8 - hofs + LEFT >= PORT_VIEW_FULL_WIDTH);

        if (left || c + 1 < DARK_FLOOR_COLS)
            for (r = 0; r < DARK_FLOOR_ROWS; r++)
                road[(c >> 5) * 0x400 + (DARK_FLOOR_TOP + r) * 32 + (c & 31)] =
                    (uint16_t)(2u << 12 | (unsigned int)(FLOOR + r * DARK_FLOOR_COLS + (left ? 0 : c + 1)));
    }
    for (r = 0; r < DARK_TAIL_ROWS; r++)
        for (c = 0; c < DARK_TAIL_COLS; c++)
            body[(DARK_TAIL_TOP + r) * 32 + DARK_TAIL_LEFT + c] = (uint16_t)(TAIL + r * DARK_TAIL_COLS + c);
    // The other side of the car's back: the same light turned round, and the wheel.
    memcpy(sDoorVram + WHEEL * 32, gDarkWheelTiles, sizeof(gDarkWheelTiles));
    for (c = 32; c < ROAD_COLUMN && c * 8 - hofs + LEFT < PORT_VIEW_FULL_WIDTH; c++) {
        const int light = LIGHT2_LEFT + LIGHT_COLS - 1 - c, wheel = c - DARK_WHEEL_LEFT;

        if (light >= 0 && light < LIGHT_COLS)
            for (r = 0; r < LIGHT_ROWS; r++)
                body[0x400 + r * 32 + (c & 31)] = body[r * 32 + DARK_TAIL_LEFT + light] ^ 0x400;
        if (wheel >= 0 && wheel < DARK_WHEEL_COLS)
            for (r = 0; r < DARK_WHEEL_ROWS; r++)
                road[0x400 + (DARK_WHEEL_TOP + r) * 32 + (c & 31)] = (uint16_t)(WHEEL + r * DARK_WHEEL_COLS + wheel);
    }
    for (c = 0; c < 32; c++) {
        for (r = PORT_SCREEN_HEIGHT / 8; r < (PORT_SCREEN_HEIGHT + TOP) / 8; r++)
            road[r * 32 + c] = road[0x400 + r * 32 + c] = black;
        for (r = 32 - TOP / 8; r < 32; r++)
            sheet[r * 32 + c] = black;
    }
    CopyLineIo(lines->io);
    for (line = 0; line < PORT_VIEW_FULL_HEIGHT; line++)
        for (n = 0; n < 3; n++) {
            uint8_t *row = sRideIo + (size_t)line * PPU_LINES_3DS_ROW + 0x10 + n * 4;
            const int h = (row[0] | row[1] << 8) - LEFT, v = (row[2] | row[3] << 8) - TOP;

            row[0] = (uint8_t)h;
            row[1] = (uint8_t)((h >> 8) & 1);
            row[2] = (uint8_t)v;
            row[3] = (uint8_t)((v >> 8) & 1);
        }
    view->ioPerLine = sRideIo;
    view->memory.vram = sDoorVram;
    return true;
}

// The intro's beams of light and station with the generated art around them (intro_art.h): a 400x240
// picture of 4-bit tiles in the VRAM copy, the left half in BG0 and the right half in BG1 (a character
// base reaches 1024 tiles, and it has 1500), in the place of the game's BG2. Its colours are a palette
// of their own, filled from the live entries. False when the game's picture is not the one expected.
enum { ART_HALF_COLS = PORT_VIEW_FULL_WIDTH / 16, ART_ROWS = PORT_VIEW_FULL_HEIGHT / 8, ART_BLANK = ART_HALF_COLS * ART_ROWS };

static uint16_t sArtPalette[256];
static uint8_t sArtTiles[0x10000];
static const struct IntroArt *sArtBuilt;

static uint32_t ArtDigest(uint32_t digest, const uint8_t *from, size_t size)
{
    const uint32_t *words = (const uint32_t *)from;
    size_t i;

    for (i = 0; i < size / 4; i++)
        digest = (digest ^ words[i]) * 16777619u;
    return digest;
}

static void ArtPut(int x, int y, unsigned int colour)
{
    const int column = x / 8, half = column >= ART_HALF_COLS;
    const unsigned int tile = (unsigned int)(y / 8 * ART_HALF_COLS + column - (half ? ART_HALF_COLS : 0));

    sArtTiles[(half ? 0x8000u : 0u) + tile * 32u + (unsigned int)(y & 7) * 4u + (unsigned int)(x & 7) / 2u] |=
        (uint8_t)(colour << ((x & 1) * 4));
}

static void ArtBuild(const struct IntroArt *art, bool station)
{
    const uint8_t *vram = (const uint8_t *)WL4_3DS_VRAM_HOST;
    const struct DoorBg bg = { vram, 0x9000u, 0u, 32u, 32u };
    const uint8_t *run = art->runs, *end = art->runs + art->size;
    unsigned int left = 0, colour = 0, i;
    int x, y;

    memset(sArtTiles, 0, sizeof(sArtTiles));
    for (y = 0; y < PORT_VIEW_FULL_HEIGHT; y++)
        for (x = 0; x < PORT_VIEW_FULL_WIDTH; x++) {
            const int gx = x - INTRO_ART_LEFT, gy = y - INTRO_ART_TOP;

            if (gx >= 0 && gx < INTRO_ART_INNER_WIDTH && gy >= 0 && gy < INTRO_ART_INNER_HEIGHT) {
                const int sy = gy + 16;
                unsigned int p;

                if (station) {
                    p = vram[sy * PORT_SCREEN_WIDTH + gx];
                } else {
                    const uint16_t e = DoorEntry(&bg, gx / 8, sy / 8);
                    const int tx = (e & 0x400u) ? 7 - (gx & 7) : gx & 7, ty = (e & 0x800u) ? 7 - (sy & 7) : sy & 7;

                    p = (vram[(e & 0x3FFu) * 32u + (unsigned int)(ty * 4 + tx / 2)] >> ((tx & 1) * 4)) & 0xFu;
                    if (p != 0)
                        p += (unsigned int)(e >> 12) * 16u;
                }
                ArtPut(x, y, art->colours[p]);
                continue;
            }
            if (left == 0 && run < end) {
                left = (*run >> 4) + 1u;
                colour = *run++ & 0xFu;
            }
            if (left != 0)
                left--;
            ArtPut(x, y, colour);
        }
    // The maps, 64x32 each, after the tiles of their half.
    for (i = 0; i < 2; i++)
        for (y = 0; y < 32; y++)
            for (x = 0; x < 64; x++) {
                const int column = x - (i ? ART_HALF_COLS : 0);
                const unsigned int entry = column >= 0 && column < ART_HALF_COLS && y < ART_ROWS
                                               ? (unsigned int)(y * ART_HALF_COLS + column) : (unsigned int)ART_BLANK;
                uint8_t *p = sArtTiles + (i ? 0xE000u : 0x6000u) + (unsigned int)((x >> 5) * 0x800 + (y * 32 + (x & 31)) * 2);

                p[0] = (uint8_t)entry;
                p[1] = (uint8_t)(entry >> 8);
            }
}

static bool ArtScene(PpuGpu3DSFrameView *view, const struct PpuLines3dsFrame *lines)
{
    const bool station = lines->centred == PORT_CENTRED_STATION;
    const struct IntroArt *art = station ? &gIntroArtStation : &gIntroArtBeams;
    const uint8_t *vram = (const uint8_t *)WL4_3DS_VRAM_HOST;
    const uint16_t dispcnt = lines->dispcnt[PORT_VIEW_FULL_HEIGHT / 2];
    uint32_t digest = 2166136261u;
    unsigned int i;

    if ((dispcnt & 0x0700u) != 0x0400u || (dispcnt & 0x17u) != (station ? 4u : 0u))
        return false;
    if (station)
        digest = ArtDigest(digest, vram + 16 * PORT_SCREEN_WIDTH, INTRO_ART_INNER_HEIGHT * PORT_SCREEN_WIDTH);
    else
        digest = ArtDigest(ArtDigest(digest, vram + 0x9080, 0x400), vram, 0x4000);
    if (digest != art->digest)
        return false;
    if (sArtBuilt != art) {
        ArtBuild(art, station);
        sArtBuilt = art;
    }
    memcpy(sDoorVram, sArtTiles, sizeof(sArtTiles));
    memcpy(sDoorVram + 0x10000, vram + 0x10000, 0x8000);
    memcpy(sArtPalette, view->memory.bg_palette, sizeof(sArtPalette));
    for (i = 1; i < 16; i++)
        sArtPalette[i] = view->memory.bg_palette[art->entries[i]];
    CopyLineIo(lines->io);
    for (i = 0; i < PORT_VIEW_FULL_HEIGHT; i++) {
        uint8_t *io = sRideIo + (size_t)i * PPU_LINES_3DS_ROW;
        const uint16_t cnt = (uint16_t)((io[0x0C] & 3u) | 0x4000u);

        sArtDispcnt[i] = (uint16_t)((lines->dispcnt[i] & ~0x0717u) | 0x0300u);
        io[0x00] = (uint8_t)sArtDispcnt[i];
        io[0x01] = (uint8_t)(sArtDispcnt[i] >> 8);
        io[0x08] = (uint8_t)cnt;
        io[0x09] = (uint8_t)(cnt >> 8 | 0x0C);
        io[0x0A] = (uint8_t)(cnt | 2u << 2);
        io[0x0B] = (uint8_t)(cnt >> 8 | 0x1C);
        memset(io + 0x10, 0, 8);
        if (io[0x50] & 0x04u)
            io[0x50] |= 0x03u;
        if (io[0x51] & 0x04u)
            io[0x51] |= 0x03u;
    }
    view->ioPerLine = sRideIo;
    view->dispcntPerLine = sArtDispcnt;
    view->frameDispcnt = sArtDispcnt[0];
    view->affine = false;
    view->memory.vram = sDoorVram;
    view->memory.bg_palette = sArtPalette;
    return true;
}

// The newspaper (PORT_CENTRED_NEWS) with the generated art around it (intro_art.h). BG2 stays the game's
// paper, moved to the middle of a 512 wide map, and BG3, unused by the game, holds the paper around it, sliding
// with it. BG0 is the line being typed, without the bars it drew above and below. BG1 is the cat's shadow
// that rises: it starts lower, as the wider view would already show its ears, and its last row goes on
// down to the view's edge. Its map is written where its scroll looks, so that every line has the same registers:
// with a scroll of its own a line, the GPU drew the scene in 240 bands. Returns false when the game's
// picture is not the one expected.
static bool NewsScene(PpuGpu3DSFrameView *view, const struct PpuLines3dsFrame *lines)
{
    enum { TOP = (PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 2, BLANK = 0x3FF, AROUND = 0xC000, MAPS = 0x8000 };
    enum { BAR_ROWS = 2, TEXT_COLS = PORT_SCREEN_WIDTH / 8, SHADOW_START = 144, SHADOW_LAST = PORT_SCREEN_HEIGHT / 8 - 1 };
    const uint8_t *vram = (const uint8_t *)WL4_3DS_VRAM_HOST;
    const uint8_t *mid = lines->io + (PORT_VIEW_FULL_HEIGHT / 2) * PPU_LINES_3DS_ROW;
    const uint16_t *text = (const uint16_t *)(const void *)(vram + 0x8000);
    const uint16_t *shadow = (const uint16_t *)(const void *)(vram + 0x8800);
    uint16_t *map = (uint16_t *)(void *)(sDoorVram + MAPS);
    int rise = ((mid[0x16] | mid[0x17] << 8) & 0x1FF), slide = (mid[0x1A] | mid[0x1B] << 8) & 0x1FF;
    unsigned int i, next = 0;
    int line, n, r, c;

    if ((lines->dispcnt[PORT_VIEW_FULL_HEIGHT / 2] & 0xFF07u) != 0x0700u || mid[0x09] != 0xD0 || mid[0x0B] != 0x91 ||
        mid[0x0D] != 0x13 || slide > 16 || ArtDigest(2166136261u, vram, 0x5000) != gIntroNewsDigest)
        return false;
    memcpy(sDoorVram, vram, 0x8000);
    memcpy(sDoorVram + AROUND, gIntroNewsTiles, sizeof(gIntroNewsTiles));
    for (i = 0; i < 4 * 0x800; i++)
        map[i] = BLANK;
    for (r = 0; r < INTRO_NEWS_ROWS; r++)
        for (c = 0; c < INTRO_NEWS_COLS; c++) {
            const unsigned int cell = (unsigned int)((c >> 5) * 0x400 + r * 32 + (c & 31));
            const int col = c - INTRO_NEWS_LEFT, row = r - INTRO_NEWS_TOP;

            if (row < 0 || row >= INTRO_NEWS_INNER_ROWS || col < 0 || col >= INTRO_NEWS_INNER_COLS) {
                map[3 * 0x800 + cell] = (uint16_t)(gIntroNewsBanks[next] << 12 | next);
                next++;
                continue;
            }
            map[2 * 0x800 + cell] = ((const uint16_t *)(const void *)(vram + 0x9800))[row * 32 + col];
            if (col < TEXT_COLS && row >= BAR_ROWS && row < INTRO_NEWS_INNER_ROWS - BAR_ROWS)
                map[cell] = text[row * 32 + col];
        }
    if (rise >= 256)
        rise -= 512;
    rise = rise * (PORT_VIEW_FULL_HEIGHT - TOP) / SHADOW_START - TOP;  // the view's first line; starts below the view
    for (r = rise >> 3; r <= (rise + PORT_VIEW_FULL_HEIGHT - 1) >> 3; r++)
        for (c = 0; r >= 0 && c < INTRO_NEWS_INNER_COLS; c++) {
            const int to = c + INTRO_NEWS_LEFT;

            map[0x800 + (to >> 5) * 0x400 + (r & 31) * 32 + (to & 31)] = shadow[(r < SHADOW_LAST ? r : SHADOW_LAST) * 32 + c];
        }
    CopyLineIo(lines->io);
    for (line = 0; line < PORT_VIEW_FULL_HEIGHT; line++) {
        uint8_t *io = sRideIo + (size_t)line * PPU_LINES_3DS_ROW;

        sArtDispcnt[line] = (uint16_t)(lines->dispcnt[line] | 0x0800u);
        io[0x01] = (uint8_t)(sArtDispcnt[line] >> 8);
        io[0x0E] = 3u | (AROUND / 0x4000) << 2;  // BG3CNT: behind the rest
        for (n = 0; n < 4; n++)
            io[0x09 + n * 2] = (uint8_t)(0x40 | (MAPS / 0x800 + n * 2));
        memset(io + 0x10, 0, 16);
        io[0x16] = (uint8_t)rise;
        io[0x17] = (uint8_t)((rise >> 8) & 1);
        io[0x1A] = io[0x1E] = (uint8_t)slide;
        // BG3 takes part in the fades and the shadow's blending as BG2 does.
        io[0x50] |= (uint8_t)((io[0x50] & 0x04u) << 1);
        io[0x51] |= (uint8_t)((io[0x51] & 0x04u) << 1);
    }
    view->ioPerLine = sRideIo;
    view->dispcntPerLine = sArtDispcnt;
    view->frameDispcnt = sArtDispcnt[0];
    view->memory.vram = sDoorVram;
    return true;
}

static void CentreOam(const uint16_t *oam, int scene, int shift)
{
    const bool ride = scene == PORT_CENTRED_RIDE, intro = scene >= PORT_CENTRED_RIDE;
    // A sprite's X from here on is one to the left of the screen: the car's go far to the left.
    const int wrap = scene == PORT_CENTRED_CAR ? PORT_SCREEN_WIDTH : 344;
    static const uint8_t kWidth[3][4] = { { 8, 16, 32, 64 }, { 16, 32, 32, 64 }, { 8, 8, 16, 32 } };
    static const uint8_t kHeight[3][4] = { { 8, 16, 32, 64 }, { 8, 8, 16, 32 }, { 16, 32, 32, 64 } };
    const int left = (PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2;
    const int top = (PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 2;
    unsigned int i;

    memcpy(sOamCentred, oam, sizeof(sOamCentred));
    for (i = 0; i < 128; i++) {
        uint16_t *entry = &sOamCentred[i * 4];
        const unsigned int shape = entry[0] >> 14, size = entry[1] >> 14;
        const int doubled = (entry[0] & 0x300) == 0x300 ? 2 : 1;
        int width, height, x = entry[1] & 0x1FF, y = entry[0] & 0xFF;

        sObjParked[i] = entry[0] == 0x00FF && entry[1] == 0x00FF && entry[2] == 0;
        sObjYNegative[i] = 0;
        if (shape == 3)
            continue;
        width = kWidth[shape][size] * doubled;
        height = kHeight[shape][size] * doubled;
        // The ride leaves out the sprites past either edge (PortIntroRideOamHidden), so a position
        // is that of one that shows.
        if (intro ? x >= wrap : x + width > 512)
            x -= 512;
        if (y + height > 256)
            y -= 256;
        // The ride parks its unused sprites just below the GBA's screen.
        if (ride && y >= PORT_SCREEN_HEIGHT) {
            sObjParked[i] = 1;
            continue;
        }
        // The other scenes of the intro too, at the left edge.
        if (intro && x == 0 && (y == PORT_SCREEN_HEIGHT || y == 0xD0)) {
            sObjParked[i] = 1;
            continue;
        }
        x += left - shift;
        y += top;
        if (x >= PORT_VIEW_FULL_WIDTH || x + width <= 0 || y >= PORT_VIEW_FULL_HEIGHT || y + height <= 0) {
            sObjParked[i] = 1;
            continue;
        }
        sObjYNegative[i] = y < 0;
        entry[0] = (uint16_t)((entry[0] & 0xFF00) | (y & 0xFF));
        entry[1] = (uint16_t)((entry[1] & 0xFE00) | (x & 0x1FF));
    }
}

// The ride's rocks end in a straight line at the GBA's bottom edge. Each gets a base below it, made from
// its own pixels: the last rows mirrored downwards, so its cracks go on, to a depth that is rounded at
// the sides and uneven in the middle, closed with its dark line and the light one outside it. They are
// rows 160-167, in the 22 OBJ tiles the scene leaves free, and row 159 (the line) is drawn over in the
// rocks' tiles; all in the VRAM copy.
enum { ROCKS = 4, ROCK_TILES = 22, ROCK_FREE_TILE = 0x1CA, ROCK_LINE = 159, ROCK_TOP = 144, ROCK_ROWS = 24, ROCK_WIDTH = 64 };
enum { ROCK_LIGHT = 12, ROCK_DARK = 13, ROCK_FILL = 10 };

struct RockPiece {
    uint8_t rock, dx, y, cols, rows;
    uint16_t tile;
};

static const struct RockPiece kRockPieces[] = {
    { 0, 0, 136, 2, 2, 0x0CE }, { 0, 16, 136, 1, 2, 0x0D0 }, { 0, 24, 136, 1, 1, 0x078 }, { 0, 24, 144, 1, 1, 0x079 },
    { 0, 0, 152, 4, 1, 0x0EA }, { 1, 0, 128, 4, 2, 0x118 },  { 1, 32, 128, 1, 2, 0x11C }, { 1, 0, 144, 2, 2, 0x11D },
    { 1, 16, 144, 1, 2, 0x11F }, { 1, 24, 144, 4, 2, 0x140 }, { 2, 8, 128, 4, 2, 0x097 }, { 2, 0, 144, 4, 2, 0x09B },
    { 2, 32, 144, 1, 2, 0x09F }, { 3, 0, 128, 4, 2, 0x08E },  { 3, 0, 144, 4, 2, 0x092 }, { 3, 32, 144, 1, 2, 0x096 },
};
static const struct {
    uint8_t depth, cols, firstTile;
} kRockBases[ROCKS] = { { 6, 4, 0 }, { 7, 8, 4 }, { 7, 5, 12 }, { 7, 5, 17 } };

static uint8_t sRockTiles[ROCK_TILES * 32];
static uint8_t sRockLine[ROCKS][ROCK_WIDTH];  // row 159 of each rock, 0 where it is left as it is
static uint32_t sRockDigest;

static uint8_t *RockPixel(uint8_t *obj, const struct RockPiece *piece, int x, int y)
{
    return obj + ((piece->tile + (unsigned int)(y / 8 * 32 + x / 8)) & 0x3FFu) * 32u + (unsigned int)((y & 7) * 4 + (x & 7) / 2);
}

static void RockBuild(uint8_t *obj, unsigned int rock)
{
    static const uint8_t kUneven[16] = { 0, 1, 1, 0, 2, 2, 1, 0, 1, 2, 1, 1, 0, 0, 1, 2 };
    uint8_t px[ROCK_ROWS][ROCK_WIDTH];
    int depth[ROCK_WIDTH + 2], first = ROCK_WIDTH, last = -1, x, y, j, n;
    const int line = ROCK_LINE - ROCK_TOP;
    unsigned int i;

    memset(px, 0, sizeof(px));
    memset(depth, 0, sizeof(depth));
    for (i = 0; i < sizeof(kRockPieces) / sizeof(kRockPieces[0]); i++) {
        const struct RockPiece *piece = &kRockPieces[i];

        if (piece->rock != rock)
            continue;
        for (y = 0; y < piece->rows * 8; y++)
            for (x = 0; x < piece->cols * 8; x++) {
                const int row = piece->y + y - ROCK_TOP;
                const uint8_t p = (uint8_t)((*RockPixel(obj, piece, x, y) >> ((x & 1) * 4)) & 0xFu);

                if (row >= 0 && p != 0 && px[row][piece->dx + x] == 0)
                    px[row][piece->dx + x] = p;
            }
    }
    for (x = 0; x < ROCK_WIDTH; x++)
        if (px[line - 1][x] != 0) {
            if (first > x)
                first = x;
            last = x;
        }
    n = last - first + 1;
    for (x = first; x <= last; x++) {
        const float t = (float)(2 * (x - first) + 1 - n) / (float)n;
        const float d = (float)kRockBases[rock].depth * sqrtf(1.0f - t * t * t * t);

        depth[x + 1] = (int)(d + 0.5f);
        if (d > 3.0f)
            depth[x + 1] -= kUneven[((unsigned int)(x - first) / 4u + rock * 5u) & 15u];
        if (depth[x + 1] < 0)
            depth[x + 1] = 0;
    }
    for (x = first; x <= last; x++) {
        const int d = depth[x + 1];
        int open = d;

        if (open > depth[x])
            open = depth[x];
        if (open > depth[x + 2])
            open = depth[x + 2];
        for (j = 0; j <= d; j++) {
            uint8_t p = px[line - 2 - j][x];

            if (p == 0 || p == ROCK_LIGHT)
                p = ROCK_FILL;
            px[line + j][x] = j > open || j == d ? ROCK_DARK : p;
        }
        if (d >= 2)
            px[line + d - 1][x] = ROCK_DARK;
    }
    for (x = 0; x < ROCK_WIDTH; x++)
        sRockLine[rock][x] = x >= first && x <= last ? px[line][x] : 0;
    for (y = line + 1; y < ROCK_ROWS; y++)
        for (x = 0; x < kRockBases[rock].cols * 8; x++) {
            uint8_t p = px[y][x];

            if (p == 0 && ((px[y - 1][x] != 0 && px[y - 1][x] != ROCK_LIGHT) ||
                           (x > 0 && px[y][x - 1] != 0 && px[y][x - 1] != ROCK_LIGHT) ||
                           (x + 1 < ROCK_WIDTH && px[y][x + 1] != 0 && px[y][x + 1] != ROCK_LIGHT)))
                p = px[y][x] = ROCK_LIGHT;
            sRockTiles[(kRockBases[rock].firstTile + x / 8) * 32 + (y - line - 1) * 4 + (x & 7) / 2] |=
                (uint8_t)(p << ((x & 1) * 4));
        }
}

// After CentreOam, over the game's OAM: the bases of the rocks in sight, as more sprites.
static void RideRocks(PpuGpu3DSFrameView *view, const uint16_t *oam)
{
    uint8_t *obj = sDoorVram + 0x10000;
    uint32_t digest = 2166136261u;
    unsigned int i, k, slot = 127;
    int left[ROCKS];
    int x;

    memcpy(sDoorVram, (const uint8_t *)WL4_3DS_VRAM_HOST, sizeof(sDoorVram));
    view->memory.vram = sDoorVram;
    if (view->frameDispcnt & 0x40u)
        return;
    for (i = 0; i < ROCK_TILES * 32; i++)
        if (obj[ROCK_FREE_TILE * 32 + i] != 0)
            return;
    for (i = 0; i < ROCKS; i++)
        left[i] = 0x7FFF;
    for (k = 0; k < 128; k++) {
        const uint16_t *entry = &oam[k * 4];

        if ((entry[0] & 0x300u) == 0x200u || (entry[2] >> 12) != 3u)
            continue;
        for (i = 0; i < sizeof(kRockPieces) / sizeof(kRockPieces[0]); i++)
            if ((entry[2] & 0x3FFu) == kRockPieces[i].tile && (entry[0] & 0xFFu) == kRockPieces[i].y) {
                x = entry[1] & 0x1FF;
                left[kRockPieces[i].rock] = (x >= 344 ? x - 512 : x) - kRockPieces[i].dx;
            }
    }
    for (i = 0; i < sizeof(kRockPieces) / sizeof(kRockPieces[0]); i++)
        for (k = 0; k < kRockPieces[i].rows; k++)
            digest = ArtDigest(digest, obj + (kRockPieces[i].tile + k * 32u) * 32u, kRockPieces[i].cols * 32u);
    if (digest != sRockDigest) {
        memset(sRockTiles, 0, sizeof(sRockTiles));
        for (i = 0; i < ROCKS; i++)
            RockBuild(obj, i);
        sRockDigest = digest;
    }
    memcpy(obj + ROCK_FREE_TILE * 32, sRockTiles, sizeof(sRockTiles));
    for (i = 0; i < sizeof(kRockPieces) / sizeof(kRockPieces[0]); i++) {
        const struct RockPiece *piece = &kRockPieces[i];

        if (piece->y + piece->rows * 8 != ROCK_LINE + 1)
            continue;
        for (x = 0; x < piece->cols * 8; x++) {
            const uint8_t p = sRockLine[piece->rock][piece->dx + x];
            uint8_t *at = RockPixel(obj, piece, x, piece->rows * 8 - 1);

            if (p != 0)
                *at = (uint8_t)((*at & (0xF0u >> ((x & 1) * 4))) | p << ((x & 1) * 4));
        }
    }
    for (i = 0; i < ROCKS; i++) {
        unsigned int column = 0;

        while (left[i] != 0x7FFF && column < kRockBases[i].cols) {
            const unsigned int cols = kRockBases[i].cols - column >= 4u ? 4u : 1u;  // 32x8 or 8x8
            uint16_t *entry;

            x = left[i] + (int)column * 8 + (PORT_VIEW_FULL_WIDTH - PORT_SCREEN_WIDTH) / 2;
            if (x > -32 && x < PORT_VIEW_FULL_WIDTH) {
                while (slot > 0 && !sObjParked[slot] && (sOamCentred[slot * 4] & 0x300u) != 0x200u)
                    slot--;
                if (slot == 0)
                    return;
                entry = &sOamCentred[slot * 4];
                entry[0] = (uint16_t)((cols == 4u ? 0x4000u : 0u) | (ROCK_LINE + 1 + (PORT_VIEW_FULL_HEIGHT - PORT_SCREEN_HEIGHT) / 2));
                entry[1] = (uint16_t)((cols == 4u ? 0x4000u : 0u) | (x & 0x1FF));
                entry[2] = (uint16_t)(0x3000u | (ROCK_FREE_TILE + kRockBases[i].firstTile + column));
                sObjParked[slot] = 0;
                sObjYNegative[slot] = 0;
            }
            column += cols;
        }
    }
}

// The door opening's Wario: one 64x64 sprite of his back, scaled as he walks in, whose art stops at
// his shoulders (the GBA's bottom edge hid the rest). Its continuation (door_art.c, made with a
// generative AI, PLAN D20) is drawn as more sprites with his matrix, each placed where its part of
// the canvas lands, their tiles written to free OBJ tiles of the door's VRAM copy: 32x32 pieces
// below the sprite, 16x32 ones beside it. Only over the sprite it was made for (its digest), and
// only with 2D OBJ mapping, as the scene has.
static const struct {
    uint8_t x, y, shape, size;
} kDoorPieces[] = {
    { 0, 0, 2, 2 },  { 0, 32, 2, 2 },  { 80, 0, 2, 2 },  { 80, 32, 2, 2 },
    { 0, 64, 0, 2 }, { 32, 64, 0, 2 }, { 64, 64, 0, 2 }, { 0, 96, 0, 2 }, { 32, 96, 0, 2 }, { 64, 96, 0, 2 },
};

static unsigned int DoorArtPixel(int x, int y)
{
    if (x < 0 || y < 0 || x >= DOOR_ART_WIDTH || y >= DOOR_ART_HEIGHT)
        return 0;
    return (gDoorArt[(y * DOOR_ART_WIDTH + x) / 2] >> ((x & 1) * 4)) & 0xFu;
}

static void DoorWario(uint16_t dispcnt)
{
    static const uint8_t kWidth[3][4] = { { 8, 16, 32, 64 }, { 16, 32, 32, 64 }, { 8, 8, 16, 32 } };
    static const uint8_t kHeight[3][4] = { { 8, 16, 32, 64 }, { 8, 8, 16, 32 }, { 16, 32, 32, 64 } };
    uint8_t used[1024];
    uint8_t *objTiles = sDoorVram + 0x10000;
    int wario = -1, slot = 127;
    unsigned int i, k;

    if (dispcnt & 0x40u)
        return;
    memset(used, 0, sizeof(used));
    for (i = 0; i < 128; i++) {
        const uint16_t *entry = &sOamCentred[i * 4];
        const unsigned int shape = entry[0] >> 14, size = entry[1] >> 14, tile = entry[2] & 0x3FFu;
        const unsigned int tw = shape == 3 ? 0 : kWidth[shape][size] / 8u * ((entry[0] & 0x2000u) ? 2u : 1u);
        const unsigned int th = shape == 3 ? 0 : kHeight[shape][size] / 8u;
        unsigned int tx, ty;
        uint32_t digest = 2166136261u;

        if (sObjParked[i] || (entry[0] & 0x300u) == 0x200u)
            continue;
        for (ty = 0; ty < th; ty++)
            for (tx = 0; tx < tw; tx++)
                used[(tile + ty * 32u + tx) & 0x3FFu] = 1;
        if (wario >= 0 || (entry[0] & 0x300u) != 0x300u || shape != 0 || size != 3 || (entry[0] & 0x2000u))
            continue;
        for (ty = 0; ty < 8; ty++)
            for (k = 0; k < 8 * 32; k++)
                digest = (digest ^ objTiles[((tile + ty * 32u) * 32u + k) & 0x7FFFu]) * 16777619u;
        if (digest == gDoorArtSpriteDigest)
            wario = (int)i;
    }
    if (wario < 0)
        return;

    const uint16_t *body = &sOamCentred[wario * 4];
    const unsigned int group = (body[1] >> 9) & 31u;
    const int pa = (int16_t)sOamCentred[group * 16 + 3], pb = (int16_t)sOamCentred[group * 16 + 7];
    const int pc = (int16_t)sOamCentred[group * 16 + 11], pd = (int16_t)sOamCentred[group * 16 + 15];
    const float det = (float)pa * (float)pd - (float)pb * (float)pc;
    int x = body[1] & 0x1FF, y = body[0] & 0xFF;

    if (det == 0.0f)
        return;
    if (x >= PORT_VIEW_FULL_WIDTH)
        x -= 512;
    if (sObjYNegative[wario])
        y -= 256;
    // The double-size box's middle is the sprite's, at (32, 32) of the 64x64.
    const float cx = (float)x + 64.0f, cy = (float)y + 64.0f;
    const int artX = DOOR_ART_SPRITE_X + 32, artY = DOOR_ART_SPRITE_Y + 32;

    for (k = 0; k < sizeof(kDoorPieces) / sizeof(kDoorPieces[0]); k++) {
        const int w = kWidth[kDoorPieces[k].shape][kDoorPieces[k].size];
        const int h = kHeight[kDoorPieces[k].shape][kDoorPieces[k].size];
        const int tw = w / 8, th = h / 8;
        bool any = false;
        int px, py, tile = -1, tx, ty, row, col;

        for (py = 0; py < h && !any; py++)
            for (px = 0; px < w; px++)
                if (DoorArtPixel(kDoorPieces[k].x + px, kDoorPieces[k].y + py)) {
                    any = true;
                    break;
                }
        if (!any)
            continue;
        // A free tw x th block of the 32x32 tile grid.
        for (row = 0; row + th <= 32 && tile < 0; row++)
            for (col = 0; col + tw <= 32 && tile < 0; col++) {
                bool free = true;

                for (ty = 0; ty < th && free; ty++)
                    for (tx = 0; tx < tw; tx++)
                        if (used[(row + ty) * 32 + col + tx]) {
                            free = false;
                            break;
                        }
                if (free)
                    tile = row * 32 + col;
            }
        while (slot >= 0 && (!sObjParked[slot] || slot == wario))
            slot--;
        if (tile < 0 || slot < 0)
            return;
        for (ty = 0; ty < th; ty++)
            for (tx = 0; tx < tw; tx++) {
                uint8_t *t = objTiles + (unsigned int)(tile + ty * 32 + tx) * 32u;

                used[tile + ty * 32 + tx] = 1;
                for (py = 0; py < 8; py++)
                    for (px = 0; px < 8; px += 2)
                        t[py * 4 + px / 2] = (uint8_t)(
                            DoorArtPixel(kDoorPieces[k].x + tx * 8 + px, kDoorPieces[k].y + ty * 8 + py) |
                            DoorArtPixel(kDoorPieces[k].x + tx * 8 + px + 1, kDoorPieces[k].y + ty * 8 + py) << 4);
            }
        // The piece's middle, from the sprite's, in the texture; on the screen through the
        // inverse of the matrix (which maps the screen to the texture, 8.8).
        {
            const float dx = (float)(kDoorPieces[k].x + w / 2 - artX), dy = (float)(kDoorPieces[k].y + h / 2 - artY);
            const int left = (int)lroundf(cx + ((float)pd * dx - (float)pb * dy) * 256.0f / det) - w;
            const int top = (int)lroundf(cy + (-(float)pc * dx + (float)pa * dy) * 256.0f / det) - h;
            uint16_t *entry = &sOamCentred[slot * 4];

            if (left >= PORT_VIEW_FULL_WIDTH || left + 2 * w <= 0 || top >= PORT_VIEW_FULL_HEIGHT || top + 2 * h <= 0)
                continue;
            entry[0] = (uint16_t)((kDoorPieces[k].shape << 14) | (body[0] & 0x3C00u) | 0x300u | (top & 0xFF));
            entry[1] = (uint16_t)((kDoorPieces[k].size << 14) | (group << 9) | (left & 0x1FF));
            entry[2] = (uint16_t)((body[2] & 0xFC00u) | (unsigned int)tile);
            sObjParked[slot] = 0;
            sObjYNegative[slot] = top < 0;
            slot--;
        }
    }
}

// The escape's room tint (the game's BuildRoomTintPalette and UpdatePaletteInterpolation): every few
// frames the game rewrites all 256 BG colours as the base palette it keeps at 0x02020400 plus one
// offset per channel, ramped in and out, so every cached tile would be decoded again (D17). When
// PLTT's BG half is exactly that, the renderer decodes from the base, which does not change, and adds
// the offset as it draws the BG layers (PpuGpu3DSFrameView::bgTint). A colour that the game clamps
// (a channel near 0 or 31) ramps by less in the game; it is accepted and drawn at the current
// offset, clamped, so during a ramp it runs ahead of the game's by a step or a few. Anything else (the grayscale of
// the escape's end, palettes unrelated to the base) fails the test and is drawn as it is.
// gVideo3dsBgTintOff (PEEK/POKE) turns it off, to compare.
volatile u8 gVideo3dsBgTintOff;

static bool FindBgTint(const uint16_t *palette, const uint16_t *base, int8_t tint[3])
{
    unsigned short counts[3][63];
    unsigned int i, channel;

    if (palette[0] != base[0])
        return false;
    memset(counts, 0, sizeof(counts));
    for (i = 1; i < 256; i++)
        for (channel = 0; channel < 3; channel++) {
            int d = (int)((palette[i] >> (channel * 5)) & 31u) - (int)((base[i] >> (channel * 5)) & 31u);
            counts[channel][d + 31]++;
        }
    for (channel = 0; channel < 3; channel++) {
        unsigned int best = 31;
        for (i = 0; i < 63; i++)
            if (counts[channel][i] > counts[channel][best])
                best = i;
        tint[channel] = (int8_t)((int)best - 31);
    }
    if (tint[0] == 0 && tint[1] == 0 && tint[2] == 0)
        return false;
    for (i = 1; i < 256; i++)
        for (channel = 0; channel < 3; channel++) {
            int b = (int)((base[i] >> (channel * 5)) & 31u);
            int p = (int)((palette[i] >> (channel * 5)) & 31u);
            int d = tint[channel];
            if (p == b + d)
                continue;
            // A channel the room offset clamps ramps by less: between its base and the full offset.
            if (d > 0 ? (p >= b && p < b + d) : (p <= b && p > b + d))
                continue;
            return false;
        }
    return true;
}

// The boss door's zoom in a Full View (port/view.h, PortViewLayerZoom): the room's layers drawn
// zoomed from their rings, at the scroll the zoom keeps for them. The lines' registers are this
// frame's copy (ppu_lines_3ds.c), rewritten here for the zoomed layers.
static void ZoomLayers(PpuGpu3DSFrameView *view, const struct PpuLines3dsFrame *lines, int contentX, int contentY)
{
    struct PortViewZoom zoom;
    uint8_t *io = (uint8_t *)lines->io;
    int line;
    unsigned int bg;

    if (!PortViewLayerZoom(&zoom))
        return;
    for (bg = 0; bg < 4; bg++) {
        if (!((zoom.mask >> bg) & 1u))
            continue;
        for (line = 0; line < lines->height; line++) {
            uint8_t *row = io + (size_t)line * PPU_LINES_3DS_ROW + 0x10 + bg * 4;

            row[0] = (uint8_t)zoom.hofs[bg];
            row[1] = (uint8_t)(zoom.hofs[bg] >> 8);
            row[2] = (uint8_t)zoom.vofs[bg];
            row[3] = (uint8_t)(zoom.vofs[bg] >> 8);
        }
    }
    view->zoomMask = (uint8_t)zoom.mask;
    view->zoomPA = zoom.pa;
    view->zoomPB = zoom.pb;
    view->zoomPC = zoom.pc;
    view->zoomPD = zoom.pd;
    view->zoomX0 = zoom.x0 + zoom.pa * contentX + zoom.pb * contentY;
    view->zoomY0 = zoom.y0 + zoom.pc * contentX + zoom.pd * contentY;
}

// A mode 4 frame (the intro's station, the treasure after a boss): BG2 is a 240x160 bitmap of 8 bits a
// pixel, which the renderer, of tiles, does not know. It gets a mode 0 frame with the same picture as
// 8-bit tiles in the VRAM copy. The game never scrolls or turns it.
static void BitmapScene(PpuGpu3DSFrameView *view)
{
    enum { COLS = PORT_SCREEN_WIDTH / 8, ROWS = PORT_SCREEN_HEIGHT / 8, MAP = 0xA000 };
    const uint32_t *from = (const uint32_t *)(WL4_3DS_VRAM_HOST + ((view->frameDispcnt & 0x10u) ? 0xA000u : 0u));
    uint32_t *tiles = (uint32_t *)(void *)sDoorVram;
    uint16_t *map = (uint16_t *)(void *)(sDoorVram + MAP);
    unsigned int c, r, y;

    for (r = 0; r < ROWS; r++)
        for (y = 0; y < 8; y++)
            for (c = 0; c < COLS; c++, from += 2) {
                uint32_t *to = tiles + ((r * COLS + c) * 8u + y) * 2u;

                to[0] = from[0];
                to[1] = from[1];
            }
    memset(tiles + COLS * ROWS * 16, 0, 64);
    for (r = 0; r < 32; r++)
        for (c = 0; c < 32; c++)
            map[r * 32 + c] = (uint16_t)(c < COLS && r < ROWS ? r * COLS + c : COLS * ROWS);
    memcpy(sDoorVram + 0x10000, (const uint8_t *)WL4_3DS_VRAM_HOST + 0x10000, 0x8000);
    CopyLineIo(view->ioPerLine);
    for (y = 0; y < PORT_VIEW_FULL_HEIGHT; y++) {
        uint8_t *io = sRideIo + (size_t)y * PPU_LINES_3DS_ROW;

        sArtDispcnt[y] = (uint16_t)((view->dispcntPerLine[y] & ~0x0317u) & ~0x0800u);
        io[0x00] = (uint8_t)sArtDispcnt[y];
        io[0x01] = (uint8_t)(sArtDispcnt[y] >> 8);
        io[0x0C] = (uint8_t)((io[0x0C] & 0x43u) | 0x80u);
        io[0x0D] = MAP / 0x800;
        memset(io + 0x18, 0, 4);
    }
    view->ioPerLine = sRideIo;
    view->dispcntPerLine = sArtDispcnt;
    view->frameDispcnt = sArtDispcnt[0];
    view->memory.vram = sDoorVram;
}

static void FillView(PpuGpu3DSFrameView *view, bool wide)
{
    struct PpuLines3dsFrame lines;
    int contentX, contentY, contentWidth, contentHeight;

    PpuLines3dsLast(&lines);
    memset(view, 0, sizeof(*view));
    // No Minish Cap shadow tilemap here: -1 is "none" (0 would be a shadow starting at tile 0,
    // and the rings then drew the columns past 240 from it, black in a Full View).
    for (unsigned int bg = 0; bg < 4; bg++)
        view->wsShadowBaseTile[bg] = -1;
    view->width = PORT_SCREEN_WIDTH;
    view->height = PORT_SCREEN_HEIGHT;
    if (wide && lines.centred) {
        view->width = PORT_VIEW_FULL_WIDTH;
        view->height = PORT_VIEW_FULL_HEIGHT;
    } else if (wide) {
        // The part of the view the room covers, from the view's top-left: the rows and columns
        // the game drew it in (port/view.h, PortViewContent).
        PortViewContent(&contentX, &contentY, &contentWidth, &contentHeight);
        view->width = (unsigned)contentWidth;
        view->height = (unsigned)contentHeight;
    }
    view->frameDispcnt = lines.dispcnt[0];
    // Modes 1 and 2 have affine backgrounds (BG2, and BG3 in mode 2).
    view->affine = (view->frameDispcnt & 7u) == 1u || (view->frameDispcnt & 7u) == 2u;
    view->ioUniform = lines.uniform;
    view->memory.io_mem = PortIoHost();
    view->memory.vram = (uint8_t *)WL4_3DS_VRAM_HOST;
    view->memory.bg_palette = (uint16_t *)WL4_3DS_PLTT_HOST;
    view->memory.obj_palette = (uint16_t *)(WL4_3DS_PLTT_HOST + 0x200);
    if (!gVideo3dsBgTintOff &&
        FindBgTint(view->memory.bg_palette, (const uint16_t *)(WL4_3DS_EWRAM_HOST + 0x20400u), view->bgTint))
        view->bgTilePalette = (const uint16_t *)(WL4_3DS_EWRAM_HOST + 0x20400u);
    view->memory.oam_mem = sOamMergeSeeded ? sOamMerged : (uint16_t *)WL4_3DS_OAM_HOST;
    view->ioPerLine = lines.io;
    view->dispcntPerLine = lines.dispcnt;
    view->affineRefX = lines.bg2x;
    view->affineRefY = lines.bg2y;
    view->objYWrap = PORT_SCREEN_HEIGHT;
    view->bg3HofsBase = -1;
    if (wide && lines.centred) {
        // The affine background across the view; the text layers (BG0, BG1, and BG3 when not
        // affine) and the sprites in the GBA's screen in the middle.
        const uint8_t *door = lines.centred == PORT_CENTRED_DOOR ? DoorVram(&lines) : NULL;
        int shift = 0;

        view->bgNativeMask = (view->frameDispcnt & 7u) == 2u ? 0x03 : 0x0B;
        if (lines.centred == PORT_CENTRED_RIDE) {
            view->bgNativeMask = 0;
            view->bgRepeatMask = 0x0F;
            RideScroll(view, &lines);
        } else if (lines.centred == PORT_CENTRED_CAR) {
            view->bgNativeMask = 0;
            view->bgRepeatMask = 0x0F;
            shift = CarScene(view, &lines);
        } else if (lines.centred >= PORT_CENTRED_CRACK) {
            view->bgNativeMask = 0x0F;
            if (lines.centred == PORT_CENTRED_CRACK  ? CrackScene(view, &lines)
                : lines.centred == PORT_CENTRED_DARK ? DarkScene(view, &lines)
                : lines.centred == PORT_CENTRED_NEWS ? NewsScene(view, &lines)
                                                     : ArtScene(view, &lines)) {
                view->bgNativeMask = 0;
                view->bgRepeatMask = 0x0F;
            }
        } else if (door != NULL) {
            view->bgNativeMask = 0;
            view->bgRepeatMask = 0x0F;
            view->memory.vram = (uint8_t *)door;
            if (view->frameDispcnt & 0x2000u)
                view->win0Lines = DoorWindow(&lines);
        } else if ((view->frameDispcnt & 7u) == 1u)
            view->affinePicture = VortexPicture((uint16_t)(lines.io[0x0C] | lines.io[0x0D] << 8),
                                                &view->affinePictureVersion);
        CentreOam(view->memory.oam_mem, lines.centred, shift);
        if (lines.centred == PORT_CENTRED_RIDE)
            RideRocks(view, view->memory.oam_mem);
        if (door != NULL && Settings3dsGet()->aiArt)
            DoorWario(view->frameDispcnt);
        view->memory.oam_mem = sOamCentred;
        view->objYWrap = 256;
        view->objYNegative = sObjYNegative;
        view->objHidden = sObjParked;
    } else if (wide) {
        const uint16_t *oam = view->memory.oam_mem;
        unsigned int i;

        // The 512x256 maps cover the view: each layer is drawn across it from its own map.
        view->bgRepeatMask = 0x0F;
        view->windowsToViewEdges = true;
        // Y from the notes the game made (PortViewOamY), not from a wrap threshold.
        view->objYWrap = 256;
        // ResetFreeOam parks every unused entry at Y 255, X 255, tile 0: off the GBA screen,
        // but X 255 is inside a 400-pixel view, and Y 255 reads as -1, so ~110 of them would
        // be drawn on the top rows (one batch each). They are not part of the picture.
        for (i = 0; i < 128; i++) {
            sObjParked[i] = oam[i * 4] == 0x00FF && oam[i * 4 + 1] == 0x00FF && oam[i * 4 + 2] == 0;
            sObjYNegative[i] = PortViewOamY(i, oam[i * 4] & 0xFFu, 0) < 0;
        }
        view->objYNegative = sObjYNegative;
        view->objHidden = sObjParked;
        ZoomLayers(view, &lines, contentX, contentY);
    }
    if ((view->frameDispcnt & 7u) == 4u)
        BitmapScene(view);
}

static void DrawTop(C3D_RenderTarget *target, C3D_Tex *texture, const PpuGpu3DSFrameView *view, bool wide)
{
    static Tex3DS_SubTexture subtex;
    C2D_Image image;
    C2D_DrawParams params;
    float width = (float)view->width, height = (float)view->height;

    subtex.width = (u16)view->width;
    subtex.height = (u16)view->height;
    subtex.left = 0.0f;
    subtex.top = 1.0f;
    subtex.right = width / texture->width;
    subtex.bottom = 1.0f - height / texture->height;
    image.tex = texture;
    image.subtex = &subtex;
    memset(&params, 0, sizeof(params));
    if (wide) {
        // 1:1, centred: the whole screen, or a smaller room in the middle of it.
        params.pos.x = (float)((400 - (int)view->width) / 2);
        params.pos.y = (float)((240 - (int)view->height) / 2);
        params.pos.w = width;
        params.pos.h = height;
        C3D_TexSetFilter(texture, GPU_NEAREST, GPU_NEAREST);
    } else if (sStyle == VIDEO3DS_PIXEL_PERFECT) {
        params.pos.x = (400.0f - PORT_SCREEN_WIDTH) / 2.0f;
        params.pos.y = (240.0f - PORT_SCREEN_HEIGHT) / 2.0f;
        params.pos.w = PORT_SCREEN_WIDTH;
        params.pos.h = PORT_SCREEN_HEIGHT;
        C3D_TexSetFilter(texture, GPU_NEAREST, GPU_NEAREST);
    } else {
        // 1.5x: the whole height of the screen.
        params.pos.x = (400.0f - PORT_SCREEN_WIDTH * 1.5f) / 2.0f;
        params.pos.y = 0.0f;
        params.pos.w = PORT_SCREEN_WIDTH * 1.5f;
        params.pos.h = PORT_SCREEN_HEIGHT * 1.5f;
        C3D_TexSetFilter(texture, GPU_LINEAR, GPU_LINEAR);
    }
    C2D_Prepare();
    C2D_TargetClear(target, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(target);
    C2D_DrawImage(image, &params, NULL);
    C2D_Flush();
}

// Between frames: the right eye's target on the top screen, and the screen in 3D mode, while
// stereo_3ds.h says 3D is on (the setting, and the slider up). The transfer flags are citro2d's
// (C2D_CreateScreenTarget).
static void UpdateStereoOutput(void)
{
    static const u32 kFlags = GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0)
                              | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)
                              | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
    bool want = Stereo3DS_Active();

    if (want && sTopRight == NULL) {
        sTopRight = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH16);
        if (sTopRight == NULL)
            want = false;  // no VRAM for it: the screen stays 2D
    }
    if (want == sStereoLinked)
        return;
    if (want)
        C3D_RenderTargetSetOutput(sTopRight, GFX_TOP, GFX_RIGHT, kFlags);
    else
        C3D_RenderTargetDetachOutput(sTopRight);
    gfxSet3D(want);
    sStereoLinked = want;
}

// The time spent waiting for the GPU frame (the previous frame's display and drawing), in CPU
// ticks, so the profile can tell the waiting from the work.
static u64 sWaitTicks, sFrameWaitTicks;
// The GPU's drawing time per frame (citro3d's, in ms), summed and the worst, since the last take.
static float sGpuSum, sGpuMax;
static unsigned sGpuFrames;

static bool BeginTop(void)
{
    u64 t = svcGetSystemTick(), d;
    bool ok = PlatformGpu3DS_BeginCustomTop();
    d = svcGetSystemTick() - t;
    sWaitTicks += d;
    sFrameWaitTicks += d;
    return ok;
}

void Video3dsPaceToScreen(void)
{
    // At most one step a refresh: returns at once when a refresh has come since the last call
    // (the event stays signalled until taken), so a late step does not wait for another one.
    u64 t = svcGetSystemTick();

    gspWaitForEvent(GSPGPU_EVENT_VBlank0, false);
    sWaitTicks += svcGetSystemTick() - t;
}

unsigned long long Video3dsFrameWaitTicks(void)
{
    return sFrameWaitTicks;
}

void Video3dsTakeGpuTimes(unsigned *averageTenths, unsigned *worstTenths)
{
    *averageTenths = sGpuFrames ? (unsigned)(sGpuSum * 10.0f / (float)sGpuFrames) : 0;
    *worstTenths = (unsigned)(sGpuMax * 10.0f);
    sGpuSum = sGpuMax = 0.0f;
    sGpuFrames = 0;
}

unsigned long long Video3dsTakeWaitTicks(void)
{
    u64 t = sWaitTicks;
    sWaitTicks = 0;
    return t;
}

// An entry that draws something: not hidden, not part of the OBJ window, not one of the game's
// parked entries (ResetFreeOam: Y 255, X 255, tile 0).
static bool OamSlotShown(const uint16_t *oam, unsigned int i)
{
    uint16_t a0 = oam[i * 4], a1 = oam[i * 4 + 1];

    if ((a0 & 0x0300u) == 0x0200u)  // not affine, and the hide bit
        return false;
    if (((a0 >> 10) & 3u) == 2u)
        return false;
    return !(a0 == 0x00FFu && a1 == 0x00FFu && oam[i * 4 + 2] == 0);
}

// As MZM's (port/port_bios.c there): the OR of each slot's visibility over the steps since the
// last drawn frame. A slot shown now takes this step's entry; a slot hidden now keeps the entry
// it showed in a skipped step, so a sprite blinked off in the drawn step but on in a skipped one
// is still drawn, and blinking reads as on instead of strobing. A sprite that really went away
// stays one drawn frame longer. Only attributes 0-2 move: attribute 3 holds the affine
// parameters, which stay this step's.
void Video3dsOamTick(void)
{
    const uint16_t *now = (const uint16_t *)WL4_3DS_OAM_HOST;
    unsigned int i;

    if (!sOamMergeSeeded) {
        memcpy(sOamMerged, now, sizeof(sOamMerged));
        sOamMergeSeeded = true;
        return;
    }
    for (i = 0; i < 128; i++) {
        if (OamSlotShown(now, i) || !OamSlotShown(sOamMerged, i))
            memcpy(&sOamMerged[i * 4], &now[i * 4], 3 * sizeof(uint16_t));
        sOamMerged[i * 4 + 3] = now[i * 4 + 3];
    }
}

volatile unsigned gVideo3dsExtraUs;

void Video3dsSkipFrame(unsigned long long waitTicks)
{
    // A paced skip sleeps instead of waiting for the GPU frame: the profile counts it as waiting.
    sFrameWaitTicks = waitTicks;
    sWaitTicks += waitTicks;
    sStats.skipped++;
}

void Video3dsRenderFrame(void)
{
    PpuGpu3DSFrameView view;
    struct PpuLines3dsFrame lines;
    bool ok, ahead, wide;

    sFrameWaitTicks = 0;
    if (!sReady)
        return;
    {
        // The drawing of the frame before the one whose start BeginTop waits for.
        // citro3d counts from C3D_FrameEnd: what ran before it (PlatformGpu3DS_StartEarly) is added.
        float gpu = C3D_GetDrawingTime() + sEarlyMs;
        sGpuSum += gpu;
        sGpuFrames++;
        if (gpu > sGpuMax)
            sGpuMax = gpu;
    }
    PpuLines3dsLast(&lines);
    wide = FrameIsWide(&lines);
    FillView(&view, wide);
    sStats.frames++;
    // The slider and the scene, once a frame, before it is built; the screen's 3D mode only
    // between GPU frames.
    Stereo3DS_BeginFrame();
    if (!sFrameActive)
        UpdateStereoOutput();
    if (gVideo3dsExtraUs != 0) {
        // Busy, not asleep: a slow build keeps the CPU.
        u64 until = svcGetSystemTick() + (u64)gVideo3dsExtraUs * (SYSCLOCK_ARM11 / 1000000u);
        while (svcGetSystemTick() < until) {
        }
    }
    // The frame is built while the GPU may still draw the previous one when the renderer can
    // (build ahead); otherwise the GPU frame is claimed first (docs of port_ppu_gpu_3ds.h).
    ahead = PortPpuGpu3DS_BuildsAhead();
    gMain3dsPhase = MAIN3DS_VIDEO_BEGIN;
    ok = ahead || BeginTop();
    {
        PORT_PROFILE_BEGIN(start);
        gMain3dsPhase = MAIN3DS_VIDEO_BUILD;
        ok = ok && PortPpuGpu3DS_Preflight(&view);
        PORT_PROFILE_END(PORT_PROFILE_VIDEO_BUILD, start);
    }
    gMain3dsPhase = MAIN3DS_VIDEO_BEGIN;
    if (ahead)
        ok = BeginTop() && ok;
    {
        PORT_PROFILE_BEGIN(start);
        gMain3dsPhase = MAIN3DS_VIDEO_COMMIT;
        ok = ok && PortPpuGpu3DS_Commit(&view);
        PORT_PROFILE_END(PORT_PROFILE_VIDEO_BUILD, start);
    }
    if (!sFrameActive && !BeginTop()) {
        sStats.dropped++;
        return;
    }
    {
        // "draw": the GPU commands for the frame (the renderer's batches, both eyes) and the
        // picture on the top screen.
        PORT_PROFILE_BEGIN(start);
        gMain3dsPhase = MAIN3DS_VIDEO_DRAW;
        ok = ok && PortPpuGpu3DS_DrawPrepared();
        if (ok) {
            C3D_Tex *left = (C3D_Tex *)PortPpuGpu3DS_OutputTexture();
            C3D_Tex *right = (C3D_Tex *)PortPpuGpu3DS_OutputTextureRight();

            DrawTop(sTop, left, &view, wide);
            // 3D with nothing off the screen plane (outside the levels): both eyes the same.
            if (sStereoLinked)
                DrawTop(sTopRight, right != NULL ? right : left, &view, wide);
        }
        PORT_PROFILE_END(PORT_PROFILE_VIDEO_DRAW, start);
    }
    if (ok) {
        sStats.drawn++;
    } else {
        // Nothing the GPU can show for this frame: the screen keeps the last picture (no
        // software fallback, by design). The bottom screen counts these.
        sStats.failed++;
    }
    {
        PORT_PROFILE_BEGIN(start);
        gMain3dsPhase = MAIN3DS_VIDEO_END;
        Bottom3dsDraw();
        EndFrame();
        PORT_PROFILE_END(PORT_PROFILE_VIDEO_BOTTOM, start);
    }
    sFrameActive = false;
    // The next drawn frame starts its merge from the step it follows.
    sOamMergeSeeded = false;
}

void Video3dsGetStats(struct Video3dsStats *out)
{
    PortPpuGpu3DSStats gpu;

    *out = sStats;
    PortPpuGpu3DS_GetStats(&gpu);
    out->gpuFallbacks = (unsigned long)gpu.fallbackFrames;
    out->buildUnsupported = (unsigned long)gpu.buildFailures[PPU_GPU3DS_BUILD_UNSUPPORTED];
}

// citro3d's teardown (C3D_RenderTargetDelete, C3D_Fini) waits for the GPU to acknowledge every
// frame in its queue. If the GPU was taken away (HOME, the lid, the relaunch after SITE INSTALL)
// with a frame in flight, that acknowledgement never comes and the wait never returns: the exit
// hangs with both screens black (Minish Cap issue #2, sm-3ds issue #20). An empty frame drains
// the queue while the GPU is still ours, and the teardown runs on a thread with a timeout, so a
// queue that will not drain costs the exit a second, not the console.
static void RunThread(void *arg)
{
    ((void (*)(void))arg)();
}

static bool RunWithTimeout(void (*fn)(void), unsigned milliseconds)
{
    Thread thread = threadCreate(RunThread, (void *)fn, 32 * 1024, 0x30, -2, false);

    if (thread == NULL) {
        fn();
        return true;
    }
    // A timeout is a positive result code: only 0 means the thread ended. A stuck thread is left
    // behind; the process ends anyway.
    if (threadJoin(thread, (u64)milliseconds * 1000000ull) != 0)
        return false;
    threadFree(thread);
    return true;
}

static void DrainFrame(void)
{
    if (C3D_FrameBegin(0))
        C3D_FrameEnd(0);
}

static bool DrainQueue(void)
{
    if (!sReady || sFrameActive)
        return true;
    return RunWithTimeout(DrainFrame, 500);
}

static void Teardown(void)
{
    PortPpuGpu3DS_Shutdown();
    if (sTopRight != NULL) {
        C3D_RenderTargetDelete(sTopRight);
        sTopRight = NULL;
    }
    gfxSet3D(false);
    C2D_Fini();
    C3D_Fini();
}


// HOME or the lid is about to take the GPU: drain the queue while it is still ours.
static void OnAptEvent(APT_HookType hook, void *param)
{
    (void)param;
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP)
        DrainQueue();
}

void Video3dsExit(void)
{
    bool drained, done;

    if (!sReady)
        return;
    aptUnhook(&sAptHook);
    drained = DrainQueue();
    done = RunWithTimeout(Teardown, 1000);
    sReady = false;
    Os3dsLogQuiet("exit: GPU queue %s, teardown %s", drained ? "drained" : "did not drain", done ? "done" : "timed out");
}
