// The game's state for the bottom screen (bottom_game_3ds.h), read with the game's own headers.

#include "bottom_game_3ds.h"

#include "global_data.h"
#include "main.h"
#include "score.h"
#include "wario.h"

#include <stdio.h>
#include <string.h>  // after the game's headers: theirs redefines NULL

static uint8_t Bits(const struct ItemCollection *c)
{
    return (uint8_t)((c->jewelPieceNW ? BG_NW : 0) | (c->jewelPieceNE ? BG_NE : 0) | (c->jewelPieceSW ? BG_SW : 0)
                     | (c->jewelPieceSE ? BG_SE : 0) | (c->cd ? BG_CD : 0) | (c->keyzer ? BG_KEYZER : 0));
}

int BottomGamePlaying(void)
{
    return gMainGameMode == GM_GAME_SCREEN && gCurrentPassage < PASSAGE_SOUND_ROOM
           && gCurrentStageNumber <= STAGE_BOSS;
}

void BottomGameRead(struct BottomGame *out)
{
    unsigned p, i;

    memset(out, 0, sizeof(*out));
    out->mainMode = gMainGameMode;
    out->subMode = gSubGameMode;
    out->inLevel = (gMainGameMode == GM_GAME_SCREEN || gMainGameMode == GM_PAUSE)
                   && gCurrentPassage < PASSAGE_SOUND_ROOM && gCurrentStageNumber <= STAGE_BOSS;
    out->paused = gMainGameMode == GM_PAUSE;
    out->passage = gCurrentPassage < PASSAGE_SOUND_ROOM ? gCurrentPassage : 0;
    out->stage = gCurrentStageNumber <= STAGE_BOSS ? gCurrentStageNumber : 0;
    out->room = gCurrentRoom;
    out->pieces = (uint8_t)((gCollectedNWJewelPiece ? BG_NW : 0) | (gCollectedNEJewelPiece ? BG_NE : 0)
                            | (gCollectedSWJewelPiece ? BG_SW : 0) | (gCollectedSEJewelPiece ? BG_SE : 0));
    out->cd = gCollectedCD != 0;
    out->keyzer = gCollectedKeyzer != 0;
    out->hearts = gHeartMeter.current <= MAX_HEARTS ? gHeartMeter.current : MAX_HEARTS;
    out->gauge = gHeartGauge.current <= 8 ? gHeartGauge.current : 8;
    out->timer = gTimerState == 1 ? 1 : (gTimerState == 2 || gTimerState == 3) ? 2 : 0;
    // The digits count down: [0] seconds, [1] tens of seconds, [2] minutes.
    out->timerMin = (uint8_t)gStageTimerDigits[2];
    out->timerSec = (uint8_t)(gStageTimerDigits[1] * 10 + gStageTimerDigits[0]);
    out->difficulty = gDifficulty;
    out->coins = gStageScore;
    out->totalScore = gTotalScore;
    for (p = 0; p < BOTTOM_GAME_PASSAGES; p++)
        for (i = 0; i < BOTTOM_GAME_STAGES; i++)
            out->collection[p][i] = Bits(&gCurrentCollection[p][i]);
}

int BottomGameDescribe(char *out, unsigned cap)
{
    const struct RoomHeader *h = &gCurrentRoomHeader;

    return snprintf(out, cap,
                    "mode %d/%d passage %u stage %u id %d table %u room %u\n"
                    "room tileset %u bg %08lX %08lX %08lX %08lX\n",
                    gMainGameMode, gSubGameMode, gCurrentPassage, gCurrentStageNumber, gCurrentStageID,
                    gStageRoomTableIndex, gCurrentRoom, h->tileset, (unsigned long)h->pBg0Data.a,
                    (unsigned long)h->pBg1Data.a, (unsigned long)h->pBg2Data.a,
                    (unsigned long)h->pBg3Data.a);
}
