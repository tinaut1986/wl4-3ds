#include "port/view.h"

#include <stdint.h>
#include <string.h>

#include "main.h"
#include "background_registers.h"
#include "camera.h"
#include "global_data.h"
#include "oam.h"
#include "port/save_state.h"
#include "port/frame.h"
#include "wario.h"

// See port/include/port/view.h. Built with the game's headers (wl4_game_native), as it reads
// the game's mode to know which scenes Full View applies to.

#define OAM_SLOTS 128

struct OamY {
    int16_t y;     // the full Y
    uint8_t y8;    // its 8 bits, as written to OAM
    uint8_t valid;
};

static int sFullView;
// The Y noted for each slot of gOamBuffer this frame, and those of the buffer last copied to
// OAM.
static struct OamY sNoted[OAM_SLOTS];
static struct OamY sCommitted[OAM_SLOTS];
// The part of the view the room covers, in view pixels (0 wide: all of it), and where it is
// drawn in the view: a room narrower or shorter than the view is centred, black around it.
static int sContentWidth, sContentHeight, sContentX, sContentY;
// Edge fill (owner's test, 2026-12-09): a room smaller than the view is drawn across the whole
// view instead of centred in black. The game still draws it as before, with its camera inside
// the room; the background scroll and the world's sprites are moved by the room's place in the
// view when they are shown (PortViewShiftScroll, PortViewShiftWorldOam), the HUD goes to the
// view's edges, and the map past the room is continued from the room's own tiles
// (port/src/wide_room.c).
volatile int gPortViewFillEdges = 1;
static int sFilling;
// The OAM slots the HUD took this frame (PortViewPlaceHud): the world's sprites come after.
static unsigned int sHudSlots;

// The frame PortViewMarkCentredScene was last called in (+1, 0 never), and the scene.
static unsigned int sCentredFrame;
static int sCentredScene;
static int sAiArt;

void PortViewMarkCentredScene(int scene)
{
    sCentredFrame = PortFrameCount() + 1u;
    sCentredScene = scene;
}

int PortViewCentredScene(void)
{
    // Marked this frame or the one before (the mark comes from the game's update, before or after
    // the lines of the frame are drawn).
    if (gMainGameMode == GM_GAME_SCREEN || sCentredFrame == 0 || PortFrameCount() + 1u - sCentredFrame > 1u)
        return 0;
    return sCentredScene;
}

int PortViewCentredWide(void)
{
    const int scene = sFullView ? PortViewCentredScene() : 0;

    return scene >= PORT_CENTRED_BEAMS && !sAiArt ? 0 : scene;
}

void PortViewSetAiArt(int on)
{
    sAiArt = on != 0;
}

#define RIDE_MAP(screen) ((u16 *)GBA_HW(0x06000000 + (screen) * 0x800))

void PortIntroRideMaps(void)
{
    // BG3, the sky: its first row is plain, and goes on up (rows 27-31, above row 0).
    // BG1, the ground: its rows 18 and 19 repeat below the 20 the GBA shows, moved sideways so
    // the marks do not line up.
    u16 *sky = RIDE_MAP(0x16), *ground = RIDE_MAP(0x12);
    unsigned int row, column;

    for (row = 27; row < 32; row++)
        for (column = 0; column < 32; column++) {
            sky[row * 32 + column] = sky[column];
            sky[0x400 + row * 32 + column] = sky[0x400 + column];
        }
    for (row = 20; row < 26; row++)
        for (column = 0; column < 32; column++)
            ground[row * 32 + column] = ground[(row & 1 ? 19 : 18) * 32 + ((column + row * 11) & 31)];
}

int PortIntroRideWide(void)
{
    return PortViewCentredWide() == PORT_CENTRED_RIDE;
}

int PortIntroRideOamHidden(int x)
{
    return PortIntroRideWide() && (x >= 320 || x <= -144);
}

void PortViewSetFullView(int on)
{
    sFullView = on != 0;
}

int PortViewFullViewOption(void)
{
    return sFullView;
}

// Whether the current scene is drawn at 400x240.
static int SceneIsWide(void)
{
    return sFullView && gMainGameMode == GM_GAME_SCREEN;
}

int PortViewWidth(void)
{
    return SceneIsWide() ? PORT_VIEW_FULL_WIDTH : PORT_VIEW_GBA_WIDTH;
}

int PortViewHeight(void)
{
    return SceneIsWide() ? PORT_VIEW_FULL_HEIGHT : PORT_VIEW_GBA_HEIGHT;
}

int PortViewWindowX(int x)
{
    const int width = PortViewWidth();

    if (x < 0)
        x = 0;
    if (x > width)
        x = width;
    return x * PORT_VIEW_GBA_WIDTH / width;
}

int PortViewWindowY(int y)
{
    const int height = PortViewHeight();

    if (y < 0)
        y = 0;
    if (y > height)
        y = height;
    return y * PORT_VIEW_GBA_HEIGHT / height;
}

int PortViewCanvasWidth(void)
{
    return sFullView ? PORT_VIEW_FULL_WIDTH : PORT_VIEW_GBA_WIDTH;
}

int PortViewCanvasHeight(void)
{
    return sFullView ? PORT_VIEW_FULL_HEIGHT : PORT_VIEW_GBA_HEIGHT;
}

int PortViewCanvasX(void)
{
    return (PortViewCanvasWidth() - PortViewWidth()) / 2;
}

int PortViewCanvasY(void)
{
    return (PortViewCanvasHeight() - PortViewHeight()) / 2;
}

void PortViewNoteOamY(unsigned int slot, int y)
{
    if (slot < OAM_SLOTS) {
        sNoted[slot].y = (int16_t)y;
        sNoted[slot].y8 = (uint8_t)y;
        sNoted[slot].valid = 1;
    }
}

void PortViewCommitOamY(void)
{
    memcpy(sCommitted, sNoted, sizeof(sCommitted));
    memset(sNoted, 0, sizeof(sNoted));
}

int PortViewOamY(unsigned int slot, unsigned int y8, int height)
{
    (void)height;
    // A noted Y stands only while the 8 bits in OAM are still the ones noted.
    if (slot < OAM_SLOTS && sCommitted[slot].valid && sCommitted[slot].y8 == (uint8_t)y8)
        return sCommitted[slot].y;
    // Otherwise a Y past the bottom of the view is above the top, as on the GBA.
    return (int)y8 >= PortViewHeight() ? (int)y8 - 256 : (int)y8;
}

// The part of the room the camera may show on one axis, in quarter pixels: from `low` to
// `high`. The GBA's camera keeps out of a margin at each edge of the room (gRoomCameraBounds),
// where rooms keep marker tiles that are not meant to be seen. Returns the camera position for
// a view `view` pixels long: inside that part, or at its start when the part is not longer than
// the view (the renderer then centres it).
static int ClampAxis(int position, int low, int high, int view)
{
    if (high - low <= view * 4 || position < low)
        return low;
    if (position > high - view * 4)
        return high - view * 4;
    return position;
}

// The part of the room the camera may show, as above. Left and top margins are minimum
// positions; right and bottom ones are distances from the room's far edge (src/camera.c,
// UpdateStandardCamera). A boss's room (gUnk_300001B 2 or 3, UpdateBossRoomState) is an arena
// of one GBA screen in a larger map with nothing around it; the game's camera control area
// keeps the camera on the arena, so that area is the part shown.
static int InBossArena(void)
{
    const struct CameraControlArea *area = &gCameraControlAreas[0];

    return gUnk_300001B >= 2 && gCurrentRoomHeader.cameraControl == 3 && area->mode != 0 &&
           area->maxX > area->minX && area->maxY > area->minY;
}

static void ShownRoom(int *left, int *right, int *top, int *bottom)
{
    const struct CameraControlArea *area = &gCameraControlAreas[0];

    if (InBossArena()) {
        *left = area->minX;
        *right = area->maxX;
        *top = area->minY;
        *bottom = area->maxY;
        return;
    }
    *left = gRoomCameraBounds[1];
    *right = gBackgroundInfo.bg1Width * 64 - gRoomCameraBounds[0];
    *top = gRoomCameraBounds[2];
    *bottom = gBackgroundInfo.bg1Height * 64 - gRoomCameraBounds[3];
}

// Called by the game's camera (src/camera.c) once it has moved: keeps a wide view inside the
// part of the room the GBA's camera may show. The GBA's camera keeps its 240x160 inside; a
// 400x240 one could look past it, at marker tiles or where VRAM holds nothing of the room. A
// part smaller than the view is shown whole, centred by the renderer, so the game never sees a
// camera outside the room.
void PortClampWideCamera(void)
{
    int left, right, top, bottom, viewWidth, viewHeight;

    sContentWidth = sContentHeight = sContentX = sContentY = 0;
    sFilling = 0;
    if (!SceneIsWide())
        return;
    ShownRoom(&left, &right, &top, &bottom);
    if (right <= left || bottom <= top)
        return;
    viewWidth = PortViewWidth();
    viewHeight = PortViewHeight();
    if (right - left <= viewWidth * 4) {
        sContentWidth = (right - left) / 4;
        sContentX = (viewWidth - sContentWidth) / 2;
    }
    if (bottom - top <= viewHeight * 4) {
        sContentHeight = (bottom - top) / 4;
        sContentY = (viewHeight - sContentHeight) / 2;
    }
    gBg1XPosition = (u16)ClampAxis((int16_t)gBg1XPosition, left, right, viewWidth);
    gBg1YPosition = (u16)ClampAxis((int16_t)gBg1YPosition, top, bottom, viewHeight);
    // An arena is left with black around it: the map there holds marker tiles, and its walls are
    // statues and curtains, which do not repeat.
    sFilling = gPortViewFillEdges && !InBossArena() && (sContentX > 0 || sContentY > 0);
}

void PortViewGbaScreenOffset(int *x, int *y)
{
    int left, right, top, bottom, dx, dy;

    *x = *y = 0;
    if (!SceneIsWide())
        return;
    ShownRoom(&left, &right, &top, &bottom);
    PortViewFillOffset(&dx, &dy);
    // The GBA's camera (src/camera.c, UpdateStandardCamera): Wario 120 pixels from its left
    // and 112 from its top, kept inside the part shown.
    *x = (ClampAxis((int)gWarioData.xPosition - 480, left, right, PORT_VIEW_GBA_WIDTH) -
          (int)gBg1XPosition) / 4 + dx;
    *y = (ClampAxis((int)gWarioData.yPosition - 448, top, bottom, PORT_VIEW_GBA_HEIGHT) -
          (int)gBg1YPosition) / 4 + dy;
}

static struct PortViewZoom sZoom;
static unsigned int sZoomFrame;  // PortFrameCount() + 1 when set; 0 never

void PortViewSetLayerZoom(const struct PortViewZoom *zoom)
{
    sZoom = *zoom;
    sZoomFrame = PortFrameCount() + 1u;
}

int PortViewLayerZoom(struct PortViewZoom *zoom)
{
    if (sZoomFrame == 0 || PortFrameCount() + 1u - sZoomFrame > 2u || !SceneIsWide())
        return 0;
    *zoom = sZoom;
    return 1;
}

void PortViewFillOffset(int *dx, int *dy)
{
    int on = SceneIsWide() && sFilling;

    *dx = on ? sContentX : 0;
    *dy = on ? sContentY : 0;
}

void PortViewShiftScroll(void)
{
    int dx, dy;

    PortViewFillOffset(&dx, &dy);
    if (dx == 0 && dy == 0)
        return;
    REG_BG0HOFS = (u16)(gBackgroundScroll.bg0Horizontal - dx);
    REG_BG0VOFS = (u16)(gBackgroundScroll.bg0Vertical - dy);
    REG_BG1HOFS = (u16)(gBackgroundScroll.bg1Horizontal - dx);
    REG_BG1VOFS = (u16)(gBackgroundScroll.bg1Vertical - dy);
    REG_BG2HOFS = (u16)(gBackgroundScroll.bg2Horizontal - dx);
    REG_BG2VOFS = (u16)(gBackgroundScroll.bg2Vertical - dy);
    REG_BG3HOFS = (u16)(gBackgroundScroll.bg3Horizontal - dx);
    REG_BG3VOFS = (u16)(gBackgroundScroll.bg3Vertical - dy);
}

void PortViewShiftWorldOam(void)
{
    int dx, dy;
    unsigned int slot;

    PortViewFillOffset(&dx, &dy);
    if (dx == 0 && dy == 0)
        return;
    for (slot = sHudSlots; slot < gOamSlotsUsed && slot < OAM_SLOTS; slot++) {
        OamData *oam = &gOamBuffer[slot];
        int x = oam->split.x, y = oam->split.y;

        if (oam->all.attr0 & 0x0200 && !(oam->all.attr0 & 0x0100))
            continue;  // hidden
        if (x >= 256)
            x -= 512;
        // The Y the game noted, or the 8 bits read as in the room's picture.
        if (sNoted[slot].valid && sNoted[slot].y8 == (uint8_t)y)
            y = sNoted[slot].y;
        else if (y >= (sContentHeight ? sContentHeight : PortViewHeight()))
            y -= 256;
        oam->split.x = (unsigned int)(x + dx) & 0x1FF;
        oam->split.y = (unsigned int)(y + dy) & 0xFF;
        PortViewNoteOamY(slot, y + dy);
    }
}

int PortWideSpecialCameraY(int y)
{
    int left, right, top, bottom, viewHeight = PortViewHeight();

    if (!SceneIsWide())
        return y;
    ShownRoom(&left, &right, &top, &bottom);
    if (bottom <= top)
        return y;
    // The same clamp as PortClampWideCamera, so that the camera reaches the Y the game waits for.
    return ClampAxis(y - (viewHeight - PORT_VIEW_GBA_HEIGHT) * 2, top, bottom, viewHeight);
}

void PortViewContent(int *x, int *y, int *width, int *height)
{
    int wide = SceneIsWide();

    if (sFilling)
        wide = 0;  // drawn across the whole view
    *x = wide ? sContentX : 0;
    *y = wide ? sContentY : 0;
    *width = wide && sContentWidth ? sContentWidth : PortViewWidth();
    *height = wide && sContentHeight ? sContentHeight : PortViewHeight();
}

// The gameplay HUD is drawn for the GBA's 240x160 (src/hud.c): the hearts in the top-left
// corner, the coin counter and other readouts in the top-right one. In a Full View each entry
// keeps its distance to the nearer edge of the view: those in the right half move right by the
// extra width, those in the bottom half down by the extra height. In a room smaller than the
// view, the edges are those of the room's picture.
void PortViewPlaceHud(void)
{
    int x0, y0, width, height, extraWidth, extraHeight;
    unsigned int slot;

    sHudSlots = gOamSlotsUsed;
    if (!SceneIsWide())
        return;
    // The edges of the room's picture: a room smaller than the view is drawn whole, centred,
    // and the sprites are placed in it (PortViewContent).
    PortViewContent(&x0, &y0, &width, &height);
    extraWidth = width - PORT_VIEW_GBA_WIDTH;
    extraHeight = height - PORT_VIEW_GBA_HEIGHT;
    for (slot = 0; slot < gOamSlotsUsed && slot < OAM_SLOTS; slot++) {
        OamData *oam = &gOamBuffer[slot];
        int x = oam->split.x, y = oam->split.y;

        if (oam->all.attr0 & 0x0200 && !(oam->all.attr0 & 0x0100))
            continue;  // hidden
        if (x >= 256)
            x -= 512;
        if (y >= PORT_VIEW_GBA_HEIGHT)
            y -= 256;
        if (x >= PORT_VIEW_GBA_WIDTH / 2)
            oam->split.x = (unsigned int)(x + extraWidth) & 0x1FF;
        if (y >= PORT_VIEW_GBA_HEIGHT / 2)
            y += extraHeight;
        oam->split.y = (unsigned int)y & 0xFF;
        PortViewNoteOamY(slot, y);
    }
}

static void OamYSync(struct PortStateIo *io, struct OamY *slots)
{
    unsigned int i;

    for (i = 0; i < OAM_SLOTS; i++) {
        PortStateS16(io, &slots[i].y);
        PortStateU8(io, &slots[i].y8);
        PortStateU8(io, &slots[i].valid);
    }
}

void PortViewStateSync(struct PortStateIo *io)
{
    OamYSync(io, sNoted);
    OamYSync(io, sCommitted);
    PortStateInt(io, &sContentWidth);
    PortStateInt(io, &sContentHeight);
    PortStateInt(io, &sContentX);
    PortStateInt(io, &sContentY);
    PortStateInt(io, &sFilling);
}
