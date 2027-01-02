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

// The newspaper (PLAN D29): 400x256, the game's 256x160 (its tiles 0-0x27F, in order) in the middle. The 8x8
// 4-bit tiles around it in reading order, and the game's BG palette each one uses.
enum { INTRO_NEWS_COLS = 50, INTRO_NEWS_ROWS = 32, INTRO_NEWS_LEFT = 10, INTRO_NEWS_TOP = 5,
       INTRO_NEWS_INNER_COLS = 32, INTRO_NEWS_INNER_ROWS = 20,
       INTRO_NEWS_TILES = INTRO_NEWS_COLS * INTRO_NEWS_ROWS - INTRO_NEWS_INNER_COLS * INTRO_NEWS_INNER_ROWS };
extern const uint32_t gIntroNewsDigest;
extern const uint8_t gIntroNewsBanks[INTRO_NEWS_TILES];
extern const uint32_t gIntroNewsTiles[INTRO_NEWS_TILES * 8];

#endif
