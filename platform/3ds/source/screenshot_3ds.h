#pragma once
/* The two screens as shown, as 24-bit BMP files (SITE SHOT, debug_link_3ds.h): the top 400x240,
 * the bottom 320x240. Main thread, between frames. */
#include <stdbool.h>

bool Screenshot3dsSave(const char *topPath, const char *bottomPath);
#include <stdint.h>

/* The top screen as shown, shrunk to width x height (a divisor of 400x240) in RGB565, row by row
 * from the top: a save state's picture (states_3ds.h). */
bool Screenshot3dsTopThumb(uint16_t *out, int width, int height);
