#ifndef INTRO_ART_H
#define INTRO_ART_H

#include <stddef.h>
#include <stdint.h>

// Two scenes of the intro continued past the GBA's screen (intro_art.c, PLAN D27): the beams of light
// and the station, 400x240 pictures whose middle 240x128 is the game's, taken from VRAM.
enum { INTRO_ART_LEFT = 80, INTRO_ART_TOP = 56, INTRO_ART_INNER_WIDTH = 240, INTRO_ART_INNER_HEIGHT = 128 };

struct IntroArt {
    uint32_t digest;          // of the game's picture it was made for
    uint8_t entries[16];      // the BG palette entry of each colour (0: transparent)
    uint8_t colours[256];     // the colour of each palette entry the game's picture uses
    const uint8_t *runs;      // the generated pixels: (length - 1) << 4 | colour
    size_t size;
};

extern const struct IntroArt gIntroArtBeams, gIntroArtStation;

#endif
