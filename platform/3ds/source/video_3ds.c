// The top screen: each frame is drawn by the GPU renderer (gpu/port_ppu_gpu_3ds*.c, from
// zelda-tmc-3ds) from the registers ppu_lines_3ds.c recorded per line and the GBA block's VRAM,
// palette and OAM, into a 512x256 texture; that texture is then drawn on the top screen.

#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>

#include <string.h>

#include "gba/gba_hw.h"
#include "gpu/port_ppu_gpu_3ds.h"
#include "gpu/platform_gpu_3ds.h"
#include "os_3ds.h"
#include "port/gba_io.h"
#include "ppu_lines_3ds.h"
#include "video_3ds.h"

static C3D_RenderTarget *sTop;
static bool sReady, sFrameActive;
static enum Video3dsStyle sStyle = VIDEO3DS_SCALED;
static struct Video3dsStats sStats;

bool PlatformGpu3DS_BeginCustomTop(void)
{
    if (!sReady)
        return false;
    if (sFrameActive)
        return true;
    // SYNCDRAW: the previous frame's drawing has retired before the builder reuses its buffers.
    if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW))
        return false;
    sFrameActive = true;
    return true;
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
    if (!C2D_Init(C2D_DEFAULT_MAX_OBJECTS))
        return false;
    C2D_Prepare();
    sTop = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    if (sTop == NULL)
        return false;
    sReady = true;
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

static void FillView(PpuGpu3DSFrameView *view)
{
    struct PpuLines3dsFrame lines;

    PpuLines3dsLast(&lines);
    memset(view, 0, sizeof(*view));
    view->width = MODE1_GBA_WIDTH;
    view->height = MODE1_GBA_HEIGHT;
    view->frameDispcnt = lines.dispcnt[0];
    // Modes 1 and 2 have affine backgrounds (BG2, and BG3 in mode 2).
    view->affine = (view->frameDispcnt & 7u) == 1u || (view->frameDispcnt & 7u) == 2u;
    view->ioUniform = lines.uniform;
    view->memory.io_mem = PortIoHost();
    view->memory.vram = (uint8_t *)WL4_3DS_VRAM_HOST;
    view->memory.bg_palette = (uint16_t *)WL4_3DS_PLTT_HOST;
    view->memory.obj_palette = (uint16_t *)(WL4_3DS_PLTT_HOST + 0x200);
    view->memory.oam_mem = (uint16_t *)WL4_3DS_OAM_HOST;
    view->ioPerLine = lines.io;
    view->dispcntPerLine = lines.dispcnt;
    view->affineRefX = lines.bg2x;
    view->affineRefY = lines.bg2y;
    view->objYWrap = MODE1_GBA_HEIGHT;
    view->bg3HofsBase = -1;
}

static void DrawTop(C3D_Tex *texture)
{
    static Tex3DS_SubTexture subtex;
    C2D_Image image;
    C2D_DrawParams params;

    subtex.width = MODE1_GBA_WIDTH;
    subtex.height = MODE1_GBA_HEIGHT;
    subtex.left = 0.0f;
    subtex.top = 1.0f;
    subtex.right = (float)MODE1_GBA_WIDTH / texture->width;
    subtex.bottom = 1.0f - (float)MODE1_GBA_HEIGHT / texture->height;
    image.tex = texture;
    image.subtex = &subtex;
    memset(&params, 0, sizeof(params));
    if (sStyle == VIDEO3DS_PIXEL_PERFECT) {
        params.pos.x = (400.0f - MODE1_GBA_WIDTH) / 2.0f;
        params.pos.y = (240.0f - MODE1_GBA_HEIGHT) / 2.0f;
        params.pos.w = MODE1_GBA_WIDTH;
        params.pos.h = MODE1_GBA_HEIGHT;
        C3D_TexSetFilter(texture, GPU_NEAREST, GPU_NEAREST);
    } else {
        // 1.5x: the whole height of the screen.
        params.pos.x = (400.0f - MODE1_GBA_WIDTH * 1.5f) / 2.0f;
        params.pos.y = 0.0f;
        params.pos.w = MODE1_GBA_WIDTH * 1.5f;
        params.pos.h = MODE1_GBA_HEIGHT * 1.5f;
        C3D_TexSetFilter(texture, GPU_LINEAR, GPU_LINEAR);
    }
    C2D_Prepare();
    C2D_TargetClear(sTop, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(sTop);
    C2D_DrawImage(image, &params, NULL);
    C2D_Flush();
}

void Video3dsRenderFrame(void)
{
    PpuGpu3DSFrameView view;
    bool ok, ahead;

    if (!sReady)
        return;
    FillView(&view);
    sStats.frames++;
    // The frame is built while the GPU may still draw the previous one when the renderer can
    // (build ahead); otherwise the GPU frame is claimed first (docs of port_ppu_gpu_3ds.h).
    ahead = PortPpuGpu3DS_BuildsAhead();
    ok = ahead || PlatformGpu3DS_BeginCustomTop();
    ok = ok && PortPpuGpu3DS_Preflight(&view);
    if (ahead)
        ok = PlatformGpu3DS_BeginCustomTop() && ok;
    ok = ok && PortPpuGpu3DS_Commit(&view);
    if (!sFrameActive && !PlatformGpu3DS_BeginCustomTop()) {
        sStats.dropped++;
        return;
    }
    if (ok && PortPpuGpu3DS_DrawPrepared()) {
        DrawTop((C3D_Tex *)PortPpuGpu3DS_OutputTexture());
        sStats.drawn++;
    } else {
        // Nothing the GPU can show for this frame: the screen keeps the last picture (no
        // software fallback, by design). The bottom screen counts these.
        sStats.failed++;
    }
    C3D_FrameEnd(0);
    sFrameActive = false;
}

void Video3dsGetStats(struct Video3dsStats *out)
{
    PortPpuGpu3DSStats gpu;

    *out = sStats;
    PortPpuGpu3DS_GetStats(&gpu);
    out->gpuFallbacks = (unsigned long)gpu.fallbackFrames;
    out->buildUnsupported = (unsigned long)gpu.buildFailures[PPU_GPU3DS_BUILD_UNSUPPORTED];
}

void Video3dsExit(void)
{
    if (!sReady)
        return;
    PortPpuGpu3DS_Shutdown();
    C2D_Fini();
    C3D_Fini();
    sReady = false;
}
