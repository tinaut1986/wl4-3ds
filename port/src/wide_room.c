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
#include <stdlib.h>
#include <string.h>

#include "main.h"
#include "background_registers.h"
#include "global_data.h"
#include "game_screen_helpers.h"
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

// Edge fill (port/src/view.c): past a room smaller than the view, each layer's map is continued
// from the room's own tiles, worked out once per room into a grid that reaches past the room on
// every side (FillPrepare); the streaming reads it there.
//
// 1. The part used: the one the GBA's camera may show, grown by the rows and columns of the
//    room's margin that hold only tiles seen in that part or wall inside tiles (below). The
//    margin keeps marker tiles, never shown, beside real ones: a pipe going on down, the wall's
//    own inner layers.
// 2. Past it, each row (to the sides) and each column (up and down) repeats with its own period
//    of 1 to 4 metatiles found at the edge: a floor of two-metatile pieces, a pillar of four, a
//    corridor stays open, a wall's edge keeps facing the way it does.
// 3. Walls (the main layer, BG1): the levels build them in layers from the open space inwards
//    (the jungle's: light stone at the edge, broken darker stone, small dark stones, then plain
//    dark wall). Each tile's distance from the open space (8 neighbours) is counted over the
//    stage's rooms of the same tileset (LearnWallLayers), and each tile belongs to the distance
//    it is mostly found at. A wall inside made in 2, at distance 2 or more, takes a tile of
//    that distance (the deepest past it), picked by position.
#define FILL_MAX_TILE 4096u
#define FILL_PERIOD_MAX 4
#define FILL_WINDOW 8
#define FILL_DEPTHS 4      // distances 1, 2, 3 and 4 or more
#define FILL_CLASS_TILES 8 // tiles kept for each distance
#define FILL_MARGIN_X 16   // grid columns past the map on each side
#define FILL_MARGIN_Y 12   // grid rows past the map above and below
#define FILL_MAX_CELLS 65536u

struct FillLayer {
    uintptr_t data;
    int width, height;
    u16 bounds[4];
    int x0, x1, y0, y1;  // the part used, [x0, x1) x [y0, y1)
    // The continued map: columns -FILL_MARGIN_X to width + FILL_MARGIN_X, rows likewise.
    u16 *grid;
    int gridWidth, gridHeight;
};

static struct FillLayer sFill[LAYERS];
static u8 sSeen[FILL_MAX_TILE / 8];
static u8 sInside[FILL_MAX_TILE / 8];
// Tiles by distance from the open space, the most frequent first.
static u16 sClassTile[FILL_DEPTHS][FILL_CLASS_TILES];
static u8 sClassCount[FILL_DEPTHS];

static int Flag(const u8 *set, u16 tile)
{
    return tile < FILL_MAX_TILE && (set[tile >> 3] & (1u << (tile & 7))) != 0;
}

static void SetFlag(u8 *set, u16 tile)
{
    if (tile < FILL_MAX_TILE)
        set[tile >> 3] |= (u8)(1u << (tile & 7));
}

static int Usable(u16 tile)
{
    return Flag(sSeen, tile) || Flag(sInside, tile);
}

static int RowUsable(const u16 *data, int width, int row, int x0, int x1)
{
    int c;

    for (c = x0; c < x1; c++)
        if (!Usable(data[row * width + c]))
            return 0;
    return 1;
}

static int ColumnUsable(const u16 *data, int width, int column, int y0, int y1)
{
    int r;

    for (r = y0; r < y1; r++)
        if (!Usable(data[r * width + column]))
            return 0;
    return 1;
}

// Each cell's distance from the nearest open one (tile 0), 8 neighbours, at most `cap`: two
// passes over `tiles` (width x height), into `distance`. Cells past the edge are not open.
static void Distances(const u16 *tiles, int width, int height, u8 *distance, int cap)
{
    int r, c;

    for (r = 0; r < height; r++)
        for (c = 0; c < width; c++) {
            int d = tiles[r * width + c] == 0 ? 0 : cap;

            if (d && c > 0 && distance[r * width + c - 1] + 1 < d)
                d = distance[r * width + c - 1] + 1;
            if (d && r > 0) {
                const u8 *up = &distance[(r - 1) * width + c];

                if (up[0] + 1 < d)
                    d = up[0] + 1;
                if (c > 0 && up[-1] + 1 < d)
                    d = up[-1] + 1;
                if (c + 1 < width && up[1] + 1 < d)
                    d = up[1] + 1;
            }
            distance[r * width + c] = (u8)d;
        }
    for (r = height - 1; r >= 0; r--)
        for (c = width - 1; c >= 0; c--) {
            int d = distance[r * width + c];

            if (d && c + 1 < width && distance[r * width + c + 1] + 1 < d)
                d = distance[r * width + c + 1] + 1;
            if (d && r + 1 < height) {
                const u8 *down = &distance[(r + 1) * width + c];

                if (down[0] + 1 < d)
                    d = down[0] + 1;
                if (c > 0 && down[-1] + 1 < d)
                    d = down[-1] + 1;
                if (c + 1 < width && down[1] + 1 < d)
                    d = down[1] + 1;
            }
            distance[r * width + c] = (u8)d;
        }
}

// Step 3's tiles. The game keeps every room of the stage's main layer in EWRAM (a pointer per
// room at 0x02000000, each map its width, its height and its tiles: PreloadStageRoomBackgrounds),
// so they are learnt from all the stage's rooms built from the room's graphics, not from one
// room, which may hold little wall. Each tile is counted at each distance; it belongs to the
// distance it is found at in half the cases or more (a pipe sunk into the ground is found at
// every distance and belongs to none), and found at least 3 times.
static u16 sCounts[FILL_MAX_TILE][FILL_DEPTHS];

static void CountRoom(const u16 *data, int width, int height)
{
    u8 *distance;
    int i;

    if (data == NULL || width <= 0 || height <= 0 || width > 512 || height > 512)
        return;
    distance = malloc((size_t)width * height);
    if (distance == NULL)
        return;
    Distances(data, width, height, distance, FILL_DEPTHS);
    for (i = 0; i < width * height; i++) {
        u16 tile = data[i];

        if (tile != 0 && tile < FILL_MAX_TILE && distance[i] >= 1 && sCounts[tile][distance[i] - 1] < 0xFFFF)
            sCounts[tile][distance[i] - 1]++;
    }
    free(distance);
}

static void LearnWallLayers(const u16 *current, int width, int height)
{
    const struct RoomHeader *rooms = GP(sRoomHeaderTables[gStageRoomTableIndex]);
    int count = gCurrentStageID >= 0 ? sStageRoomCounts[gCurrentStageID * 12 + 1] : 0;
    int room, i, depth, counted = 0;

    memset(sInside, 0, sizeof(sInside));
    memset(sClassCount, 0, sizeof(sClassCount));
    memset(sCounts, 0, sizeof(sCounts));
    for (room = 0; rooms != NULL && room < count && room < 64; room++) {
        const u16 *map = GP(((GBA_PTR(const u16 *) *)GbaHostAddress(0x02000000u))[room]);

        // The same tileset, or one with the same graphics and metatiles under another number
        // (the jungle's small rooms and big ones).
        const struct TilesetLoadData *set = &sTilesetLoadData[rooms[room].tileset];
        const struct TilesetLoadData *own = &sTilesetLoadData[gCurrentRoomHeader.tileset];

        if (map == NULL || (rooms[room].tileset != gCurrentRoomHeader.tileset &&
                            (GP(set->metatileTop) != GP(own->metatileTop) ||
                             GP(set->backgroundGraphics) != GP(own->backgroundGraphics))))
            continue;
        CountRoom(map + 2, map[0], map[1]);
        counted++;
    }
    if (counted == 0)
        CountRoom(current, width, height);
    for (i = 1; i < (int)FILL_MAX_TILE; i++) {
        int best = 0, total = 0;

        for (depth = 0; depth < FILL_DEPTHS; depth++) {
            total += sCounts[i][depth];
            if (sCounts[i][depth] > sCounts[i][best])
                best = depth;
        }
        if (best == 0 || sCounts[i][best] < 3 || sCounts[i][best] * 2 < total)
            continue;
        SetFlag(sInside, (u16)i);
        {
            // Kept by count, the most frequent first.
            u16 *list = sClassTile[best];
            int n = sClassCount[best], k;

            if (n == FILL_CLASS_TILES && sCounts[list[n - 1]][best] >= sCounts[i][best])
                continue;
            if (n < FILL_CLASS_TILES)
                n++;
            for (k = n - 1; k > 0 && sCounts[list[k - 1]][best] < sCounts[i][best]; k--)
                list[k] = list[k - 1];
            list[k] = (u16)i;
            sClassCount[best] = (u8)n;
        }
    }
    // A distance's rarer tiles, under a quarter of its commonest, are left out: a floor's
    // light piece or a pipe's end that happens to sit at that distance.
    for (depth = 1; depth < FILL_DEPTHS; depth++) {
        int n = sClassCount[depth];

        while (n > 1 && sCounts[sClassTile[depth][n - 1]][depth] * 4 < sCounts[sClassTile[depth][0]][depth])
            n--;
        sClassCount[depth] = (u8)n;
    }
}

// The period of a run of tiles from an edge inwards (`step` apart in `data`, `count` of them):
// the smallest p whose first tile repeats p further in, 1 when none does.
static int EdgePeriod(const u16 *data, int step, int count)
{
    int p;

    if (count > FILL_WINDOW)
        count = FILL_WINDOW;
    for (p = 1; p <= FILL_PERIOD_MAX && p < count; p++)
        if (data[0] == data[p * step])
            return p;
    return 1;
}

static int Wrap(int value, int period)
{
    value %= period;
    return value < 0 ? value + period : value;
}

// Step 2: the tile at (column, row) by repeating the edges of the part used (up and down first,
// with the period of the column nearest; then to the sides, with the period of that row).
static u16 RepeatTile(const struct FillLayer *f, const u16 *data, int column, int row)
{
    int w = f->width;

    if (row < f->y0 || row >= f->y1) {
        int c = column < f->x0 ? f->x0 : column >= f->x1 ? f->x1 - 1 : column;
        int n = f->y1 - f->y0, p;

        if (row < f->y0) {
            p = EdgePeriod(&data[f->y0 * w + c], w, n);
            row = f->y0 + Wrap(row - f->y0, p);
        } else {
            p = EdgePeriod(&data[(f->y1 - 1) * w + c], -w, n);
            row = f->y1 - 1 - Wrap(f->y1 - 1 - row, p);
        }
    }
    if (column < f->x0 || column >= f->x1) {
        int n = f->x1 - f->x0, p;

        if (column < f->x0) {
            p = EdgePeriod(&data[row * w + f->x0], 1, n);
            column = f->x0 + Wrap(column - f->x0, p);
        } else {
            p = EdgePeriod(&data[row * w + f->x1 - 1], -1, n);
            column = f->x1 - 1 - Wrap(f->x1 - 1 - column, p);
        }
    }
    return data[row * w + column];
}

static int InsidePart(const struct FillLayer *f, int column, int row)
{
    return column >= f->x0 && column < f->x1 && row >= f->y0 && row < f->y1;
}

static void FillPrepare(int layer, const u16 *data, int width, int height)
{
    struct FillLayer *f = &sFill[layer];
    int x0, x1, y0, y1, c, r, grew, gw, gh;
    u8 *distance;

    if (f->data == (uintptr_t)data && f->width == width && f->height == height &&
        f->bounds[0] == gRoomCameraBounds[0] && f->bounds[1] == gRoomCameraBounds[1] &&
        f->bounds[2] == gRoomCameraBounds[2] && f->bounds[3] == gRoomCameraBounds[3])
        return;
    free(f->grid);
    f->grid = NULL;
    f->data = (uintptr_t)data;
    f->width = width;
    f->height = height;
    for (c = 0; c < 4; c++)
        f->bounds[c] = gRoomCameraBounds[c];
    // Step 1. The part the GBA's camera may show, in metatiles (view.c's ShownRoom), for a layer
    // the size of the room's main one; a layer of another size is used whole.
    x0 = 0, x1 = width, y0 = 0, y1 = height;
    if (width == gBackgroundInfo.bg1Width && height == gBackgroundInfo.bg1Height) {
        x0 = gRoomCameraBounds[1] >> 6;
        x1 = (width * 64 - gRoomCameraBounds[0] + 63) >> 6;
        y0 = gRoomCameraBounds[2] >> 6;
        y1 = (height * 64 - gRoomCameraBounds[3] + 63) >> 6;
        if (x0 < 0 || x1 > width || x0 >= x1)
            x0 = 0, x1 = width;
        if (y0 < 0 || y1 > height || y0 >= y1)
            y0 = 0, y1 = height;
    }
    if (layer == 1)
        LearnWallLayers(data, width, height);
    else
        memset(sInside, 0, sizeof(sInside));
    memset(sSeen, 0, sizeof(sSeen));
    for (r = y0; r < y1; r++)
        for (c = x0; c < x1; c++)
            SetFlag(sSeen, data[r * width + c]);
    do {
        grew = 0;
        if (x0 > 0 && ColumnUsable(data, width, x0 - 1, y0, y1))
            x0--, grew = 1;
        if (x1 < width && ColumnUsable(data, width, x1, y0, y1))
            x1++, grew = 1;
        if (y0 > 0 && RowUsable(data, width, y0 - 1, x0, x1))
            y0--, grew = 1;
        if (y1 < height && RowUsable(data, width, y1, x0, x1))
            y1++, grew = 1;
    } while (grew);
    f->x0 = x0, f->x1 = x1, f->y0 = y0, f->y1 = y1;

    // Step 2 into the grid.
    gw = width + 2 * FILL_MARGIN_X;
    gh = height + 2 * FILL_MARGIN_Y;
    if ((unsigned)gw * (unsigned)gh > FILL_MAX_CELLS)
        return;
    f->grid = malloc((size_t)gw * gh * sizeof(u16));
    if (f->grid == NULL)
        return;
    f->gridWidth = gw;
    f->gridHeight = gh;
    for (r = 0; r < gh; r++)
        for (c = 0; c < gw; c++) {
            int column = c - FILL_MARGIN_X, row = r - FILL_MARGIN_Y;

            f->grid[r * gw + c] = InsidePart(f, column, row) ? data[row * width + column]
                                                             : RepeatTile(f, data, column, row);
        }
    // Step 3: the main layer's walls made in step 2 take the tiles of their depth.
    if (layer != 1)
        return;
    distance = malloc((size_t)gw * gh);
    if (distance == NULL)
        return;
    Distances(f->grid, gw, gh, distance, FILL_DEPTHS);
    for (r = 0; r < gh; r++)
        for (c = 0; c < gw; c++) {
            int column = c - FILL_MARGIN_X, row = r - FILL_MARGIN_Y, depth, n;

            depth = distance[r * gw + c];
            // Only a wall's inside: edges, floors, pipes and the like keep their repeat.
            if (depth < 2 || InsidePart(f, column, row) || !Flag(sInside, f->grid[r * gw + c]))
                continue;
            // The tiles of that distance, or of the nearest one deeper, then shallower.
            for (n = depth - 1; n < FILL_DEPTHS && sClassCount[n] == 0; n++)
                ;
            if (n == FILL_DEPTHS)
                for (n = depth - 1; n > 0 && sClassCount[n] == 0; n--)
                    ;
            if (sClassCount[n] == 0)
                continue;
            {
                // Picked by position, the most frequent tile of the distance more often.
                unsigned hash = (unsigned)(column * 73856093) ^ (unsigned)(row * 19349663);
                unsigned pick = (hash >> 7) % (unsigned)(sClassCount[n] + 1);

                f->grid[r * gw + c] = sClassTile[n][pick >= sClassCount[n] ? 0 : pick];
            }
        }
    free(distance);
}

// The continued map's tile at (column, row): the grid's, or the repeat when it has none there.
static u16 FillTile(const struct FillLayer *f, const u16 *data, int column, int row)
{
    int c = column + FILL_MARGIN_X, r = row + FILL_MARGIN_Y;

    if (f->grid && c >= 0 && c < f->gridWidth && r >= 0 && r < f->gridHeight)
        return f->grid[r * f->gridWidth + c];
    return RepeatTile(f, data, column, row);
}

static void WriteTile(int layer, const u16 *top, u16 tile, int column, int row)
{
    volatile u16 *map = (volatile u16 *)GbaHostAddress(0x06000000u + ((u32)layer << 12));
    const u16 *tiles = &top[tile * 4];
    volatile u16 *cell;

    if (column & 16)
        map += 0x400;
    cell = map + (row & (MAP_ROWS - 1)) * 64 + (column & 15) * 2;
    cell[0] = tiles[0];
    cell[1] = tiles[1];
    cell[0x20] = tiles[2];
    cell[0x21] = tiles[3];
}

static void WriteArea(int layer, int column, int columns, int row, int rows)
{
    int width, height, c, r, dx, dy, fill;
    const u16 *data = LayerData(layer, &width, &height);
    const u16 *top = GP(gBackgroundTileTables.top);

    if (data == NULL || top == NULL || width <= 0 || height <= 0)
        return;
    PortViewFillOffset(&dx, &dy);
    fill = dx != 0 || dy != 0;
    if (fill)
        FillPrepare(layer, data, width, height);
    for (r = row; r < row + rows; r++) {
        if (!fill && (r < 0 || r >= height))
            continue;
        for (c = column; c < column + columns; c++) {
            // Inside the part used the room's own map, which the game keeps current.
            if (c >= 0 && c < width && r >= 0 && r < height && (!fill || InsidePart(&sFill[layer], c, r)))
                WriteMetatile(layer, data, width, top, c, r);
            else if (fill)
                WriteTile(layer, top, FillTile(&sFill[layer], data, c, r), c, r);
        }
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
        {
            // The view's top-left on the layer's map: past the room's when it is filled.
            int dx, dy;

            PortViewFillOffset(&dx, &dy);
            column = ((int)*kPositions[layer].x - dx * 4) >> 6;
            row = ((int)*kPositions[layer].y - dy * 4) >> 6;
        }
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

    for (layer = 0; layer < LAYERS; layer++) {
        sLayers[layer].valid = 0;
        sFill[layer].data = 0;
    }
}

void PortWideRoomStateReset(void)
{
    unsigned int i;

    for (i = 0; i < LAYERS; i++) {
        sLayers[i].valid = 0;
        sFill[i].data = 0;
    }
}
