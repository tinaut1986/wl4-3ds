#ifndef GUARD_PORT_VIEW_H
#define GUARD_PORT_VIEW_H

#include <stdint.h>

// Full View: the game's view at 400x240 instead of the GBA's 240x160, one game pixel to one
// screen pixel, showing more of the room around Wario. It is an option (off by default), and
// it applies only to scenes that have the map for it (for now, the levels). Other scenes keep
// their 240x160 picture, centred in the 400x240 canvas.
//
// Two sizes:
// - the canvas: the picture the frontend shows. 400x240 while the option is on, whatever the
//   scene, so the window or the 3DS top screen does not change size between scenes.
// - the view: what the game draws. 400x240 in a scene Full View applies to, 240x160 otherwise.
//   Game code reads it through VIEW_WIDTH/VIEW_HEIGHT (include/view.h), which are the GBA's
//   constants in the GBA build.

#define PORT_VIEW_GBA_WIDTH 240
#define PORT_VIEW_GBA_HEIGHT 160
#define PORT_VIEW_FULL_WIDTH 400
#define PORT_VIEW_FULL_HEIGHT 240

#ifdef __cplusplus
extern "C" {
#endif

// The option. Takes effect at once; the frontend sets it at start and from its settings.
void PortViewSetFullView(int on);
int PortViewFullViewOption(void);

// The view the game draws, in pixels.
int PortViewWidth(void);
int PortViewHeight(void);
// Full View: the windows the game opens over a level stay in the GBA screen's coordinates, and the
// renderers scale them to the view (0-240 across its width, 0-160 down its height). A point of the
// view the game puts a window at (Wario, for the curtain of a door, PLAN D21) is turned into those
// coordinates here, kept inside the screen. Outside a Full View they are the same.
int PortViewWindowX(int x);
int PortViewWindowY(int y);
// Where the GBA's screen would be in the view, in view pixels: the camera the GBA's 240x160 one
// would take around Wario in the shown part of the room, from the view's. Pictures the game draws
// for the GBA's screen (the boss door's zoom, src/stage_end.c) go there.
void PortViewGbaScreenOffset(int *x, int *y);

// A zoom of some of the room's background layers (Full View): the boss door's zoom, which on the
// GBA swaps the room for a picture of its screen, keeps the room's own layers across the view and
// scales them as that picture would be (src/stage_end.c). A view pixel (x, y) shows the layer's
// unzoomed view pixel ((x0 + pa*x + pb*y) >> 8, (y0 + pc*x + pd*y) >> 8), at the layer scroll
// given here. Set each frame by the
// game's VBlank; PortViewLayerZoom gives it while it was set in the last two frames (the 3DS draws on another
// thread).
struct PortViewZoom {
    unsigned int mask;  // bit n: BGn
    int32_t pa, pb, pc, pd, x0, y0;
    uint16_t hofs[4], vofs[4];  // each layer's scroll, which the zoom keeps (not the registers')
};
void PortViewSetLayerZoom(const struct PortViewZoom *zoom);
int PortViewLayerZoom(struct PortViewZoom *zoom);

// The picture the frontend shows, in pixels.
int PortViewCanvasWidth(void);
int PortViewCanvasHeight(void);

// Where the view's top-left corner is in the canvas (the view is centred).
int PortViewCanvasX(void);
int PortViewCanvasY(void);

// The full Y of the OAM entries the game wrote this frame. OAM keeps 8 bits, which a 240-line
// view cannot tell apart (a sprite above the top and one at the bottom). Game code that writes
// gOamBuffer in a Full View scene notes each entry's Y (PortViewNoteOamY, with the slot) and
// the renderer reads it back (PortViewOamY). Entries not noted decode the 8 bits as the GBA
// does, past the bottom of the view meaning above the top.
void PortViewNoteOamY(unsigned int slot, int y);
// Called when the game copies its OAM buffer to OAM: the noted values become those of OAM.
void PortViewCommitOamY(void);
// The Y of OAM entry `slot` whose 8-bit Y is `y8`, in view coordinates.
int PortViewOamY(unsigned int slot, unsigned int y8, int height);

// The part of the view a room covers when it is smaller than the view: `width` x `height` view
// pixels from the view's top-left, drawn at (x, y) in the view, black around. The whole view
// at (0, 0) otherwise.
void PortViewContent(int *x, int *y, int *width, int *height);
// Called by the game's camera: keeps a Full View camera inside the room and sets the above.
void PortClampWideCamera(void);
// The paging camera of some rooms (room header byte 24 == 1) moves between pages of the room
// that fit the GBA's 160 lines. In a Full View it shows the same page centred in the taller
// view, kept inside the room as above: this turns a page's camera Y (quarter pixels) into the
// one for the view. The same Y outside a Full View.
int PortWideSpecialCameraY(int y);
// Called after the game drew its HUD in OAM: moves it to the edges of a Full View.
void PortViewPlaceHud(void);

// A scene drawn at the GBA's 240x160 whose background can be shown across the whole canvas. The
// game marks each frame of it (PortViewMarkCentredScene) with which one it is; with Full View on,
// the 3DS frontend draws it across the 400x240 canvas, the GBA's screen in the middle, 1:1. The
// game's view stays 240x160: nothing changes for the game code.
enum {
    // The vortex after a level: its rotated 256x256 map across the canvas; the text and the
    // sprites in the 240x160 centred.
    PORT_CENTRED_VORTEX = 1,
    // A level's door opening, after the passage screen: its brick wall, arch and floor continued
    // from their own tiles, its window opening and closing across the canvas.
    PORT_CENTRED_DOOR = 2,
    // The end of the intro: Wario's car through the city and the desert, and the title. Its maps
    // are 512 wide (the ground's repeats) and are continued above and below the GBA's screen when
    // the scene loads them (PortIntroRideMaps).
    PORT_CENTRED_RIDE = 3,
    // The intro's car with its headlights: whole in a layer of its own that slides in, over a
    // background that is a diagonal gradient.
    PORT_CENTRED_CAR = 4,
    // The intro's cat seen through the crack in the wall: a 256x256 picture, whose height is the
    // view's and 16 lines more.
    PORT_CENTRED_CRACK = 5,
    // The intro's car in the dark: 512 wide maps, black above and below.
    PORT_CENTRED_DARK = 6,
    // The intro's beams of light and station: nothing of them lies past the GBA's screen, so they
    // are centred scenes only with generated art (PortViewSetAiArt).
    PORT_CENTRED_BEAMS = 7,
    PORT_CENTRED_STATION = 8,
    // The intro's newspaper: 8 pixels a side past the GBA's screen, so with generated art only, as those.
    PORT_CENTRED_NEWS = 9,
};
void PortViewMarkCentredScene(int scene);
// The scene marked this frame or the last (0: none), Full View or not; and whether it is drawn so
// (Full View on).
int PortViewCentredScene(void);
int PortViewCentredWide(void);

// The ride and the title (src/cutscenes.c). PortIntroRideMaps: fills the rows of its VRAM maps the
// GBA's screen never reaches, the sky's above and the ground's below. PortIntroRideWide: whether
// it is drawn across the canvas, for the places where sprites come in and go out.
void PortIntroRideMaps(void);
// Whether the frontend has, and may show, pictures for the scenes that need generated art.
void PortViewSetAiArt(int on);
int PortIntroRideWide(void);
// The sprites of a scene drawn across the canvas lie at x -80 to 319 from the GBA's screen, more
// than OAM's 9 bits tell apart with the widest sprite on both sides: one placed past either edge
// is not drawn. Nonzero when a sprite at `x` is.
int PortIntroRideOamHidden(int x);

// Edge fill (port/src/view.c): a room smaller than the view drawn across all of it. The room's
// place in the view (0, 0 when it does not apply), the scroll registers moved by it (after the
// game wrote them), and the world's sprites moved by it (after the game drew them).
void PortViewFillOffset(int *dx, int *dy);
void PortViewShiftScroll(void);
void PortViewShiftWorldOam(void);

// The room's map layers in VRAM for a Full View (port/src/wide_room.c): PortWideStreamRoom in
// place of the game's streaming each frame, PortWideRoomDrawn once the game drew a room.
void PortWideStreamRoom(void);
void PortWideRoomDrawn(void);

#ifdef __cplusplus
}
#endif

#endif  // GUARD_PORT_VIEW_H
