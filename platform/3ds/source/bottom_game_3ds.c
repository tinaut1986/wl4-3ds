// The game's state for the bottom screen (bottom_game_3ds.h), read with the game's own headers.

#include "bottom_game_3ds.h"

#include "global_data.h"
#include "main.h"
#include "score.h"
#include "wario.h"

#include <string.h>  // after the game's headers: theirs redefines NULL

static uint8_t Bits(const struct ItemCollection *c)
{
    return (uint8_t)(c->jewelPieceNW | c->jewelPieceNE << 1 | c->jewelPieceSW << 2 | c->jewelPieceSE << 3
                     | c->cd << 4 | c->keyzer << 5);
}

void BottomGameRead(struct BottomGame *out)
{
    unsigned i;

    memset(out, 0, sizeof(*out));
    out->mainMode = gMainGameMode;
    out->subMode = gSubGameMode;
    out->inLevel = (gMainGameMode == GM_GAME_SCREEN || gMainGameMode == GM_PAUSE)
                   && gCurrentPassage < PASSAGE_SOUND_ROOM && gCurrentStageNumber <= STAGE_BOSS;
    out->passage = gCurrentPassage < PASSAGE_SOUND_ROOM ? gCurrentPassage : 0;
    out->stage = gCurrentStageNumber <= STAGE_BOSS ? gCurrentStageNumber : 0;
    out->pieces = (uint8_t)((gCollectedNWJewelPiece ? 1 : 0) | (gCollectedNEJewelPiece ? 2 : 0)
                            | (gCollectedSWJewelPiece ? 4 : 0) | (gCollectedSEJewelPiece ? 8 : 0));
    out->cd = gCollectedCD != 0;
    out->keyzer = gCollectedKeyzer != 0;
    out->hearts = gHeartMeter.current;
    out->coins = gStageScore;
    for (i = 0; i < BOTTOM_GAME_STAGES; i++)
        out->collection[i] = Bits(&gCurrentCollection[out->passage][i]);
}
