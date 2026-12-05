#pragma once
/* The two screens as shown, as 24-bit BMP files (SITE SHOT, debug_link_3ds.h): the top 400x240,
 * the bottom 320x240. Main thread, between frames. */
#include <stdbool.h>

bool Screenshot3dsSave(const char *topPath, const char *bottomPath);
