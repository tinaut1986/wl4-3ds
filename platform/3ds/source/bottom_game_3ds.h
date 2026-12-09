#ifndef WL4_3DS_BOTTOM_GAME_3DS_H
#define WL4_3DS_BOTTOM_GAME_3DS_H

#include <stdint.h>

// What the bottom screen reads from the game (bottom_game_3ds.c). A separate file because the
// game's headers and libctru's define u32 and friends differently.

enum {
    BOTTOM_GAME_PASSAGES = 6,  // 0 Entry, 1 Emerald, 2 Ruby, 3 Topaz, 4 Sapphire, 5 Golden
    BOTTOM_GAME_STAGES = 5,    // 0-3 the levels, 4 the boss
    BOTTOM_GAME_BOSS = 4,
    BOTTOM_GAME_MAX_HEARTS = 8,
};

// Bits of a collection entry and of `pieces`.
enum { BG_NW = 1, BG_NE = 2, BG_SW = 4, BG_SE = 8, BG_CD = 16, BG_KEYZER = 32 };

struct BottomGame {
    uint8_t inLevel;  // in a level or its pause screen
    uint8_t paused;
    uint8_t passage, stage, room;
    uint8_t pieces;   // this attempt's jewel pieces (BG_NW..BG_SE)
    uint8_t cd, keyzer;
    uint8_t hearts;   // 0-8
    uint8_t gauge;    // the small hearts towards the next one, 0-8
    uint8_t timer;    // 0 none, 1 the escape timer runs, 2 time is up (coins drain)
    uint8_t timerMin, timerSec;
    uint8_t difficulty;  // 0 Normal, 1 Hard, 2 S-Hard
    int32_t coins, totalScore;
    uint8_t collection[BOTTOM_GAME_PASSAGES][BOTTOM_GAME_STAGES];
    int16_t mainMode, subMode;
};

void BottomGameRead(struct BottomGame *out);
// A level being played (not its pause screen): the scene stereo_3ds.c gives depth. Cheap, read
// every frame.
int BottomGamePlaying(void);
// For the crash report: the game mode, where Wario is (passage, stage, room table, room) and the
// current room header's data pointers. Returns the characters written.
int BottomGameDescribe(char *out, unsigned cap);

#endif  // WL4_3DS_BOTTOM_GAME_3DS_H
