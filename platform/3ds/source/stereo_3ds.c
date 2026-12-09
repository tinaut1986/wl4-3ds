// Stereoscopic 3D on the top screen (gpu/stereo_3ds.h, docs/PLAN.md P3.5). The game stays a flat
// GBA picture; while a level is played and the 3D slider is up, the renderer draws each layer moved
// apart for the two eyes by the depth below.
//
// The depth goes by the GBA priority a layer is drawn at, not by which BG it is: WL4's rooms put
// their layers at different priorities (the main layer, Wario's, is usually BG1 at priority 0, the
// decoration behind it BG2 at 1, the far picture BG3 at 3, and BG0 is either a front layer or one
// more background), and the priority is what orders them on the screen, so a layer drawn behind
// another is never in front of it in 3D. The front priority is the screen plane; the rest go into
// the screen, further each step back. A sprite at priority p is drawn in front of the layers at p and
// behind those at p - 1, so it takes the depth of p - 1: Wario and the enemies (priority 1) stand
// on the main layer's plane. The HUD (sprites at priority 0) stands out of the screen.
//
// The vortex after a level (a centred scene, port/view.h) has its own: the spiral (BG2, the only
// affine layer) deep into the screen, the message window, the text and the sprites on its plane.

#include "stereo_3ds.h"

#include <3ds.h>

#include "bottom_game_3ds.h"
#include "os_3ds.h"
#include "port/view.h"
#include "port_ppu_gpu_3ds_model.h"

// Pixels at the full slider (positive: out of the screen), by GBA priority.
static const signed char kBgDepth[4] = { 0, -3, -6, -10 };
enum { HUD_DEPTH = 4, VORTEX_DEPTH = -10 };
enum { SCENE_NONE, SCENE_LEVEL, SCENE_VORTEX };

static bool sActive, sHasDepth, sForce;
static int sScene;
static float sSlider;

// SITE POKE: 1 makes the slider read fully up (a 2DS has none), so a 2DS draws and times both eyes.
volatile u8 gStereo3dsForce;

void Stereo3DS_SetForce(bool on) { gStereo3dsForce = on ? 1 : 0; }
bool Stereo3DS_Forced(void) { return gStereo3dsForce != 0; }

static int CurrentScene(void)
{
    if (BottomGamePlaying() != 0)
        return SCENE_LEVEL;
    return PortViewCentredScene() == PORT_CENTRED_VORTEX ? SCENE_VORTEX : SCENE_NONE;
}

void Stereo3DS_BeginFrame(void)
{
    static int lastLogged = -1;

    sForce = gStereo3dsForce != 0;
    sSlider = sForce ? 1.0f : osGet3DSliderState();
    sActive = sSlider > 0.0f;
    sScene = CurrentScene();
    sHasDepth = sActive && sScene != SCENE_NONE;
    if ((int)sActive != lastLogged) {
        Os3dsLogQuiet("stereo: slider %d%%, %s", (int)(sSlider * 100.0f), sActive ? "3D on" : "2D");
        lastLogged = sActive;
    }
}

bool Stereo3DS_Active(void) { return sActive; }
bool Stereo3DS_HasDepth(void) { return sHasDepth; }
// Minish Cap's per-sprite depths (height, support) belong to its world scene; WL4 has none.
bool Stereo3DS_WorldScene(void) { return false; }

static int DepthFor(int scene, unsigned layer, unsigned priority)
{
    if (scene == SCENE_NONE || layer > PPU_GPU3DS_OBJ || priority > 3)
        return 0;
    if (scene == SCENE_VORTEX)
        return layer == PPU_GPU3DS_BG2 ? VORTEX_DEPTH : 0;
    if (layer == PPU_GPU3DS_OBJ)
        return priority == 0 ? HUD_DEPTH : kBgDepth[priority - 1];
    return kBgDepth[priority];
}

int Stereo3DS_LayerDepth(unsigned layer, unsigned priority)
{
    return DepthFor(CurrentScene(), layer, priority);
}

// As Minish Cap's: the disparity rounded to whole pixels and split between the eyes, the odd pixel
// to the left eye, which moves right for a depth out of the screen.
static float EyeMove(float disparity, Stereo3DSEye eye)
{
    const float magnitude = disparity < 0.0f ? -disparity : disparity;
    const int total = (int)(magnitude + 0.5f);
    const int left = (total + 1) / 2;
    const int move = eye == STEREO3DS_LEFT ? left : -(total - left);
    return disparity < 0.0f ? (float)-move : (float)move;
}

float Stereo3DS_LayerShift(unsigned layer, unsigned priority, Stereo3DSEye eye)
{
    if (!sHasDepth)
        return 0.0f;
    return EyeMove((float)DepthFor(sScene, layer, priority) * sSlider, eye);
}

float Stereo3DS_SpriteShift(unsigned depthQuarters, Stereo3DSEye eye)
{
    if (!sHasDepth)
        return 0.0f;
    return EyeMove(0.25f * (float)depthQuarters * sSlider, eye);
}

bool Stereo3DS_ObjWindowFollows(unsigned *layer, unsigned *priority)
{
    (void)layer;
    (void)priority;
    return false;
}

bool Stereo3DS_LayerSeeThrough(unsigned layer, unsigned priority)
{
    (void)layer;
    (void)priority;
    return false;
}
