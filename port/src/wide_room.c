// Full View in the levels (port/include/port/view.h): keeps the room's three map layers in
// VRAM for a 400x240 view.
//
// The game streams each layer into a 512x256 VRAM map (two screen blocks, 32x16 metatiles of
// 16x16 pixels): a column ahead and behind and a row above and below its 240x160 view, through
// fixed-size buffers in GBA memory (src/scrolling.c). A 400x240 view is 25 metatiles wide, 26
// when it is not on a metatile boundary, which the map's 32 columns hold with room to spare; it
// is 16 rows tall when not on a boundary, all the map has. So the rows can only be written in
// the frame they come into view: this writes the view's first and last rows and the columns
// either side of it every frame, from the room's layer data in RAM (which the game keeps up to
// date: its own streaming reads it too), and the whole window when the camera jumps or the room
// changes. It runs in place of the game's streaming, from DrawGameScreen.

#include "port/view.h"

#include <stdint.h>

#include "main.h"
#include "background_registers.h"
#include "global_data.h"
#include "port/save_state.h"

#define LAYERS 3
#define MAP_ROWS 16  // metatiles; 32 columns
#define WINDOW_COLUMNS 30  // two left of the view, the 26 it can show, two right of it
#define WINDOW_ROWS 16

struct LayerState {
    int valid;
    int column, row;  // the view's top-left metatile last time
    uintptr_t data;   // the layer the state is for
};

static struct LayerState sLayers[LAYERS];

static const struct {
    u16 *x, *y;
} kPositions[LAYERS] = {
    { &gBg0XPosition, &gBg0YPosition },
    { &gBg1XPosition, &gBg1YPosition },
    { &gBg2XPosition, &gBg2YPosition },
};

static int LayerStreamed(int layer)
{
    u8 param = layer == 0 ? gCurrentRoomHeader.bg0Param : layer == 1 ? gCurrentRoomHeader.bg1Param
                                                                     : gCurrentRoomHeader.bg2Param;
    return (param & 0x10) != 0;
}

// The layer's data, width and height, from gBackgroundInfo.
static const u16 *LayerData(int layer, int *width, int *height)
{
    const struct BackgroundInfo *info = &gBackgroundInfo;

    if (layer == 0) {
        *width = info->bg0Width;
        *height = info->bg0Height;
        return GP(info->pBg0Data);
    }
    if (layer == 1) {
        *width = info->bg1Width;
        *height = info->bg1Height;
        return GP(info->pBg1Data);
    }
    *width = info->bg2Width;
    *height = info->bg2Height;
    return GP(info->pBg2Data);
}

// Writes metatile (column, row) of a layer to its place in the layer's VRAM map, as
// ApplyHorizontalScrollingTileUploads does: screen block by bit 4 of the column, 2x2 tiles.
static void WriteMetatile(int layer, const u16 *data, int width, const u16 *top, int column, int row)
{
    volatile u16 *map = (volatile u16 *)GbaHostAddress(0x06000000u + ((u32)layer << 12));
    const u16 *tiles = &top[data[row * width + column] * 4];
    volatile u16 *cell;

    if (column & 16)
        map += 0x400;  // the right screen block
    cell = map + (row & (MAP_ROWS - 1)) * 64 + (column & 15) * 2;
    cell[0] = tiles[0];
    cell[1] = tiles[1];
    cell[0x20] = tiles[2];
    cell[0x21] = tiles[3];
}

static void WriteArea(int layer, int column, int columns, int row, int rows)
{
    int width, height, c, r;
    const u16 *data = LayerData(layer, &width, &height);
    const u16 *top = GP(gBackgroundTileTables.top);

    if (data == NULL || top == NULL)
        return;
    for (r = row; r < row + rows; r++) {
        if (r < 0 || r >= height)
            continue;
        for (c = column; c < column + columns; c++)
            if (c >= 0 && c < width)
                WriteMetatile(layer, data, width, top, c, r);
    }
}

// From DrawGameScreen, in place of the game's own streaming, when Full View applies.
void PortWideStreamRoom(void)
{
    int layer;

    for (layer = 0; layer < LAYERS; layer++) {
        struct LayerState *s = &sLayers[layer];
        int width, height, column, row, left;
        uintptr_t data;

        if (!LayerStreamed(layer)) {
            s->valid = 0;
            continue;
        }
        data = (uintptr_t)LayerData(layer, &width, &height);
        column = *kPositions[layer].x >> 6;
        row = *kPositions[layer].y >> 6;
        left = column - 2;
        if (!s->valid || s->data != data || s->column - column > 1 || column - s->column > 1 ||
            s->row - row > 1 || row - s->row > 1) {
            // The whole window: a room just drawn (DrawRoomBackgroundLayer drew the GBA's
            // window only), or a camera that jumped.
            WriteArea(layer, left, WINDOW_COLUMNS, row, WINDOW_ROWS);
        } else {
            WriteArea(layer, left, 2, row, WINDOW_ROWS);
            WriteArea(layer, column + 26, 2, row, WINDOW_ROWS);
            WriteArea(layer, left, WINDOW_COLUMNS, row, 1);
            WriteArea(layer, left, WINDOW_COLUMNS, row + WINDOW_ROWS - 1, 1);
        }
        s->valid = 1;
        s->data = data;
        s->column = column;
        s->row = row;
    }
}

// From DrawRoomBackgroundLayer: a room was drawn, the next stream writes the whole window.
void PortWideRoomDrawn(void)
{
    int layer;

    for (layer = 0; layer < LAYERS; layer++)
        sLayers[layer].valid = 0;
}

void PortWideRoomStateReset(void)
{
    unsigned int i;

    for (i = 0; i < LAYERS; i++)
        sLayers[i].valid = 0;
}
