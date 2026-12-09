#ifndef DOOR_ART_H
#define DOOR_ART_H

#include <stdint.h>

// The door opening's Wario continued past his shoulders (door_art.c, PLAN D20): a 96x112 canvas of
// 4-bit indices into his palette bank, two a byte (low nibble first), row-major; the game's 64x64
// sprite sits at (DOOR_ART_SPRITE_X, DOOR_ART_SPRITE_Y) and is zeros here.
enum {
    DOOR_ART_WIDTH = 96,
    DOOR_ART_HEIGHT = 112,
    DOOR_ART_SPRITE_X = 16,
    DOOR_ART_SPRITE_Y = 0,
};

extern const uint32_t gDoorArtSpriteDigest;
extern const uint8_t gDoorArt[DOOR_ART_HEIGHT * DOOR_ART_WIDTH / 2];

#endif
