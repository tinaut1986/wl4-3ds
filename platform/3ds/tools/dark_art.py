#!/usr/bin/env python3
"""dark_art.py: the car in the dark (the intro) past the bars above and below it, as a C source (PLAN D31).

usage: dark_art.py <out.c>

The game's picture stops at the bars and at its column 240: the light on the floor is cut 8 pixels down and the tail light
24 pixels up. Both go on here by rule, in the palette entries the game draws them with; nothing is read from
the ROM. The floor's light lies between two soft edges that get closer to the right and ends where they
meet; the tail light is closed with a round top.
The car's other rear wheel is a black tyre
in the strip of light under the car.
"""

import math
import sys

# The floor's light, dark to bright, in BG palette 2. The game lights it in four steps, each with a brightest
# colour of its own where the bar cuts it.
RAMPS = [[7, 2], [7, 2, 5], [7, 2, 14, 1], [7, 2, 1, 4, 3, 12, 11, 10, 9, 8, 6]]
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
FLOOR_TOP, FLOOR_ROWS, FLOOR_COLS = 144, 2, 32
TAIL_LEFT, TAIL_TOP, TAIL_ROWS, TAIL_COLS, TAIL_HEIGHT = 200, 0, 2, 2, 12
RED, EDGE = 13, 15
WHEEL_LEFT, WHEEL_TOP, WHEEL_ROWS, WHEEL_COLS = 256, 120, 2, 8
BLACK, DIM = 14, 2


def floor(x, y, ramp=RAMPS[-1]):
    below = 10 - 1.75 * (y - 140 - max(x, 0) / 18)   # the far edge: 1 down every 18 right
    shadow = (119 + 8 * (y - 143) - x) / 1.8         # the car's shadow: 1 down every 8 right
    level = min(below, shadow) + (BAYER[y & 3][x & 3] - 7.5) / 16
    return ramp[max(0, min(len(ramp) - 1, int(math.floor(level + 0.5))))]


def tail(x, y):
    up = (16 - y) / TAIL_HEIGHT
    if up >= 1:
        return 0
    half = 4.5 * math.sqrt(1 - up ** 2.6)            # half the red's width, 8 pixels where the game's ends
    off = abs(x - 210.9 - up * 0.8)
    return RED if off < half - 0.4 else EDGE if off < half + 0.9 else 0


def wheel(x, y):
    off, down = abs(x - 286.5), y - 123              # a tyre 42 wide with round corners, down to the ground
    half = 21 if down <= 0 else 21 - 9 * (1 - math.sqrt(max(0, 1 - (down / 13) ** 2)))
    if off <= half:
        return DIM if y >= 127 and off > half - 1 else BLACK
    return 0 if 127 <= y <= 133 else BLACK


def tiles(pixel, x0, y0, cols, rows):
    return [[sum(pixel(x0 + c * 8 + x, y0 + r * 8 + y) << (x * 4) for x in range(8)) for y in range(8)]
            for r in range(rows) for c in range(cols)]


def main():
    out = open(sys.argv[1], 'w', newline='\n')
    out.write('// Made by tools/dark_art.py: see there. Do not edit.\n\n#include "dark_art.h"\n')
    for name, size, data in (
            ('gDarkFloorTiles', 'DARK_FLOOR_STEPS * DARK_FLOOR_TILES',
             sum((tiles(lambda x, y: floor(x, y, ramp), -8, FLOOR_TOP, FLOOR_COLS, FLOOR_ROWS) for ramp in RAMPS), [])),
            ('gDarkTailTiles', 'DARK_TAIL_ROWS * DARK_TAIL_COLS', tiles(tail, TAIL_LEFT, TAIL_TOP, TAIL_COLS, TAIL_ROWS)),
            ('gDarkWheelTiles', 'DARK_WHEEL_ROWS * DARK_WHEEL_COLS', tiles(wheel, WHEEL_LEFT, WHEEL_TOP, WHEEL_COLS, WHEEL_ROWS))):
        out.write('\nconst uint32_t %s[%s][8] = {\n' % (name, size))
        for t in data:
            out.write('    { ' + ', '.join('0x%08X' % v for v in t) + ' },\n')
        out.write('};\n')


if __name__ == '__main__':
    main()
