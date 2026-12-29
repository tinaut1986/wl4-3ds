// The bottom screen's drawing kit (ui_kit_3ds.h): the 5x7 pixel font, buttons, the tab icons and
// the clock/Wi-Fi/battery widget. Taken from Metroid: Zero Mission 3DS (tinaut1986/mzm,
// port/ui/port_bottom_ui.c at 46f28165) so the ports look alike; drawn with citro2d.

#include "ui_kit_3ds.h"

#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define Draw2D_Color32(r, g, b, a) C2D_Color32((r), (g), (b), (a))
#define Draw2D_Rect(x, y, d, w, h, c) C2D_DrawRectSolid((x), (y), (d), (w), (h), (c))
#define Draw2D_Triangle(x0, y0, c0, x1, y1, c1, x2, y2, c2, d) C2D_DrawTriangle(x0, y0, c0, x1, y1, c1, x2, y2, c2, d)

static uint32_t sUiFrame;
static bool sBatteryKnown;
static uint8_t sBattPercent = 100;
static bool sBattCharging;

void UiFrameTick(void)
{
    sUiFrame++;
}

uint32_t UiFrame(void)
{
    return sUiFrame;
}

// The battery: mcu::HWC has the percentage; without it there are only ptm:u's five steps. Both are
// retried until the service is up.
static void PollBattery(void)
{
    static bool sPtmuReady, sMcuReady;
    u8 level = 5, charge = 0, percent = 0;

    if (!sPtmuReady && R_SUCCEEDED(ptmuInit()))
        sPtmuReady = true;
    if (!sMcuReady && R_SUCCEEDED(mcuHwcInit()))
        sMcuReady = true;
    if (!sPtmuReady)
        return;
    if (sMcuReady && R_SUCCEEDED(MCUHWC_GetBatteryLevel(&percent)))
        sBattPercent = percent > 100 ? 100 : percent;
    else if (R_SUCCEEDED(PTMU_GetBatteryLevel(&level)))
        sBattPercent = level > 5 ? 100 : level * 20;
    if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&charge)))
        sBattCharging = charge != 0;
    sBatteryKnown = true;
}

static int PortUi_WifiStrength(void)
{
    return (int)osGetWifiStrength();
}

static bool PortUi_LocalTime(time_t t, struct tm *out)
{
    return localtime_r(&t, out) != NULL;
}

static const uint8_t* GetGlyph(char c) {
    static const uint8_t digits[10][7] = {
        { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, /* 0 */
        { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 1 */
        { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F }, /* 2 */
        { 0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E }, /* 3 */
        { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /* 4 */
        { 0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x1E }, /* 5 */
        { 0x0E, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x0E }, /* 6 */
        { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /* 7 */
        { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /* 8 */
        { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E }, /* 9 */
    };
    static const uint8_t letters[26][7] = {
        { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* A */
        { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, /* B */
        { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, /* C */
        { 0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C }, /* D */
        { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, /* E */
        { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }, /* F */
        { 0x0E, 0x11, 0x10, 0x13, 0x11, 0x11, 0x0F }, /* G */
        { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* H */
        { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* I */
        { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C }, /* J */
        { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, /* K */
        { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }, /* L */
        { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* M */
        { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, /* N */
        { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* O */
        { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, /* P */
        { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, /* Q */
        { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }, /* R */
        { 0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E }, /* S */
        { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* T */
        { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* U */
        { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }, /* V */
        { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A }, /* W */
        { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }, /* X */
        { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, /* Y */
        { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }, /* Z */
    };
    static const uint8_t colon[7]   = { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 };
    static const uint8_t dot[7]     = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C };
    static const uint8_t dash[7]    = { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 };
    static const uint8_t slash[7]   = { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 };
    static const uint8_t percent[7] = { 0x13, 0x13, 0x02, 0x04, 0x08, 0x19, 0x19 };
    static const uint8_t lbracket[7]= { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E };
    static const uint8_t rbracket[7]= { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E };
    static const uint8_t checkmark[7]={ 0x00, 0x01, 0x01, 0x02, 0x12, 0x0C, 0x00 }; /* ✓ / * */
    static const uint8_t plus[7]    = { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 };
    static const uint8_t equal[7]   = { 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00, 0x00 };
    static const uint8_t exclam[7]  = { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 };
    static const uint8_t question[7]= { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 };
    static const uint8_t gt[7]      = { 0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10 };
    static const uint8_t lt[7]      = { 0x01, 0x02, 0x04, 0x08, 0x04, 0x02, 0x01 };

    static const uint8_t n_tilde[7] = { 0x1A, 0x00, 0x11, 0x19, 0x15, 0x13, 0x11 }; /* Ñ */
    static const uint8_t c_cedil[7] = { 0x0E, 0x11, 0x10, 0x10, 0x11, 0x0E, 0x04 }; /* Ç */
    static const uint8_t a_acute[7] = { 0x02, 0x04, 0x0E, 0x11, 0x1F, 0x11, 0x11 }; /* Á */
    static const uint8_t e_acute[7] = { 0x02, 0x04, 0x1F, 0x10, 0x1E, 0x10, 0x1F }; /* É */
    static const uint8_t i_acute[7] = { 0x02, 0x04, 0x0E, 0x04, 0x04, 0x04, 0x0E }; /* Í */
    static const uint8_t o_acute[7] = { 0x02, 0x04, 0x0E, 0x11, 0x11, 0x11, 0x0E }; /* Ó */
    static const uint8_t u_acute[7] = { 0x02, 0x04, 0x11, 0x11, 0x11, 0x11, 0x0E }; /* Ú */
    static const uint8_t a_umlaut[7]= { 0x0A, 0x00, 0x0E, 0x11, 0x1F, 0x11, 0x11 }; /* Ä */
    static const uint8_t o_umlaut[7]= { 0x0A, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E }; /* Ö */
    static const uint8_t u_umlaut[7]= { 0x0A, 0x00, 0x11, 0x11, 0x11, 0x11, 0x0E }; /* Ü */
    static const uint8_t eszett[7]  = { 0x1E, 0x11, 0x1E, 0x11, 0x11, 0x11, 0x1C }; /* ß */
    /* Portuguese: the tilde is drawn like the one on Ñ, the circumflex as a
     * small caret over the letter. */
    static const uint8_t a_tilde[7] = { 0x1A, 0x00, 0x0E, 0x11, 0x1F, 0x11, 0x11 }; /* Ã */
    static const uint8_t o_tilde[7] = { 0x1A, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E }; /* Õ */
    static const uint8_t a_circ[7]  = { 0x04, 0x0A, 0x00, 0x0E, 0x11, 0x1F, 0x11 }; /* Â */
    static const uint8_t e_circ[7]  = { 0x04, 0x0A, 0x00, 0x1F, 0x1C, 0x10, 0x1F }; /* Ê */
    static const uint8_t o_circ[7]  = { 0x04, 0x0A, 0x00, 0x0E, 0x11, 0x11, 0x0E }; /* Ô */

    if (c >= '0' && c <= '9') return digits[c - '0'];
    if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
    if (c >= 'a' && c <= 'z') return letters[c - 'a'];
    if (c == ':') return colon;
    if (c == '.') return dot;
    if (c == '-') return dash;
    if (c == '/') return slash;
    if (c == '%') return percent;
    if (c == '[') return lbracket;
    if (c == ']') return rbracket;
    if (c == '(') return lbracket;
    if (c == ')') return rbracket;
    if (c == '*' || c == 'v' || c == '#') return checkmark;
    if (c == '+') return plus;
    if (c == '=') return equal;
    if (c == '!') return exclam;
    if (c == '?') return question;
    if (c == '>') return gt;
    if (c == '<') return lt;

    /* Single-byte ISO-8859-1 or normalized codepoints */
    switch ((uint8_t)c) {
        case 0xD1: case 0xF1: return n_tilde; /* Ñ, ñ */
        case 0xC7: case 0xE7: return c_cedil; /* Ç, ç */
        case 0xC1: case 0xE1: case 0xC0: case 0xE0: return a_acute; /* Á, á, À, à */
        case 0xC9: case 0xE9: case 0xC8: case 0xE8: return e_acute; /* É, é, È, è */
        case 0xC3: case 0xE3: return a_tilde; /* Ã, ã */
        case 0xD5: case 0xF5: return o_tilde; /* Õ, õ */
        case 0xC2: case 0xE2: return a_circ; /* Â, â */
        case 0xCA: case 0xEA: return e_circ; /* Ê, ê */
        case 0xD4: case 0xF4: return o_circ; /* Ô, ô */
        case 0xCD: case 0xED: case 0xCC: case 0xEC: return i_acute; /* Í, í, Ì, ì */
        case 0xD3: case 0xF3: case 0xD2: case 0xF2: return o_acute; /* Ó, ó, Ò, ò */
        case 0xDA: case 0xFA: case 0xD9: case 0xF9: return u_acute; /* Ú, ú, Ù, ù */
        case 0xC4: case 0xE4: return a_umlaut; /* Ä, ä */
        case 0xD6: case 0xF6: return o_umlaut; /* Ö, ö */
        case 0xDC: case 0xFC: return u_umlaut; /* Ü, ü */
        case 0xDF: return eszett; /* ß */
        default: break;
    }
    return NULL;
}

static const uint8_t* GetUtf8GlyphCode(const char** textPtr, int* codeOut);

static const uint8_t* GetUtf8Glyph(const char** textPtr) {
    int code;
    return GetUtf8GlyphCode(textPtr, &code);
}

static const uint8_t* GetUtf8GlyphCode(const char** textPtr, int* codeOut) {
    const uint8_t* s = (const uint8_t*)*textPtr;
    *codeOut = -1;
    if (!*s) return NULL;
    if (s[0] < 0x80) {
        (*textPtr)++;
        *codeOut = s[0];
        return GetGlyph((char)s[0]);
    }
    /* 2-byte UTF-8 */
    if ((s[0] & 0xE0) == 0xC0 && s[1]) {
        uint16_t code = (uint16_t)(((s[0] & 0x1F) << 6) | (s[1] & 0x3F));
        *textPtr += 2;
        if (code >= 0x00A0 && code <= 0x00FF) {
            *codeOut = code;
            return GetGlyph((char)code);
        }
        return NULL;
    }
    /* 3-byte UTF-8 (e.g. CJK / Katakana / Hiragana) */
    if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) {
        *textPtr += 3;
        return NULL;
    }
    /* 4-byte UTF-8 */
    if ((s[0] & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
        *textPtr += 4;
        return NULL;
    }
    (*textPtr)++;
    return NULL;
}

/* The font as a texture: every glyph drawn once into a 256x64 atlas (8x8 cells, 32 a row, by
 * character code), then one textured quad a character. Drawing each glyph's pixel runs as
 * rectangles cost about ten quads a character, and a full DEBUG tab redrawn every frame (a tap
 * flashing) took the game down to 40 fps on the Old 3DS clock. */
#define ATLAS_W 128
#define ATLAS_H 128
static C3D_Tex sAtlasTex;
static C2D_Image sAtlas;
static Tex3DS_SubTexture sAtlasWhole = { ATLAS_W, ATLAS_H, 0.0f, 1.0f, 1.0f, 0.0f };
static int sAtlasState; /* 0 not built, 1 ready, -1 failed (draw rectangles) */

static bool BuildAtlas(void) {
    if (sAtlasState != 0) return sAtlasState > 0;
    sAtlasState = -1;
    if (!C3D_TexInit(&sAtlasTex, ATLAS_W, ATLAS_H, GPU_RGBA8)) return false;
    /* Drawn top down in a linear buffer, then tiled by the GPU's transfer engine (no flip: row 0
     * of the buffer is the top of the texture, v = 1). */
    uint32_t* texels = (uint32_t*)linearAlloc(ATLAS_W * ATLAS_H * 4);
    if (!texels) {
        C3D_TexDelete(&sAtlasTex);
        return false;
    }
    memset(texels, 0, ATLAS_W * ATLAS_H * 4);
    for (int code = 1; code < 256; ++code) {
        const uint8_t* glyph = GetGlyph((char)code);
        if (!glyph) continue;
        unsigned cx = (unsigned)(code & 15) * 8, cy = (unsigned)(code >> 4) * 8;
        for (unsigned row = 0; row < 7; ++row)
            for (unsigned col = 0; col < 5; ++col)
                if (glyph[row] & (1u << (4 - col)))
                    texels[(cy + row) * ATLAS_W + cx + col] = 0xFFFFFFFFu;
    }
    GSPGPU_FlushDataCache(texels, ATLAS_W * ATLAS_H * 4);
    C3D_SyncDisplayTransfer(texels, GX_BUFFER_DIM(ATLAS_W, ATLAS_H), (u32*)sAtlasTex.data, GX_BUFFER_DIM(ATLAS_W, ATLAS_H),
                            GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0)
                                | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8)
                                | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
    linearFree(texels);
    C3D_TexSetFilter(&sAtlasTex, GPU_NEAREST, GPU_NEAREST);
    sAtlas.tex = &sAtlasTex;
    sAtlas.subtex = &sAtlasWhole;
    sAtlasState = 1;
    return true;
}

void UiKitBeginDraw(void) {
    /* citro2d skips binding a texture it bound last, but the top screen's renderer binds its own
     * in between: bind the atlas again so the GPU does not sample the renderer's texture. */
    if (BuildAtlas())
        C3D_TexBind(0, &sAtlasTex);
}

/* Rows of a glyph drawn as rectangles: the fallback. */
static void GlyphRects(float x, float y, float scale, const uint8_t* glyph, uint32_t color, float clipY0, float clipY1) {
    for (int row = 0; row < 7; ++row) {
        float py = y + (float)row * scale;
        if (py < clipY0 || py + scale > clipY1) continue;
        uint8_t rowVal = glyph[row];
        for (int col = 0; col < 5;) {
            if ((rowVal & (1u << (4 - col))) == 0) {
                ++col;
                continue;
            }
            int end = col + 1;
            while (end < 5 && (rowVal & (1u << (4 - end))) != 0) ++end;
            Draw2D_Rect(x + (float)col * scale, py, 0.85f,
                              (float)(end - col) * scale, scale, color);
            col = end;
        }
    }
}

/* One glyph, its rows outside [clipY0, clipY1) left out as the rectangles did. */
static void DrawGlyph(float x, float y, float scale, int code, const uint8_t* glyph, uint32_t color, float clipY0, float clipY1) {
    if (code < 1 || code > 255 || !BuildAtlas()) {
        GlyphRects(x, y, scale, glyph, color, clipY0, clipY1);
        return;
    }
    int r0 = 0, r1 = 7;
    while (r0 < 7 && (y + (float)r0 * scale < clipY0 || y + (float)(r0 + 1) * scale > clipY1)) ++r0;
    while (r1 > r0 && (y + (float)(r1 - 1) * scale < clipY0 || y + (float)r1 * scale > clipY1)) --r1;
    if (r0 >= r1) return;
    unsigned cx = (unsigned)(code & 15) * 8, cy = (unsigned)(code >> 4) * 8;
    Tex3DS_SubTexture sub = {
        5, (u16)(r1 - r0),
        (float)cx / ATLAS_W, 1.0f - (float)(cy + r0) / ATLAS_H,
        (float)(cx + 5) / ATLAS_W, 1.0f - (float)(cy + r1) / ATLAS_H,
    };
    C2D_Image image = { &sAtlasTex, &sub };
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, color, 1.0f);
    C2D_DrawImageAt(image, x, y + (float)r0 * scale, 0.85f, &tint, scale, scale);
}

void UiTextClipped(float x, float y, float scale, const char* text, uint32_t color, float clipY0, float clipY1) {
    x = (float)(int)(x + (x >= 0.0f ? 0.5f : -0.5f));
    y = (float)(int)(y + (y >= 0.0f ? 0.5f : -0.5f));
    if (y + 7.0f * scale <= clipY0 || y >= clipY1) return;
    float charW = 6.0f * scale;
    while (*text) {
        int code;
        const uint8_t* glyph = GetUtf8GlyphCode(&text, &code);
        if (!glyph) {
            x += charW;
            continue;
        }
        DrawGlyph(x, y, scale, code, glyph, color, clipY0, clipY1);
        x += charW;
    }
}

void UiTextMaxWClipped(float x, float y, float scale, const char* text, uint32_t color, float clipY0, float clipY1, float maxW) {
    x = (float)(int)(x + (x >= 0.0f ? 0.5f : -0.5f));
    y = (float)(int)(y + (y >= 0.0f ? 0.5f : -0.5f));
    if (y + 7.0f * scale <= clipY0 || y >= clipY1) return;
    float charW = 6.0f * scale;
    float startX = x;
    while (*text) {
        if (x + charW > startX + maxW) break;
        int code;
        const uint8_t* glyph = GetUtf8GlyphCode(&text, &code);
        if (!glyph) {
            x += charW;
            continue;
        }
        DrawGlyph(x, y, scale, code, glyph, color, clipY0, clipY1);
        x += charW;
    }
}


void UiTextWrapped(float x, float y, float scale, const char* text, float maxWidth, float lineHeight, uint32_t color, float clipY0, float clipY1) {
    if (!text || !*text) return;
    float charW = 6.0f * scale;
    int maxCharsPerLine = (int)(maxWidth / charW);
    if (maxCharsPerLine < 10) maxCharsPerLine = 10;

    char lineBuf[128];
    int lineBufLen = 0;
    float curY = y;
    const char* ptr = text;

    while (*ptr) {
        const char* wordStart = ptr;
        while (*ptr && *ptr != ' ') ++ptr;
        int wordLen = (int)(ptr - wordStart);

        if (lineBufLen == 0) {
            if (wordLen < (int)sizeof(lineBuf) - 1) {
                memcpy(lineBuf, wordStart, wordLen);
                lineBufLen = wordLen;
                lineBuf[lineBufLen] = '\0';
            }
        } else if (lineBufLen + 1 + wordLen <= maxCharsPerLine && lineBufLen + 1 + wordLen < (int)sizeof(lineBuf) - 1) {
            lineBuf[lineBufLen++] = ' ';
            memcpy(lineBuf + lineBufLen, wordStart, wordLen);
            lineBufLen += wordLen;
            lineBuf[lineBufLen] = '\0';
        } else {
            /* flush current line */
            UiTextClipped(x, curY, scale, lineBuf, color, clipY0, clipY1);
            curY += lineHeight;
            memcpy(lineBuf, wordStart, wordLen);
            lineBufLen = wordLen;
            lineBuf[lineBufLen] = '\0';
        }
        while (*ptr == ' ') ++ptr;
    }
    if (lineBufLen > 0) {
        UiTextClipped(x, curY, scale, lineBuf, color, clipY0, clipY1);
    }
}

void UiText(float x, float y, float scale, const char* text, uint32_t color) {
    UiTextClipped(x, y, scale, text, color, -1000.0f, 1000.0f);
}

int UiTextLength(const char* text) {
    if (!text) return 0;
    int count = 0;
    while (*text) {
        GetUtf8Glyph(&text);
        ++count;
    }
    return count;
}

void UiTextCentered(float cx, float y, float scale, const char* text, uint32_t color) {
    float length = (float)UiTextLength(text) * 6.0f * scale;
    UiText(cx - (length / 2.0f), y, scale, text, color);
}

void UiTextCenteredClipped(float cx, float y, float scale, const char* text, uint32_t color, float clipY0, float clipY1) {
    float length = (float)UiTextLength(text) * 6.0f * scale;
    UiTextClipped(cx - (length / 2.0f), y, scale, text, color, clipY0, clipY1);
}

/* --- Shared button chrome ------------------------------------------------
 * One look for every tappable box on the bottom screen: a 1px border, a
 * filled body, a 1px top bevel, and a short press flash keyed on where the
 * last stylus tap landed (UiNoteTap, called from the touch
 * handler). UiButtonBox draws just the frame and returns whether it is
 * flashing, so a multi-line caller can nudge its own text; UiButton also
 * centres a single label on both axes and shrinks it to fit the width. */
static int sTapFxX = -10000, sTapFxY = 0;
static uint32_t sTapFxFrame = 0;
#define BTN_FX_FRAMES 12u

void UiNoteTap(int x, int y) {
    sTapFxX = x; sTapFxY = y; sTapFxFrame = sUiFrame;
}

/* True for a few frames after a tap that landed inside this rect. */
bool UiTapFlash(float x, float y, float w, float h) {
    return (uint32_t)(sUiFrame - sTapFxFrame) < BTN_FX_FRAMES &&
           (float)sTapFxX >= x && (float)sTapFxX < x + w &&
           (float)sTapFxY >= y && (float)sTapFxY < y + h;
}

bool UiButtonBox(float x, float y, float w, float h,
                          uint32_t bodyCol, uint32_t borderCol) {
    bool pressed = UiTapFlash(x, y, w, h);
    uint32_t body = bodyCol, border = borderCol, bevel;
    if (pressed) {
        body   = Draw2D_Color32(90, 150, 220, 255);
        border = Draw2D_Color32(210, 235, 255, 255);
        bevel  = border;
    } else {
        bevel = Draw2D_Color32(90, 130, 180, 255);
    }
    Draw2D_Rect(x, y, 0.90f, w, h, border);
    Draw2D_Rect(x + 1.0f, y + 1.0f, 0.91f, w - 2.0f, h - 2.0f, body);
    Draw2D_Rect(x + 1.0f, y + 1.0f, 0.92f, w - 2.0f, 1.0f, bevel);
    return pressed;
}

void UiButton(float x, float y, float w, float h, const char* label,
                       uint32_t textCol, uint32_t bodyCol, uint32_t borderCol) {
    bool pressed = UiButtonBox(x, y, w, h, bodyCol, borderCol);
    if (!label || !*label) return;
    float scale = 1.0f;
    float tw = (float)UiTextLength(label) * 6.0f;
    float avail = w - 4.0f;
    if (tw > avail && tw > 0.0f) {
        scale = avail / tw;
        if (scale < 0.5f) scale = 0.5f;
    }
    float ty = y + (h - 7.0f * scale) * 0.5f + (pressed ? 1.0f : 0.0f);
    UiTextCentered(x + w * 0.5f, ty, scale, label, textCol);
}



/* One 14x14-ish glyph, all whole pixels, centred at (cx,cy).
 * 0 map (room grid), 1 status (stat bars), 2 debug (bug), 3 options (sliders),
 * 4 save states (floppy), 5 achievements (trophy). */
void UiTabIcon(int icon, float cx, float cy, uint32_t col, uint32_t bg) {
    const float x = floorf(cx), y = floorf(cy);
    (void)bg;
    #define R(dx, dy, w, h) Draw2D_Rect(x + (dx), y + (dy), 0.6f, (w), (h), col)
    switch (icon) {
    case 0: /* room grid (floor-plan ring: 3x3 cells, hollow centre) */
        R(-7.0f, -7.0f, 4.0f, 4.0f); R(-2.0f, -7.0f, 4.0f, 4.0f); R(3.0f, -7.0f, 4.0f, 4.0f);
        R(-7.0f, -2.0f, 4.0f, 4.0f);                              R(3.0f, -2.0f, 4.0f, 4.0f);
        R(-7.0f,  3.0f, 4.0f, 4.0f); R(-2.0f,  3.0f, 4.0f, 4.0f); R(3.0f,  3.0f, 4.0f, 4.0f);
        break;
    case 1: /* stat bars -- 3px wide, 1px gaps, evenly spaced */
        R(-6.0f,  1.0f, 3.0f, 4.0f);
        R(-2.0f, -4.0f, 3.0f, 9.0f);
        R( 2.0f, -1.0f, 3.0f, 6.0f);
        break;
    case 2: /* bug: head + antennae, body with a dorsal line, three legs a side
             * (whole glyph sits 1px low so it reads centred in the tab) */
        R(-1.0f, -7.0f, 1.0f, 2.0f); R( 1.0f, -7.0f, 1.0f, 2.0f);
        R(-2.0f, -5.0f, 4.0f, 2.0f);
        R(-3.0f, -3.0f, 3.0f, 8.0f); R( 1.0f, -3.0f, 3.0f, 8.0f);
        R(-2.0f, -4.0f, 4.0f, 1.0f); R(-2.0f,  5.0f, 4.0f, 1.0f);
        R(-6.0f, -2.0f, 3.0f, 1.0f); R(-6.0f, 1.0f, 3.0f, 1.0f); R(-6.0f, 4.0f, 3.0f, 1.0f);
        R( 3.0f, -2.0f, 3.0f, 1.0f); R( 3.0f, 1.0f, 3.0f, 1.0f); R( 3.0f, 4.0f, 3.0f, 1.0f);
        break;
    case 4: /* save state: floppy disk */
        R(-6.0f, -6.0f, 12.0f, 1.0f);   /* body: top edge */
        R(-6.0f,  5.0f, 12.0f, 1.0f);   /* body: bottom edge */
        R(-6.0f, -6.0f, 1.0f, 12.0f);   /* body: left edge */
        R( 5.0f, -5.0f, 1.0f, 11.0f);   /* body: right edge (clipped corner) */
        R( 3.0f, -6.0f, 3.0f, 3.0f);    /* clipped top-right corner */
        R(-3.0f, -6.0f, 5.0f, 4.0f);    /* metal shutter */
        R(-4.0f,  1.0f, 8.0f, 4.0f);    /* label area */
        break;
    case 5: /* achievements: trophy cup, handles, stem, base */
        R(-4.0f, -6.0f, 8.0f, 5.0f);
        R(-3.0f, -1.0f, 6.0f, 2.0f);
        R(-6.0f, -5.0f, 2.0f, 3.0f);
        R( 4.0f, -5.0f, 2.0f, 3.0f);
        R(-1.0f,  1.0f, 2.0f, 3.0f);
        R(-4.0f,  4.0f, 8.0f, 2.0f);
        break;
    default: /* sliders (nudged 1px low to read centred in the tab) */
        R(-6.0f, -4.0f, 12.0f, 1.0f);
        R(-6.0f,  0.0f, 12.0f, 1.0f);
        R(-6.0f,  4.0f, 12.0f, 1.0f);
        R(-2.0f, -5.0f, 3.0f, 3.0f);
        R( 2.0f, -1.0f, 3.0f, 3.0f);
        R(-5.0f,  3.0f, 3.0f, 3.0f);
        break;
    }
    #undef R
}

// --- The battery ---------------------------------------------------------------------------------
// A 23x13 shell with the percentage inside. While it charges, the stones of the passages shine in it
// one after another, with a glint that comes in by the tip.

#define BATT_X 291
#define BATT_Y 7
#define BATT_W 23
#define BATT_H 13
#define BATT_STEP_FRAMES 5   // 12 pictures a second
#define BATT_GEM_STEPS 20    // how long each stone stays
#define BATT_GLINT_STEPS 30
#define BATT_LOW 15

typedef struct { int r, g, b; } BattColor;

// `amount` from 0 (a) to 256 (b).
static BattColor BattMix(BattColor a, BattColor b, int amount)
{
    BattColor c = { a.r + (b.r - a.r) * amount / 256, a.g + (b.g - a.g) * amount / 256,
                    a.b + (b.b - a.b) * amount / 256 };
    return c;
}

static void BattRect(int x, int y, int w, int h, BattColor c)
{
    Draw2D_Rect((float)x, (float)y, 0.6f, (float)w, (float)h, Draw2D_Color32(c.r, c.g, c.b, 255));
}

// The number with 4x7 digits, 5 pixels apart; `edge` outlines it so it reads over any fill.
static void BattNumber(int percent, BattColor edge)
{
    static const uint8_t kDigits[10][7] = {
        { 0x6, 0x9, 0x9, 0x9, 0x9, 0x9, 0x6 }, { 0x2, 0x6, 0x2, 0x2, 0x2, 0x2, 0x7 },
        { 0x6, 0x9, 0x1, 0x2, 0x4, 0x8, 0xF }, { 0xE, 0x1, 0x1, 0x6, 0x1, 0x1, 0xE },
        { 0x9, 0x9, 0x9, 0xF, 0x1, 0x1, 0x1 }, { 0xF, 0x8, 0xE, 0x1, 0x1, 0x9, 0x6 },
        { 0x6, 0x8, 0x8, 0xE, 0x9, 0x9, 0x6 }, { 0xF, 0x1, 0x1, 0x2, 0x4, 0x4, 0x4 },
        { 0x6, 0x9, 0x9, 0x6, 0x9, 0x9, 0x6 }, { 0x6, 0x9, 0x9, 0x7, 0x1, 0x1, 0x6 },
    };
    const BattColor white = { 255, 255, 255 };
    char text[4];
    int length = snprintf(text, sizeof(text), "%d", percent);
    int left = BATT_X + 11 - (length * 5 - 1) / 2;
    int pass, i, row, x, end;

    for (pass = 0; pass < 2; pass++) {
        int grow = pass == 0;  // all the outlines first, so none covers the next digit
        for (i = 0; i < length; i++) {
            for (row = 0; row < 7; row++) {
                uint8_t bits = kDigits[text[i] - '0'][row];
                for (x = 0; x < 4; x = end + 1) {
                    end = x;
                    if (!(bits & (8 >> x)))
                        continue;
                    while (end < 4 && (bits & (8 >> end)))
                        end++;
                    BattRect(left + i * 5 + x - grow, BATT_Y + 3 + row, end - x + 2 * grow, 1, pass ? white : edge);
                    if (grow)
                        BattRect(left + i * 5 + x, BATT_Y + 2 + row, end - x, 3, edge);
                }
            }
        }
    }
}

// The stones: facets around a lit centre, ten pixels each, and the glint over them.
static void BattGems(int width, BattColor gem, unsigned step)
{
    const BattColor black = { 0, 0, 0 }, white = { 255, 255, 255 };
    int glint = (BATT_W + 6) * 10 - (int)(step % BATT_GLINT_STEPS) * 13;  // tenths of a pixel
    int row, x;

    for (row = 0; row < BATT_H - 2; row++) {
        int runX = 0, runKey = -1;
        BattColor runColor = black;
        for (x = 0; x <= width; x++) {
            int facet = x % 10, key = -1, shine = 0;
            if (x < width) {
                int away = abs(facet * 10 - 45) + abs(row - 5) * 8;
                int far = abs(x * 10 + row * 5 - glint);
                int shade = away < 28 ? 31 : ((facet < 5) == (row < 5)) ? 108 : 148;
                shine = far < 25 ? 141 - far * 56 / 10 : 0;
                key = shade * 256 + (shine > 0 ? shine : 0);
                if (key != runKey && runKey >= 0)
                    BattRect(BATT_X + 1 + runX, BATT_Y + 1 + row, x - runX, 1, runColor);
                if (key != runKey) {
                    runX = x;
                    runKey = key;
                    runColor = BattMix(BattMix(gem, black, shade), white, shine > 0 ? shine : 0);
                }
            } else if (runKey >= 0) {
                BattRect(BATT_X + 1 + runX, BATT_Y + 1 + row, x - runX, 1, runColor);
            }
        }
    }
}

static unsigned BattStep(void)
{
    return sUiFrame / BATT_STEP_FRAMES;
}

bool UiBatteryMoves(void)
{
    static unsigned sStep;
    unsigned step = BattStep();

    if (!sBatteryKnown || !sBattCharging || step == sStep)
        return false;
    sStep = step;
    return true;
}

void UiBattery(void)
{
    // Emerald, topaz and sapphire. The ruby stays out: red means a low battery.
    static const BattColor kGems[3] = { { 40, 190, 90 }, { 232, 190, 40 }, { 60, 110, 235 } };
    const BattColor black = { 0, 0, 0 }, white = { 255, 255, 255 }, inside = { 14, 18, 28 };
    const BattColor low = { 127, 44, 33 }, good = { 61, 113, 72 };
    BattColor line = { 120, 132, 158 }, edge = inside, gem = black;
    unsigned step = BattStep();
    int width = (sBattPercent * (BATT_W - 2) + 50) / 100;

    if (sBatteryKnown && sBattCharging) {
        // Each stone turns into the next one in the last part of its turn.
        unsigned turn = step / BATT_GEM_STEPS, at = step % BATT_GEM_STEPS;
        int change = ((int)at * 10 - BATT_GEM_STEPS * 6) * 256 / (BATT_GEM_STEPS * 4);
        gem = BattMix(kGems[turn % 3], kGems[(turn + 1) % 3], change > 0 ? change : 0);
        line = BattMix(gem, white, 90);
        edge = BattMix(gem, black, 218);
    }

    BattRect(BATT_X, BATT_Y, BATT_W + 2, BATT_H, inside);
    BattRect(BATT_X + 1, BATT_Y, BATT_W - 2, 1, line);
    BattRect(BATT_X + 1, BATT_Y + BATT_H - 1, BATT_W - 2, 1, line);
    BattRect(BATT_X, BATT_Y + 1, 1, BATT_H - 2, line);
    BattRect(BATT_X + BATT_W - 1, BATT_Y + 1, 1, BATT_H - 2, line);
    BattRect(BATT_X + BATT_W, BATT_Y + 4, 2, 5, line);
    if (!sBatteryKnown)
        return;
    if (sBattCharging)
        BattGems(width, gem, step);
    else
        BattRect(BATT_X + 1, BATT_Y + 1, width, BATT_H - 2, sBattPercent <= BATT_LOW ? low : good);
    BattNumber(sBattPercent, edge);
}

/* Clock (HH:MM), wifi bars and the battery, right-aligned in the bar. */
void UiSystemStatus(void) {
    static uint32_t sPolled;
    static bool sPolledOnce;
    /* Drawn only when something changes, so poll by elapsed frames. */
    if (!sPolledOnce || (uint32_t)(sUiFrame - sPolled) >= 120u) {
        sPolledOnce = true;
        sPolled = sUiFrame;
        PollBattery();
    }
    const uint32_t frameCol = Draw2D_Color32(120, 132, 158, 255);
    const uint32_t dimCol   = Draw2D_Color32(58, 66, 84, 255);
    const uint32_t textCol  = Draw2D_Color32(210, 220, 235, 255);
    const float cy = 13.0f;

    UiBattery();

    /* Wifi: three rising bars, lit up to the current strength (0..3). */
    int wifi = PortUi_WifiStrength();          /* 0..3 */
    float wx = (float)BATT_X - 16.0f;
    for (int i = 0; i < 3; ++i) {
        float h = 3.0f + (float)i * 2.0f;
        /* On the clock's baseline, inside the battery's height. */
        Draw2D_Rect(wx + (float)i * 4.0f, cy + 4.0f - h, 0.6f, 2.0f, h,
                          (i < wifi) ? frameCol : dimCol);
    }

    /* Clock, right edge just left of the wifi bars. */
    time_t t = time(NULL);
    struct tm lt;
    char buf[8] = "--:--";
    if (t != (time_t)-1 && PortUi_LocalTime(t, &lt))
        snprintf(buf, sizeof(buf), "%02d:%02d", lt.tm_hour, lt.tm_min);
    UiText(wx - 4.0f - 5.0f * 6.0f, cy - 3.0f, 1.0f, buf, textCol);
}
