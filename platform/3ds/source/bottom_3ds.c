// The bottom screen while the game runs (bottom_3ds.h), in the look of the Metroid: Zero Mission
// and Minish Cap ports: an icon tab bar with the clock and battery, the 5x7 pixel font, dark
// panels and blue buttons (ui_kit_3ds.h).

#include "bottom_3ds.h"

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#include "audio_3ds.h"
#include "os_3ds.h"
#include "ppu_lines_3ds.h"
#include "screenshot_3ds.h"
#include "settings_3ds.h"
#include "ui_kit_3ds.h"
#include "video_3ds.h"
#include "port/frame.h"
#include "port/view.h"
#ifdef WL4_3DS_FTP
#include "ftp_server_3ds.h"
#endif

#include "bottom_game_3ds.h"

#define SCREEN_W 320
#define SCREEN_H 240
#define BAR_H 26      // the tab bar
#define TOP (BAR_H + 4)
#define LOG_LINES 6
#define LOG_WIDTH 52
#define DEBUG_LINES 10
#define DEBUG_WIDTH 56
#define PAUSE_FRAMES 3  // START held this long for one press

enum Tab { TAB_STATUS, TAB_MAP, TAB_OPTIONS, TAB_DEBUG, TAB_COUNT };

// The kit's icons: 1 status bars, 0 map grid, 3 sliders, 2 bug.
static const int kTabIcons[TAB_COUNT] = { 1, 0, 3, 2 };
#define TAB_X(i) (4.0f + (i) * 34.0f)
#define TAB_Y 3.0f
#define TAB_W 30.0f
#define TAB_H 20.0f

static const char *const kPassageNames[BOTTOM_GAME_PASSAGES] = {
    "ENTRY PASSAGE", "EMERALD PASSAGE", "RUBY PASSAGE", "TOPAZ PASSAGE", "SAPPHIRE PASSAGE", "GOLDEN PYRAMID",
};
static const char *const kPassageShort[BOTTOM_GAME_PASSAGES] = {
    "ENTRY", "EMERALD", "RUBY", "TOPAZ", "SAPPHIRE", "GOLDEN",
};
static const char *const kStageNames[BOTTOM_GAME_PASSAGES][BOTTOM_GAME_STAGES] = {
    { "HALL OF HIEROGLYPHS", NULL, NULL, NULL, "SPOILED ROTTEN" },
    { "PALM TREE PARADISE", "WILDFLOWER FIELDS", "MYSTIC LAKE", "MONSOON JUNGLE", "CRACTUS" },
    { "THE CURIOUS FACTORY", "THE TOXIC LANDFILL", "40 BELOW FRIDGE", "PINBALL ZONE", "CUCKOO CONDOR" },
    { "TOY BLOCK TOWER", "THE BIG BOARD", "DOODLE WOODS", "DOMINO ROW", "AERODENT" },
    { "CRESCENT MOON VILLAGE", "ARABIAN NIGHT", "FIERY CAVERN", "HOTEL HORROR", "CATBAT" },
    { "GOLDEN PASSAGE", NULL, NULL, NULL, "GOLDEN DIVA" },
};
// Each passage's jewel colour.
static const uint32_t kPassageRgb[BOTTOM_GAME_PASSAGES] = {
    0xC8C8D8, 0x30C060, 0xE03040, 0xF0C020, 0x3878E8, 0xF0D060,
};
static const char *const kDifficulty[3] = { "NORMAL", "HARD", "S-HARD" };

// Everything the screen shows: it is drawn again only when this changes (and while a button
// flashes, and every second for the clock and battery).
struct Shown {
    uint8_t tab, mapPassage;
    struct BottomGame game;
    uint8_t fullView, pixelPerfect;
    char debug[DEBUG_LINES][DEBUG_WIDTH];
    char notice[48];  // an FTP install in progress, shown on every tab
    char log[LOG_LINES][LOG_WIDTH];
    char toast[32];   // the answer to the last button, for a moment
};

static bool sActive;
static C3D_RenderTarget *sTarget;
static struct Shown sShown, sDrawn;
static bool sDrawnValid;
static uint32_t sDrawnFrame;
static unsigned sFps;
static unsigned long sTrapsPerFrame;
static char sLog[LOG_LINES][LOG_WIDTH];
static char sDebug[DEBUG_LINES][DEBUG_WIDTH];
static unsigned sPauseFrames;
static char sToast[32];
static uint32_t sToastFrame;
static bool sMapFollow = true;  // the MAP tab shows the passage being played until one is tapped

// --- Colours (Metroid's bottom screen) --------------------------------------------------------

#define RGBA(r, g, b) C2D_Color32((r), (g), (b), 255)
#define COL_BG RGBA(6, 8, 14)
#define COL_BAR RGBA(14, 18, 28)
#define COL_BAR_LINE RGBA(35, 50, 75)
#define COL_TAB_ON RGBA(18, 70, 130)
#define COL_TAB_ON_LINE RGBA(45, 150, 240)
#define COL_TAB RGBA(26, 30, 42)
#define COL_TAB_LINE RGBA(50, 56, 75)
#define COL_PANEL RGBA(12, 16, 26)
#define COL_PANEL_LINE RGBA(35, 50, 75)
#define COL_TITLE RGBA(100, 220, 255)
#define COL_TEXT RGBA(210, 220, 235)
#define COL_DIM RGBA(110, 122, 148)
#define COL_EMPTY RGBA(40, 46, 62)
#define COL_HEART RGBA(235, 60, 70)
#define COL_HEART_HI RGBA(255, 170, 170)
#define COL_GOLD RGBA(250, 200, 50)
#define COL_WARN RGBA(250, 90, 70)
#define COL_ON_BODY RGBA(30, 110, 60)
#define COL_ON_LINE RGBA(90, 210, 120)

static uint32_t Rgb(uint32_t rgb)
{
    return C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
}

static uint32_t Darker(uint32_t rgb)
{
    return C2D_Color32(((rgb >> 16) & 0xFF) / 3, ((rgb >> 8) & 0xFF) / 3, (rgb & 0xFF) / 3, 0xFF);
}

// --- The DEBUG tab's counters -----------------------------------------------------------------

// Made once a second (Bottom3dsSetRates): the counters change every frame, and the screen is
// drawn again only when what it shows changes.
static void FormatDebug(void)
{
    struct Video3dsStats video;
    struct PpuLines3dsFrame lines;
    struct BottomGame game;
    unsigned n = 0;

    memset(sDebug, 0, sizeof(sDebug));
    Video3dsGetStats(&video);
    PpuLines3dsLast(&lines);
    BottomGameRead(&game);
    snprintf(sDebug[n++], DEBUG_WIDTH, "FPS %u   I/O TRAPS/FRAME %lu", sFps, sTrapsPerFrame);
    {
        unsigned long kernelTraps, patched, unpatched;
        Os3dsPatchStats(&kernelTraps, &patched, &unpatched);
        snprintf(sDebug[n++], DEBUG_WIDTH, "KERNEL TRAPS %lu  PATCHED %lu/%lu  UNTRANSLATED %lu", kernelTraps,
                 patched, patched + unpatched, Os3dsRedirectCount());
    }
    snprintf(sDebug[n++], DEBUG_WIDTH, "GPU %lu  FAILED %lu  BUSY %lu", video.drawn, video.failed, video.dropped);
    snprintf(sDebug[n++], DEBUG_WIDTH, "UNSUPPORTED %lu  DISPCNT %04X%s", video.buildUnsupported,
             (unsigned)lines.dispcnt[0], lines.uniform ? "" : "*");
    snprintf(sDebug[n++], DEBUG_WIDTH, "VIEW %dX%d  MODE %d/%d", PortViewWidth(), PortViewHeight(), game.mainMode,
             game.subMode);
    snprintf(sDebug[n++], DEBUG_WIDTH, "SOUND %s  LATE %lu", Audio3dsActive() ? "ON" : "OFF", Audio3dsDropped());
#ifdef WL4_3DS_FTP
    {
        char address[40];
        bool connected;
        FtpServer_Address(address, sizeof(address));
        FtpServer_Stats(NULL, NULL, &connected);
        snprintf(sDebug[n++], DEBUG_WIDTH, "FTP %s%s", address, connected ? " +" : "");
    }
#endif
}

bool Bottom3dsInit(void)
{
    // The text console left the bottom screen single-buffered in RGB565; the GPU draws it
    // double-buffered like the top one.
    gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    sTarget = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    if (sTarget == NULL)
        return false;
    sShown.tab = TAB_STATUS;
    sActive = true;
    return true;
}

bool Bottom3dsActive(void)
{
    return sActive;
}

void Bottom3dsSetRates(unsigned fps, unsigned long trapsPerFrame)
{
    sFps = fps;
    sTrapsPerFrame = trapsPerFrame;
    FormatDebug();
}

void Bottom3dsLogLine(const char *line)
{
    memmove(sLog[0], sLog[1], sizeof(sLog[0]) * (LOG_LINES - 1));
    snprintf(sLog[LOG_LINES - 1], LOG_WIDTH, "%s", line);
}

static void Toast(const char *text)
{
    snprintf(sToast, sizeof(sToast), "%s", text);
    sToastFrame = UiFrame();
}

// --- Layout shared by touch and drawing -------------------------------------------------------

typedef struct {
    float x, y, w, h;
} Box;

static bool Hit(Box b, int x, int y)
{
    return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

// STATUS: the pause button, under the level panel.
static const Box kPauseBox = { 214, 206, 100, 28 };
// MAP: the six passage buttons (two rows of three).
static Box PassageBox(unsigned p)
{
    Box b = { 6.0f + (p % 3) * 103.0f, TOP + (p / 3) * 24.0f, 99.0f, 21.0f };
    return b;
}
// OPTIONS: each row's button.
#define OPTION_ROW_Y(i) (TOP + 20.0f + (i) * 40.0f)
static Box OptionBox(unsigned i)
{
    Box b = { 222, OPTION_ROW_Y(i) + 4.0f, 86, 26 };
    return b;
}
// DEBUG: the screenshot button.
static const Box kShotBox = { 214, TOP + 2, 100, 22 };

// --- Touch -------------------------------------------------------------------------------------

static void TapStatus(int x, int y)
{
    struct BottomGame game;

    if (!Hit(kPauseBox, x, y))
        return;
    BottomGameRead(&game);
    if (game.inLevel)
        sPauseFrames = PAUSE_FRAMES;
}

static void TapMap(int x, int y)
{
    unsigned p;

    for (p = 0; p < BOTTOM_GAME_PASSAGES; p++) {
        if (Hit(PassageBox(p), x, y)) {
            sShown.mapPassage = (uint8_t)p;
            sMapFollow = false;
            return;
        }
    }
}

static void TapOptions(int x, int y)
{
    const struct Settings3ds *settings = Settings3dsGet();

    if (Hit(OptionBox(0), x, y))
        Settings3dsSetFullView(!settings->fullView);
    else if (Hit(OptionBox(1), x, y))
        Settings3dsSetPixelPerfect(!settings->pixelPerfect);
}

static void TapDebug(int x, int y)
{
    if (!Hit(kShotBox, x, y))
        return;
    Toast(Screenshot3dsSave(WL4_3DS_DATA_DIR "debug/shot-top.bmp", WL4_3DS_DATA_DIR "debug/shot-bottom.bmp")
              ? "SAVED TO DEBUG/SHOT-*.BMP"
              : "SCREENSHOT FAILED");
}

void Bottom3dsInput(uint32_t down, uint32_t *held)
{
    touchPosition touch;

    if (!sActive)
        return;
    UiFrameTick();
    if (sPauseFrames > 0) {
        *held |= KEY_START;
        sPauseFrames--;
    }
    if (!(down & KEY_TOUCH))
        return;
    hidTouchRead(&touch);
    Bottom3dsTap(touch.px, touch.py);
}

void Bottom3dsTap(int x, int y)
{
    unsigned i;

    if (!sActive)
        return;
    UiNoteTap(x, y);
    for (i = 0; i < TAB_COUNT; i++) {
        Box tab = { TAB_X(i), TAB_Y, TAB_W, TAB_H };
        if (Hit(tab, x, y)) {
            if (i == TAB_MAP && sShown.tab != TAB_MAP)
                sMapFollow = true;
            sShown.tab = (uint8_t)i;
            return;
        }
    }
    switch (sShown.tab) {
    case TAB_STATUS:
        TapStatus(x, y);
        break;
    case TAB_MAP:
        TapMap(x, y);
        break;
    case TAB_OPTIONS:
        TapOptions(x, y);
        break;
    default:
        TapDebug(x, y);
        break;
    }
}

// --- What is shown -----------------------------------------------------------------------------

static void Gather(struct Shown *s)
{
    const struct Settings3ds *settings = Settings3dsGet();

    BottomGameRead(&s->game);
    if (sMapFollow)
        s->mapPassage = s->game.passage;
    s->fullView = settings->fullView;
    s->pixelPerfect = settings->pixelPerfect;
    memcpy(s->debug, sDebug, sizeof(s->debug));
    memset(s->notice, 0, sizeof(s->notice));
#ifdef WL4_3DS_FTP
    FtpServer_Notice(s->notice, sizeof(s->notice));
#endif
    memcpy(s->log, sLog, sizeof(s->log));
    memset(s->toast, 0, sizeof(s->toast));
    if (sToast[0] && UiFrame() - sToastFrame < 120)
        memcpy(s->toast, sToast, sizeof(s->toast));
}

// --- Drawing: pieces ---------------------------------------------------------------------------

static void Rect(float x, float y, float w, float h, uint32_t c)
{
    C2D_DrawRectSolid(x, y, 0.5f, w, h, c);
}

static void Frame(float x, float y, float w, float h, uint32_t body, uint32_t line)
{
    Rect(x, y, w, h, line);
    Rect(x + 1, y + 1, w - 2, h - 2, body);
}

// A panel with its title in the top-left corner.
static void Panel(float x, float y, float w, float h, const char *title)
{
    Frame(x, y, w, h, COL_PANEL, COL_PANEL_LINE);
    if (title)
        UiText(x + 5, y + 4, 1.0f, title, COL_TITLE);
}

static void Triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c)
{
    C2D_DrawTriangle(x0, y0, c, x1, y1, c, x2, y2, c, 0.5f);
}

// A heart from a 9x8 bitmap (bit 8 the leftmost column), `px` screen pixels a bitmap pixel.
static void Heart(float x, float y, float px, bool full)
{
    static const uint16_t kHeart[8] = { 0x0C6, 0x1EF, 0x1FF, 0x1FF, 0x0FE, 0x07C, 0x038, 0x010 };
    static const uint16_t kShine[8] = { 0x000, 0x060, 0x040, 0x000, 0x000, 0x000, 0x000, 0x000 };
    unsigned row, col;

    for (row = 0; row < 8; row++) {
        for (col = 0; col < 9; col++) {
            uint16_t bit = (uint16_t)(0x100 >> col);
            if (!(kHeart[row] & bit))
                continue;
            Rect(x + col * px, y + row * px, px, px,
                 !full ? COL_EMPTY : (kShine[row] & bit) ? COL_HEART_HI : COL_HEART);
        }
    }
}

// The passage jewel as its four quarters (a diamond cut by both axes), each lit when held.
static void Jewel(float cx, float cy, float r, uint8_t pieces, uint32_t rgb)
{
    uint32_t on = Rgb(rgb), off = COL_EMPTY;
    float g = r > 10 ? 1.5f : 1.0f;  // the gap between quarters

    Triangle(cx - g, cy - r - g, cx - r - g, cy - g, cx - g, cy - g, (pieces & BG_NW) ? on : off);
    Triangle(cx + g, cy - r - g, cx + r + g, cy - g, cx + g, cy - g, (pieces & BG_NE) ? on : off);
    Triangle(cx - r - g, cy + g, cx - g, cy + r + g, cx - g, cy + g, (pieces & BG_SW) ? on : off);
    Triangle(cx + r + g, cy + g, cx + g, cy + r + g, cx + g, cy + g, (pieces & BG_SE) ? on : off);
}

static void Cd(float cx, float cy, float r, bool have)
{
    C2D_DrawCircleSolid(cx, cy, 0.5f, r, have ? RGBA(190, 215, 245) : COL_EMPTY);
    if (have)
        C2D_DrawCircleSolid(cx - r * 0.3f, cy - r * 0.3f, 0.5f, r * 0.35f, RGBA(240, 250, 255));
    C2D_DrawCircleSolid(cx, cy, 0.5f, r * 0.28f, COL_PANEL);
}

// The Keyzer: a round head with an eye, the shaft and two teeth.
static void Keyzer(float x, float y, float s, bool have)
{
    uint32_t c = have ? COL_GOLD : COL_EMPTY;

    C2D_DrawCircleSolid(x + s * 0.5f, y + s * 0.3f, 0.5f, s * 0.3f, c);
    C2D_DrawCircleSolid(x + s * 0.5f, y + s * 0.3f, 0.5f, s * 0.1f, COL_PANEL);
    Rect(x + s * 0.43f, y + s * 0.55f, s * 0.14f, s * 0.45f, c);
    Rect(x + s * 0.57f, y + s * 0.75f, s * 0.16f, s * 0.08f, c);
    Rect(x + s * 0.57f, y + s * 0.9f, s * 0.12f, s * 0.08f, c);
}

static void Coin(float cx, float cy, float r)
{
    C2D_DrawCircleSolid(cx, cy, 0.5f, r, RGBA(200, 140, 20));
    C2D_DrawCircleSolid(cx, cy, 0.5f, r - 1.5f, COL_GOLD);
    Rect(cx - 0.75f, cy - r * 0.5f, 1.5f, r, RGBA(200, 140, 20));
}

static unsigned StageCount(unsigned passage)
{
    return (passage == 0 || passage == 5) ? 1 : 4;
}

static unsigned PieceCount(uint8_t bits)
{
    return !!(bits & BG_NW) + !!(bits & BG_NE) + !!(bits & BG_SW) + !!(bits & BG_SE);
}

// --- Drawing: the tabs ---------------------------------------------------------------------------

static void DrawBar(const struct Shown *s)
{
    unsigned i;

    Rect(0, 0, SCREEN_W, BAR_H, COL_BAR);
    Rect(0, BAR_H - 1, SCREEN_W, 1, COL_BAR_LINE);
    for (i = 0; i < TAB_COUNT; i++) {
        bool on = s->tab == i;
        uint32_t bg = on ? COL_TAB_ON : COL_TAB;
        Frame(TAB_X(i), TAB_Y, TAB_W, TAB_H, bg, on ? COL_TAB_ON_LINE : COL_TAB_LINE);
        UiTabIcon(kTabIcons[i], TAB_X(i) + TAB_W / 2, TAB_Y + TAB_H / 2, on ? RGBA(235, 245, 255) : COL_DIM, bg);
    }
    UiSystemStatus();
}

static void DrawStatus(const struct Shown *s)
{
    const struct BottomGame *g = &s->game;
    char line[48];
    unsigned i;
    float y;

    // Wario: hearts, the small-heart gauge, coins and the escape timer.
    Panel(6, TOP, 308, 88, "WARIO");
    for (i = 0; i < BOTTOM_GAME_MAX_HEARTS; i++)
        Heart(14 + i * 22.0f, TOP + 16, 2, g->inLevel && i < g->hearts);
    for (i = 0; i < 8; i++)
        Heart(16 + i * 12.0f, TOP + 38, 1, g->inLevel && i < g->gauge);
    UiText(118, TOP + 39, 1.0f, "HEART GAUGE", COL_DIM);
    Coin(22, TOP + 68, 7);
    snprintf(line, sizeof(line), "%ld", g->inLevel ? (long)g->coins : 0L);
    UiText(34, TOP + 61, 2.0f, line, COL_GOLD);
    if (g->inLevel && g->timer) {
        bool late = g->timer == 2 || (g->timerMin == 0 && g->timerSec <= 30);
        UiTextCentered(262, TOP + 52, 1.0f, g->timer == 2 ? "TIME UP" : "ESCAPE", late ? COL_WARN : COL_TITLE);
        snprintf(line, sizeof(line), "%u:%02u", g->timerMin, g->timerSec);
        UiTextCentered(262, TOP + 63, 2.0f, line, late ? COL_WARN : COL_TEXT);
    }

    // The level and the treasures this attempt has found.
    y = TOP + 92;
    Panel(6, y, 308, 80, g->inLevel ? kPassageNames[g->passage] : "LEVEL");
    if (!g->inLevel) {
        UiTextCentered(SCREEN_W / 2, y + 36, 1.0f, "NOT IN A LEVEL", COL_DIM);
    } else {
        const char *stage = kStageNames[g->passage][g->stage];
        UiText(12, y + 16, 1.0f, stage ? stage : "?", COL_TEXT);
        if (g->stage == BOTTOM_GAME_BOSS) {
            UiText(12, y + 40, 2.0f, "BOSS", COL_WARN);
        } else {
            Jewel(40, y + 52, 20, g->pieces, kPassageRgb[g->passage]);
            Cd(98, y + 52, 14, g->cd);
            Keyzer(130, y + 34, 36, g->keyzer);
            UiText(182, y + 34, 1.0f, "JEWEL PIECES", COL_DIM);
            snprintf(line, sizeof(line), "%u/4", PieceCount(g->pieces));
            UiText(268, y + 34, 1.0f, line, COL_TEXT);
            UiText(182, y + 47, 1.0f, "CD", COL_DIM);
            UiText(268, y + 47, 1.0f, g->cd ? "YES" : "NO", g->cd ? COL_TEXT : COL_DIM);
            UiText(182, y + 60, 1.0f, "KEYZER", COL_DIM);
            UiText(268, y + 60, 1.0f, g->keyzer ? "YES" : "NO", g->keyzer ? COL_GOLD : COL_DIM);
        }
    }

    // The game as a whole, and the pause button.
    y = TOP + 178;
    snprintf(line, sizeof(line), "SCORE %ld", (long)g->totalScore);
    UiText(8, y + 2, 1.0f, line, COL_TEXT);
    snprintf(line, sizeof(line), "MODE %s", kDifficulty[g->difficulty < 3 ? g->difficulty : 0]);
    UiText(8, y + 16, 1.0f, line, COL_DIM);
    if (g->inLevel)
        UiButton(kPauseBox.x, kPauseBox.y, kPauseBox.w, kPauseBox.h, g->paused ? "RESUME" : "PAUSE", COL_TEXT,
                 UI_BLUE_BODY, UI_BLUE_BORDER);
}

static void DrawMap(const struct Shown *s)
{
    const struct BottomGame *g = &s->game;
    unsigned p = s->mapPassage < BOTTOM_GAME_PASSAGES ? s->mapPassage : 0;
    unsigned i, stages = StageCount(p);
    float y;

    for (i = 0; i < BOTTOM_GAME_PASSAGES; i++) {
        Box b = PassageBox(i);
        bool on = i == p;
        uint32_t rgb = kPassageRgb[i];
        UiButtonBox(b.x, b.y, b.w, b.h, on ? Darker(rgb) : COL_TAB, on ? Rgb(rgb) : COL_TAB_LINE);
        Jewel(b.x + 11, b.y + b.h / 2, 6, 0x0F, rgb);
        UiText(b.x + 22, b.y + 7, 1.0f, kPassageShort[i], on ? COL_TEXT : COL_DIM);
    }

    y = TOP + 52;
    for (i = 0; i <= stages; i++) {
        unsigned stage = i < stages ? i : BOTTOM_GAME_BOSS;
        uint8_t bits = g->collection[p][stage];
        bool current = g->inLevel && g->passage == p && g->stage == stage;
        const char *name = kStageNames[p][stage];
        Frame(6, y, 308, 28, current ? RGBA(18, 40, 70) : COL_PANEL, current ? COL_TAB_ON_LINE : COL_PANEL_LINE);
        if (stage == BOTTOM_GAME_BOSS) {
            UiText(14, y + 4, 1.0f, "BOSS", COL_WARN);
            UiText(14, y + 16, 1.0f, name ? name : "?", COL_TEXT);
            // A boss's entry keeps "defeated" where a level keeps its Keyzer.
            UiText(232, y + 10, 1.0f, (bits & BG_KEYZER) ? "DEFEATED" : "-", (bits & BG_KEYZER) ? COL_GOLD : COL_DIM);
        } else {
            Jewel(22, y + 14, 10, bits & 0x0F, kPassageRgb[p]);
            Cd(46, y + 14, 7, (bits & BG_CD) != 0);
            Keyzer(56, y + 4, 20, (bits & BG_KEYZER) != 0);
            UiTextMaxWClipped(84, y + 10, 1.0f, name ? name : "?", current ? COL_TEXT : COL_DIM, 0, SCREEN_H, 226);
        }
        y += 32;
    }
    if (stages == 1)
        UiTextCentered(SCREEN_W / 2, y + 12, 1.0f, "WHAT THE SAVE HAS COLLECTED", COL_DIM);
}

static void OptionRow(unsigned i, const char *name, const char *detail, const char *value, bool on)
{
    float y = OPTION_ROW_Y(i);
    Box b = OptionBox(i);

    UiText(14, y + 8, 1.0f, name, COL_TEXT);
    UiText(14, y + 20, 1.0f, detail, COL_DIM);
    UiButton(b.x, b.y, b.w, b.h, value, COL_TEXT, on ? COL_ON_BODY : UI_BLUE_BODY, on ? COL_ON_LINE : UI_BLUE_BORDER);
}

static void DrawOptions(const struct Shown *s)
{
    Panel(6, TOP, 308, 102, "DISPLAY");
    OptionRow(0, "FULL VIEW", "LEVELS AT 400X240  1:1", s->fullView ? "ON" : "OFF", s->fullView);
    OptionRow(1, "PICTURE SIZE", "OTHER SCREENS", s->pixelPerfect ? "1:1" : "1.5X", s->pixelPerfect);
    UiTextCentered(SCREEN_W / 2, TOP + 118, 1.0f, "TAP A BUTTON TO CHANGE IT", COL_DIM);
    UiTextCentered(SCREEN_W / 2, SCREEN_H - 14, 1.0f, "WARIO LAND 4 3DS " WL4_3DS_VERSION, COL_DIM);
}

static void DrawDebug(const struct Shown *s)
{
    unsigned i;
    float y = TOP + 30;

    UiText(8, TOP + 9, 1.0f, "DEBUG", COL_TITLE);
    UiButton(kShotBox.x, kShotBox.y, kShotBox.w, kShotBox.h, "SCREENSHOT", COL_TEXT, UI_BLUE_BODY, UI_BLUE_BORDER);
    for (i = 0; i < DEBUG_LINES && s->debug[i][0]; i++, y += 11)
        UiTextMaxWClipped(8, y, 1.0f, s->debug[i], COL_TEXT, 0, SCREEN_H, 304);
    y = SCREEN_H - 8 - LOG_LINES * 10;
    Panel(4, y - 14, 312, LOG_LINES * 10 + 18, "LOG");
    for (i = 0; i < LOG_LINES; i++, y += 10)
        UiTextMaxWClipped(8, y, 1.0f, s->log[i], COL_DIM, 0, SCREEN_H, 304);
}

void Bottom3dsDraw(void)
{
    uint32_t frame;

    if (!sActive)
        return;
    Gather(&sShown);
    frame = UiFrame();
    if (sDrawnValid && memcmp(&sShown, &sDrawn, sizeof(sShown)) == 0 && !UiTapFlash(0, 0, SCREEN_W, SCREEN_H)
        && frame - sDrawnFrame < 60)
        return;
    sDrawn = sShown;
    sDrawnValid = true;
    sDrawnFrame = frame;

    C2D_Prepare();
    C2D_TargetClear(sTarget, COL_BG);
    C2D_SceneBegin(sTarget);
    // Painter's order: C2D_Prepare turns the depth test on, and the kit draws a button's frame
    // deeper than the text on it, which then hid every button's label.
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    // The top screen's renderer leaves its own blending and alpha test; the font's texture needs
    // ordinary alpha blending, and its clear texels dropped.
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
    C3D_AlphaTest(true, GPU_GREATER, 0);
    UiKitBeginDraw();
    DrawBar(&sShown);
    switch (sShown.tab) {
    case TAB_STATUS:
        DrawStatus(&sShown);
        break;
    case TAB_MAP:
        DrawMap(&sShown);
        break;
    case TAB_OPTIONS:
        DrawOptions(&sShown);
        break;
    default:
        DrawDebug(&sShown);
        break;
    }
    if (sShown.notice[0] || sShown.toast[0]) {
        const char *text = sShown.notice[0] ? sShown.notice : sShown.toast;
        Frame(0, SCREEN_H - 22, SCREEN_W, 22, RGBA(90, 70, 10), COL_GOLD);
        UiTextCentered(SCREEN_W / 2, SCREEN_H - 15, 1.0f, text, RGBA(255, 240, 200));
    }
    C2D_Flush();
}
