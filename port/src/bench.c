// The frame rate bench's walk through the rooms (port/bench.h).

#include "port/bench.h"

#include "game_screen_helpers.h"
#include "demo_input.h"
#include "global_data.h"
#include "main.h"
#include "score.h"
#include "wario.h"

#include "port/save_state.h"

#define STAGE_NONE 50         // sUnk_86391C4's entry for a stage that does not exist
#define STAGE_ENTRY 12        // bytes of a stage in sStageRoomCounts
#define MAX_ROOMS 512

#define ENTER_LIMIT 900       // steps for a room to load and fade in before it is given up
#define SETTLE_STEPS 45
#define ESCAPE_SETTLE_STEPS 90  // the ripple and the first tint
#define STAND_STEPS 90
#define SWEEP_STEPS 210
#define SWEEP_X 16            // quarter pixels a step: 4 pixels, a fast run
#define SWEEP_Y 7
#define SWEEP_BORDER 3        // blocks kept from the map's edges, which hold markers

extern const u32 sUnk_86391C4[][6];

struct Entry {
    u8 passage, stage, stageId, room, door;
};

static struct Entry sRooms[MAX_ROOMS];
static unsigned int sCount, sIndex;
static enum PortBenchPhase sPhase;
static unsigned int sTimer;
static int sEscape;
static int sCut;  // the room before the current one was cut short
static int sFrozen;  // the room again, Wario held where he enters
static int sX, sY, sDx, sDy;
static struct PortBenchRoom sCurrent;

static void AddStage(int passage, int stage, int stageId)
{
    const struct RoomStartData *starts = GP(sRoomStartDataTables[sStageRoomCounts[stageId * STAGE_ENTRY]]);
    unsigned int first = sCount, door, i;

    for (door = 0; starts[door].type != 0 && door < 255; door++) {
        for (i = first; i < sCount && sRooms[i].room != starts[door].room; i++)
            ;
        if (i < sCount)
            continue;
        if (sCount == MAX_ROOMS)
            return;
        sRooms[sCount].passage = (u8)passage;
        sRooms[sCount].stage = (u8)stage;
        sRooms[sCount].stageId = (u8)stageId;
        sRooms[sCount].room = starts[door].room;
        sRooms[sCount].door = (u8)door;
        sCount++;
    }
}

static void Enter(void)
{
    const struct Entry *entry = &sRooms[sIndex];
    int i;

    sCurrent.passage = entry->passage;
    sCurrent.stage = entry->stage;
    sCurrent.room = entry->room;
    sCurrent.door = entry->door;
    sCurrent.width = sCurrent.height = 0;
    sPhase = PORT_BENCH_ENTER;
    sTimer = 0;
    gUnk_3000025 = entry->door;
    gPauseFlag = 0;
    gUnk_3000C37 = 0;
    gMainGameMode = GM_GAME_SCREEN;
    gSubGameMode = 0;
    if (entry->door != 0) {
        // Through a door of the stage being played, as in the game, with Wario as he starts.
        gWarioData = sStartingWarioData;
        return;
    }

    // The stage's entrance: a new stage, from scratch.
    gCurrentPassage = entry->passage;
    gCurrentStageNumber = entry->stage;
    gCurrentStageID = (s8)entry->stageId;
    gStageRoomTableIndex = sStageRoomCounts[entry->stageId * STAGE_ENTRY];
    gDifficulty = 0;
    gHasTemporarySave = 0;
    gUnk_3000020 = 0;
    gDemoState = 0;
    gTimerState = 0;
    gSwitchPressed = 0;
    gStageEntryPauseMenuDisabled = 0;
    for (i = 0; i < SWITCH_COUNT; i++)
        gSwitchStates[i] = 0;
    gStageTimerDigits[0] = 0;
    gStageTimerDigits[1] = 0;
    gStageTimerDigits[2] = 5;
}

static void Next(int cut)
{
    sCut = cut;
    sFrozen = 0;
    if (++sIndex < sCount)
        Enter();
    else
        sPhase = PORT_BENCH_IDLE;
}

static void PressSwitch(void)
{
    // What the frog switch does (src/sprite_ai/switch.c), without its pause.
    gSwitchPressed = 1;
    gEscapeHBlankEffectState = 3;
    gSwitchStates[SWITCH_ESCAPE] = SWITCH_STATE_SWITCHING_ON;
    gTimerState = 1;
    gStageFrameCounter = 0;
    gStageTimerDigitsState = 3;
    gStageTimerColonState = 2;
}

static int Bounce(int *position, int *velocity, int blocks)
{
    int low = SWEEP_BORDER * 64, high = (blocks - SWEEP_BORDER) * 64;

    if (high <= low)
        return *position;
    *position += *velocity;
    if (*position <= low || *position >= high) {
        *position = *position <= low ? low : high;
        *velocity = -*velocity;
    }
    return *position;
}

unsigned int PortBenchStart(int stageId, int escape)
{
    int passage, stage;

    sCount = sIndex = 0;
    sFrozen = 0;
    sPhase = PORT_BENCH_IDLE;
    sEscape = escape;
    for (passage = PASSAGE_ENTRY; passage <= PASSAGE_GOLDEN; passage++) {
        for (stage = 0; stage <= STAGE_BOSS; stage++) {
            int id = (int)sUnk_86391C4[passage][stage];
            if (id == STAGE_NONE || sStageRoomCounts[id * STAGE_ENTRY + 1] == 0 || (stageId >= 0 && id != stageId))
                continue;
            if (escape && stage == STAGE_BOSS)
                continue;  // no switch there
            AddStage(passage, stage, id);
        }
    }
    if (sCount > 0)
        Enter();
    return sCount;
}

void PortBenchStop(void)
{
    sPhase = PORT_BENCH_IDLE;
}

enum PortBenchPhase PortBenchStep(void)
{
    // Only between two steps of the game: a room's load takes several frames.
    if (sPhase == PORT_BENCH_IDLE || !PortStateCanSave())
        return sPhase;

    gHeartMeter.current = 8;
    gStageTimerDigits[2] = 5;
    sTimer++;

    if (sPhase == PORT_BENCH_ENTER) {
        if (gMainGameMode == GM_GAME_SCREEN && gSubGameMode == 2) {
            gWarioPauseTimer = 0;
            gDisableWario = 0;
            sCurrent.width = gBackgroundInfo.bg1Width;
            sCurrent.height = gBackgroundInfo.bg1Height;
            if (sEscape && !gSwitchPressed)
                PressSwitch();
            sPhase = PORT_BENCH_SETTLE;
            sTimer = 0;
        } else if (sTimer > ENTER_LIMIT) {
            Next(1);
        }
        return sPhase;
    }

    // Sub-mode 5 is the paging camera on its way to a page, part of the play.
    if (gMainGameMode != GM_GAME_SCREEN || (gSubGameMode != 2 && gSubGameMode != 5)) {
        if (sFrozen) {
            Next(1);
        } else {
            // Something took Wario out (a slide or a current into a door): once more with him held.
            sFrozen = 1;
            Enter();
        }
        return sPhase;
    }

    if (sFrozen)
        gWarioPauseTimer = 2;
    switch (sPhase) {
        case PORT_BENCH_SETTLE:
            if (sTimer > (unsigned int)(sEscape ? ESCAPE_SETTLE_STEPS : SETTLE_STEPS)) {
                sPhase = PORT_BENCH_STAND;
                sTimer = 0;
            }
            break;

        case PORT_BENCH_STAND:
            if (sTimer > STAND_STEPS) {
                sPhase = PORT_BENCH_SWEEP;
                sTimer = 0;
                sX = gWarioData.xPosition;
                sY = gWarioData.yPosition;
                sDx = SWEEP_X;
                sDy = -SWEEP_Y;
            }
            break;

        case PORT_BENCH_SWEEP:
            if (sTimer > SWEEP_STEPS) {
                Next(0);
                break;
            }
            // A boss's arena is one screen of a larger, empty map: there the fight goes on instead.
            if (sCurrent.stage == STAGE_BOSS && sCurrent.room != 0)
                break;
            // His own controls and collisions wait, or the walls would push him back.
            gWarioPauseTimer = 2;
            gWarioData.xPosition = (u16)Bounce(&sX, &sDx, gBackgroundInfo.bg1Width);
            gWarioData.yPosition = (u16)Bounce(&sY, &sDy, gBackgroundInfo.bg1Height);
            break;

        default:
            break;
    }
    return sPhase;
}

const struct PortBenchRoom *PortBenchCurrent(unsigned int *index, unsigned int *count)
{
    if (index)
        *index = sIndex;
    if (count)
        *count = sCount;
    return &sCurrent;
}

int PortBenchCutShort(void)
{
    return sCut;
}
