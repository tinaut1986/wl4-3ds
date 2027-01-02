#ifndef WL4_3DS_DARK_ART_H
#define WL4_3DS_DARK_ART_H

#include <stdint.h>

// The car in the dark past the game's bars (tools/dark_art.py, PLAN D31): 4-bit tiles for its BG0 and BG1.
// The floor's light under row 17, in BG palette 2: column 0 is the one of every column left of the map's
// first; one set of tiles for each step the game lights it in. The tail light above row 2, in palette 0. The wheel at the right, in palette 0 of BG1.
enum { DARK_FLOOR_ROWS = 2, DARK_FLOOR_COLS = 32, DARK_FLOOR_TOP = 18,
       DARK_FLOOR_TILES = DARK_FLOOR_ROWS * DARK_FLOOR_COLS, DARK_FLOOR_STEPS = 4,
       DARK_TAIL_ROWS = 2, DARK_TAIL_COLS = 2, DARK_TAIL_LEFT = 25, DARK_TAIL_TOP = 0,
       DARK_WHEEL_ROWS = 2, DARK_WHEEL_COLS = 8, DARK_WHEEL_LEFT = 32, DARK_WHEEL_TOP = 15 };
extern const uint32_t gDarkFloorTiles[DARK_FLOOR_STEPS * DARK_FLOOR_TILES][8];
extern const uint32_t gDarkTailTiles[DARK_TAIL_ROWS * DARK_TAIL_COLS][8];
extern const uint32_t gDarkWheelTiles[DARK_WHEEL_ROWS * DARK_WHEEL_COLS][8];

#endif  // WL4_3DS_DARK_ART_H
