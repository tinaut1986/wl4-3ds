#ifndef GUARD_VIEW_H
#define GUARD_VIEW_H

// The size of the game's view. The GBA's 240x160 in the GBA build (these expand to the same
// literals the code had, so agbcc's output does not change); in the ports, the view the
// frontend asks for (port/include/port/view.h): 400x240 with Full View in the levels.
//
// The game keeps positions in quarter pixels: VIEW_WIDTH_Q and VIEW_HEIGHT_Q, and their halves,
// are the view in those units.

#ifdef PORTABLE
#include "port/view.h"
#define VIEW_WIDTH (PortViewWidth())
#define VIEW_HEIGHT (PortViewHeight())
#define VIEW_WIDTH_Q (PortViewWidth() * 4)
#define VIEW_HEIGHT_Q (PortViewHeight() * 4)
#define VIEW_HALF_WIDTH_Q (PortViewWidth() * 2)
#define VIEW_HALF_HEIGHT_Q (PortViewHeight() * 2)
// How much wider and taller the view is than the GBA's, in pixels.
#define VIEW_EXTRA_WIDTH (PortViewWidth() - 240)
#define VIEW_EXTRA_HEIGHT (PortViewHeight() - 160)
#define VIEW_NOTE_OAM_Y(slot, y) PortViewNoteOamY((slot), (y))
// The metatiles past the view's top-left one that the game spawns room sprites up to: the
// GBA's 15 across and 9 down (one row short of a view not on a metatile boundary; kept as is).
#define VIEW_SPAWN_COLUMNS (PortViewWidth() / 16)
#define VIEW_SPAWN_ROWS (PortViewHeight() == 160 ? 9 : PortViewHeight() / 16)
#else
#define VIEW_WIDTH 240
#define VIEW_HEIGHT 160
#define VIEW_WIDTH_Q 960
#define VIEW_HEIGHT_Q 640
#define VIEW_HALF_WIDTH_Q 480
#define VIEW_HALF_HEIGHT_Q 320
#define VIEW_EXTRA_WIDTH 0
#define VIEW_EXTRA_HEIGHT 0
#define VIEW_NOTE_OAM_Y(slot, y) ((void)0)
#define VIEW_SPAWN_COLUMNS 15
#define VIEW_SPAWN_ROWS 9
#endif

#endif  // GUARD_VIEW_H
