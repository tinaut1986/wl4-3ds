#ifndef WL4_3DS_BOTTOM_GAME_3DS_H
#define WL4_3DS_BOTTOM_GAME_3DS_H

#include <stdint.h>

// What the bottom screen's LEVEL tab reads from the game (bottom_game_3ds.c). A separate file
// because the game's headers and libctru's define u32 and friends differently.

enum { BOTTOM_GAME_STAGES = 5, BOTTOM_GAME_BOSS = 4 };

struct BottomGame {
    uint8_t inLevel;  // in a level or its pause screen
    uint8_t passage;  // 0 Entry, 1 Emerald, 2 Ruby, 3 Topaz, 4 Sapphire, 5 Golden
    uint8_t stage;    // 0-3 the levels, 4 the boss
    uint8_t pieces;   // this attempt's jewel pieces: bit 0 NW, 1 NE, 2 SW, 3 SE
    uint8_t cd, keyzer, hearts;
    int32_t coins;
    uint8_t collection[BOTTOM_GAME_STAGES];  // the passage's stages: the same bits, 4 CD, 5 Keyzer
    int16_t mainMode, subMode;
};

void BottomGameRead(struct BottomGame *out);

#endif  // WL4_3DS_BOTTOM_GAME_3DS_H
