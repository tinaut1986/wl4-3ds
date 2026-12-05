// The bottom screen while the game runs (bottom_3ds.h).

#include "bottom_3ds.h"

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#include "audio_3ds.h"
#include "os_3ds.h"
#include "ppu_lines_3ds.h"
#include "settings_3ds.h"
#include "video_3ds.h"
#include "port/frame.h"
#include "port/view.h"
#ifdef WL4_3DS_FTP
#include "ftp_server_3ds.h"
#endif

#include "bottom_game_3ds.h"

#define SCREEN_W 320
#define SCREEN_H 240
#define TAB_H 30
#define LOG_LINES 6
#define LOG_WIDTH 52

enum Tab { TAB_LEVEL, TAB_OPTIONS, TAB_DEBUG, TAB_COUNT };

static const char *const kTabNames[TAB_COUNT] = { "LEVEL", "OPTIONS", "DEBUG" };

// The level names by passage and stage (0-3 the levels, 4 the boss), as the game names them.
static const char *const kPassageNames[6] = {
    "Entry Passage", "Emerald Passage", "Ruby Passage", "Topaz Passage",
    "Sapphire Passage", "Golden Pyramid",
};
static const char *const kStageNames[6][BOTTOM_GAME_STAGES] = {
    { "Hall of Hieroglyphs", NULL, NULL, NULL, "Spoiled Rotten" },
    { "Palm Tree Paradise", "Wildflower Fields", "Mystic Lake", "Monsoon Jungle", "Cractus" },
    { "The Curious Factory", "The Toxic Landfill", "40 Below Fridge", "Pinball Zone", "Cuckoo Condor" },
    { "Toy Block Tower", "The Big Board", "Doodle Woods", "Domino Row", "Aerodent" },
    { "Crescent Moon Village", "Arabian Night", "Fiery Cavern", "Hotel Horror", "Catbat" },
    { "Golden Passage", NULL, NULL, NULL, "Golden Diva" },
};
// Each passage's jewel colour.
static const uint32_t kPassageRgb[6] = {
    0xC8C8D0, 0x30C060, 0xE03040, 0xF0C020, 0x3070E0, 0xF0D060,
};

// Everything the screen shows: it is drawn again only when this changes.
struct Shown {
    uint8_t tab;
    struct BottomGame game;
    uint8_t fullView, pixelPerfect;
    char debug[12][56];
    char notice[48];  // an FTP install in progress, shown on every tab
    char log[LOG_LINES][LOG_WIDTH];
};

static bool sActive;
static C3D_RenderTarget *sTarget;
static C2D_TextBuf sText;
static struct Shown sShown, sDrawn;
static bool sDrawnValid;
static unsigned sFps;
static unsigned long sTrapsPerFrame;
static char sLog[LOG_LINES][LOG_WIDTH];
static char sDebug[12][56];

static uint32_t Rgb(uint32_t rgb)
{
    return C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
}

#define COLOR_BG Rgb(0x1C1830)
#define COLOR_PANEL Rgb(0x2C2648)
#define COLOR_TAB Rgb(0x3A3260)
#define COLOR_TAB_ON Rgb(0xF0C020)
#define COLOR_TEXT Rgb(0xF0F0F0)
#define COLOR_DIM Rgb(0x8880A8)
#define COLOR_DARK Rgb(0x1C1830)
#define COLOR_EMPTY Rgb(0x4A4268)
#define COLOR_ON Rgb(0x40C060)
#define COLOR_OFF Rgb(0x705868)

// The DEBUG tab's lines, made once a second (Bottom3dsSetRates): the counters change every
// frame, and the screen is drawn again only when what it shows changes.
static void FormatDebug(void)
{
    struct Video3dsStats video;
    struct PpuLines3dsFrame lines;
    unsigned n = 0;

    memset(sDebug, 0, sizeof(sDebug));
    Video3dsGetStats(&video);
    PpuLines3dsLast(&lines);
    snprintf(sDebug[n++], sizeof(sDebug[0]), "%s", WL4_3DS_VERSION);
    snprintf(sDebug[n++], sizeof(sDebug[0]), "fps %u   I/O traps/frame %lu", sFps, sTrapsPerFrame);
    snprintf(sDebug[n++], sizeof(sDebug[0]), "untranslated accesses %lu", Os3dsRedirectCount());
    snprintf(sDebug[n++], sizeof(sDebug[0]), "GPU drawn %lu failed %lu busy %lu", video.drawn, video.failed,
             video.dropped);
    snprintf(sDebug[n++], sizeof(sDebug[0]), "unsupported %lu   DISPCNT %04X%s", video.buildUnsupported,
             (unsigned)lines.dispcnt[0], lines.uniform ? "" : "*");
    {
        struct BottomGame game;
        BottomGameRead(&game);
        snprintf(sDebug[n++], sizeof(sDebug[0]), "view %dx%d   mode %d/%d", PortViewWidth(), PortViewHeight(),
                 game.mainMode, game.subMode);
    }
    snprintf(sDebug[n++], sizeof(sDebug[0]), "sound %s, late frames %lu", Audio3dsActive() ? "on" : "OFF",
             Audio3dsDropped());
#ifdef WL4_3DS_FTP
    {
        char address[40];
        bool connected;
        FtpServer_Address(address, sizeof(address));
        FtpServer_Stats(NULL, NULL, &connected);
        snprintf(sDebug[n++], sizeof(sDebug[0]), "FTP %s%s", address, connected ? " (client)" : "");
        if (FtpServer_Notice(address, sizeof(address)))
            snprintf(sDebug[n++], sizeof(sDebug[0]), "%s", address);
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
    sText = C2D_TextBufNew(4096);
    if (sTarget == NULL || sText == NULL)
        return false;
    sShown.tab = TAB_LEVEL;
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

// --- Touch -------------------------------------------------------------------------------------

// The OPTIONS tab's buttons.
#define OPTION_X 16
#define OPTION_W 288
#define OPTION_H 40
#define OPTION_Y(i) (TAB_H + 16 + (i) * (OPTION_H + 10))

static bool Inside(const touchPosition *t, int x, int y, int w, int h)
{
    return t->px >= x && t->px < x + w && t->py >= y && t->py < y + h;
}

void Bottom3dsInput(uint32_t down, uint32_t held)
{
    touchPosition touch;
    const struct Settings3ds *settings = Settings3dsGet();

    (void)held;
    if (!sActive || !(down & KEY_TOUCH))
        return;
    hidTouchRead(&touch);
    if (touch.py < TAB_H) {
        sShown.tab = (uint8_t)(touch.px * TAB_COUNT / SCREEN_W);
        return;
    }
    if (sShown.tab == TAB_OPTIONS) {
        if (Inside(&touch, OPTION_X, OPTION_Y(0), OPTION_W, OPTION_H))
            Settings3dsSetFullView(!settings->fullView);
        else if (Inside(&touch, OPTION_X, OPTION_Y(1), OPTION_W, OPTION_H))
            Settings3dsSetPixelPerfect(!settings->pixelPerfect);
    }
}

// --- What is shown -----------------------------------------------------------------------------

static void Gather(struct Shown *s)
{
    const struct Settings3ds *settings = Settings3dsGet();
    BottomGameRead(&s->game);
    s->fullView = settings->fullView;
    s->pixelPerfect = settings->pixelPerfect;

    memcpy(s->debug, sDebug, sizeof(s->debug));
    memset(s->notice, 0, sizeof(s->notice));
#ifdef WL4_3DS_FTP
    FtpServer_Notice(s->notice, sizeof(s->notice));
#endif
    memcpy(s->log, sLog, sizeof(s->log));
}

// --- Drawing -----------------------------------------------------------------------------------

static void Text(float x, float y, float scale, uint32_t color, int align, const char *text)
{
    C2D_Text t;

    C2D_TextParse(&t, sText, text);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor | align, x, y, 0.5f, scale, scale, color);
}

// A jewel as its four quarters (NW NE / SW SE), each lit when collected.
static void DrawJewel(float x, float y, float size, uint8_t pieces, uint32_t color)
{
    float h = size / 2 - 1;

    C2D_DrawRectSolid(x, y, 0.5f, h, h, (pieces & 1) ? color : COLOR_EMPTY);
    C2D_DrawRectSolid(x + h + 2, y, 0.5f, h, h, (pieces & 2) ? color : COLOR_EMPTY);
    C2D_DrawRectSolid(x, y + h + 2, 0.5f, h, h, (pieces & 4) ? color : COLOR_EMPTY);
    C2D_DrawRectSolid(x + h + 2, y + h + 2, 0.5f, h, h, (pieces & 8) ? color : COLOR_EMPTY);
}

static void DrawCd(float x, float y, float r, bool have)
{
    C2D_DrawCircleSolid(x + r, y + r, 0.5f, r, have ? Rgb(0xC0D8F0) : COLOR_EMPTY);
    C2D_DrawCircleSolid(x + r, y + r, 0.5f, r / 3, COLOR_PANEL);
}

static void DrawKeyzer(float x, float y, float size, bool have)
{
    uint32_t c = have ? Rgb(0xF0C020) : COLOR_EMPTY;

    C2D_DrawCircleSolid(x + size / 2, y + size / 3, 0.5f, size / 3, c);
    C2D_DrawRectSolid(x + size / 2 - 2, y + size / 2, 0.5f, 4, size / 2, c);
}

static void DrawTabs(const struct Shown *s)
{
    unsigned i;
    float w = (float)SCREEN_W / TAB_COUNT;

    for (i = 0; i < TAB_COUNT; i++) {
        bool on = s->tab == i;
        C2D_DrawRectSolid(i * w + 1, 0, 0.5f, w - 2, TAB_H - 2, on ? COLOR_TAB_ON : COLOR_TAB);
        Text(i * w + w / 2, 7, 0.5f, on ? COLOR_DARK : COLOR_TEXT, C2D_AlignCenter, kTabNames[i]);
    }
}

static void DrawLevel(const struct Shown *s)
{
    const char *stage = kStageNames[s->game.passage][s->game.stage];
    uint32_t jewel = Rgb(kPassageRgb[s->game.passage]);
    char line[64];
    unsigned i, stages;
    float y;

    if (!s->game.inLevel) {
        Text(SCREEN_W / 2, 100, 0.6f, COLOR_DIM, C2D_AlignCenter, "Not in a level");
        return;
    }
    Text(12, TAB_H + 6, 0.45f, COLOR_DIM, 0, kPassageNames[s->game.passage]);
    Text(12, TAB_H + 20, 0.6f, COLOR_TEXT, 0, stage ? stage : "?");

    // This attempt: what Wario carries now.
    C2D_DrawRectSolid(8, TAB_H + 46, 0.5f, SCREEN_W - 16, 66, COLOR_PANEL);
    if (s->game.stage == BOTTOM_GAME_BOSS) {
        Text(20, TAB_H + 66, 0.5f, COLOR_TEXT, 0, "Boss");
    } else {
        DrawJewel(20, TAB_H + 54, 48, s->game.pieces, jewel);
        DrawCd(84, TAB_H + 58, 20, s->game.cd);
        DrawKeyzer(134, TAB_H + 56, 42, s->game.keyzer);
    }
    snprintf(line, sizeof(line), "Hearts %u", s->game.hearts);
    Text(190, TAB_H + 56, 0.5f, COLOR_TEXT, 0, line);
    snprintf(line, sizeof(line), "Coins %ld", (long)s->game.coins);
    Text(190, TAB_H + 80, 0.5f, COLOR_TEXT, 0, line);

    // The passage: what each level has given so far (the save's collection).
    stages = (s->game.passage == 0 || s->game.passage == 5) ? 1 : 4;
    y = TAB_H + 122;
    for (i = 0; i < stages; i++, y += 21) {
        uint8_t bits = s->game.collection[i];
        bool current = i == s->game.stage;
        if (current)
            C2D_DrawRectSolid(8, y - 2, 0.5f, SCREEN_W - 16, 20, COLOR_PANEL);
        DrawJewel(14, y, 16, bits & 0x0F, jewel);
        DrawCd(36, y, 8, (bits & 0x10) != 0);
        DrawKeyzer(56, y - 1, 18, (bits & 0x20) != 0);
        Text(82, y, 0.45f, current ? COLOR_TEXT : COLOR_DIM, 0, kStageNames[s->game.passage][i] ? kStageNames[s->game.passage][i] : "?");
    }
}

static void DrawOption(int index, const char *name, const char *detail, const char *value, bool on)
{
    float y = OPTION_Y(index);

    C2D_DrawRectSolid(OPTION_X, y, 0.5f, OPTION_W, OPTION_H, COLOR_PANEL);
    Text(OPTION_X + 10, y + 4, 0.5f, COLOR_TEXT, 0, name);
    Text(OPTION_X + 10, y + 22, 0.4f, COLOR_DIM, 0, detail);
    C2D_DrawRectSolid(OPTION_X + OPTION_W - 86, y + 8, 0.5f, 76, OPTION_H - 16, on ? COLOR_ON : COLOR_OFF);
    Text(OPTION_X + OPTION_W - 48, y + 11, 0.5f, COLOR_TEXT, C2D_AlignCenter, value);
}

static void DrawOptions(const struct Shown *s)
{
    DrawOption(0, "Full View", "Levels at 400x240, 1:1 (SELECT+R)", s->fullView ? "ON" : "OFF", s->fullView);
    DrawOption(1, "Picture size", "Other screens (SELECT+L)", s->pixelPerfect ? "1:1" : "1.5x", s->pixelPerfect);
    Text(SCREEN_W / 2, SCREEN_H - 24, 0.4f, COLOR_DIM, C2D_AlignCenter, "Kept in settings.cfg");
}

static void DrawDebug(const struct Shown *s)
{
    unsigned i;
    float y = TAB_H + 4;

    for (i = 0; i < 12 && s->debug[i][0]; i++, y += 13)
        Text(8, y, 0.4f, COLOR_TEXT, 0, s->debug[i]);
    y = SCREEN_H - 6 - LOG_LINES * 12;
    C2D_DrawRectSolid(4, y - 4, 0.5f, SCREEN_W - 8, LOG_LINES * 12 + 6, COLOR_PANEL);
    for (i = 0; i < LOG_LINES; i++, y += 12)
        Text(8, y, 0.36f, COLOR_DIM, 0, s->log[i]);
}

void Bottom3dsDraw(void)
{
    if (!sActive)
        return;
    Gather(&sShown);
    if (sDrawnValid && memcmp(&sShown, &sDrawn, sizeof(sShown)) == 0)
        return;
    sDrawn = sShown;
    sDrawnValid = true;

    C2D_TextBufClear(sText);
    C2D_Prepare();
    C2D_TargetClear(sTarget, COLOR_BG);
    C2D_SceneBegin(sTarget);
    DrawTabs(&sShown);
    switch (sShown.tab) {
    case TAB_LEVEL:
        DrawLevel(&sShown);
        break;
    case TAB_OPTIONS:
        DrawOptions(&sShown);
        break;
    default:
        DrawDebug(&sShown);
        break;
    }
    if (sShown.notice[0]) {
        C2D_DrawRectSolid(0, SCREEN_H - 34, 0.5f, SCREEN_W, 34, COLOR_TAB_ON);
        Text(SCREEN_W / 2, SCREEN_H - 27, 0.55f, COLOR_DARK, C2D_AlignCenter, sShown.notice);
    }
    C2D_Flush();
}
