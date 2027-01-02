/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The field scene (runtime/module.h, docs/SCENE.md): the map, its tile
 * layers, cell properties, camera and objects, read from WRAM at the frame
 * edge for the engine's 3D renderer; the world map's is world_scene.c. Linked into the game module (the
 * ct_game_scene export) and into the static programs. Reads only. */
#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "module.h"
#include "shapes.h"
#include "sprites.h"

int ct_game_scene(ct_scene *out);
int ct_game_pose(int obj, ct_scene_pose *out, uint8_t *rgba, int max);
int ct_world_scene(ct_scene *out);   /* world_scene.c */

/* WRAM offsets (bank $7E unless noted; docs/SCENE.md A0). */
enum {
    NMI_VECTOR = 0x0500,         /* JML here: the running main loop's NMI handler */
    LOCATION = 0x0100,           /* u16, 9 bits */
    LEADER = 0x0197,             /* 2 * slot, $80 none */
    L1_W = 0x0BCB, L1_H = 0x0BCD, L2_W = 0x0BCF, L2_H = 0x0BD1, L3_W = 0x0BD3, L3_H = 0x0BD5,
    L3_ON = 0x0BCA,              /* bit 0 */
    CAM_TX = 0x1D0A, CAM_TY = 0x1D0E,   /* camera left / top, 8 px units */
    AREA = 0x1D1A,               /* the camera's limits, cells: left, right, top, bottom (inclusive) */
    BG1_HOFS = 0x1D87, BG1_VOFS = 0x1D89,
    GRID = 0x3000,               /* rows of 256: L1 +$00, L2 +$40, L3 +$80, props +$C0 */
    PROPS = 0x7000,              /* rows of 256: A +$00, B +$40, exits +$80, zones +$C0 */
    META12 = 0xB000,             /* 512 x 4 tilemap words: L1 and L2 metatiles */
    META3 = 0xC000,              /* 256 x 4: L3 metatiles */
    OBJ_COUNT = 0x12000,         /* $7F2000 */
    OBJ_TYPE = 0x1100, OBJ_X = 0x1800, OBJ_Y = 0x1880, OBJ_FACING = 0x1600,
    OBJ_ACTIVE = 0x0F00, OBJ_SLOT_TILE = 0x0D00,
    OBJ_PRIO = 0x0C00,           /* OAM priority bits: top half, + 1 bottom half */
    OBJ_ANIM_ID = 0x1680, OBJ_ANIM_STEP = 0x1681, OBJ_ANIM_TIMER = 0x1601, OBJ_ANIM_MODE = 0x1780,
    OBJ_PALETTE = 0x1400, OBJ_PAL_SLOT = 0x0F81,
    OBJ_DRAWN = 0x1A81,          /* 0 or bit 7: hidden by its script */
};
/* The field loop's NMI handler (JML $C0EA63) is installed while it runs;
   battles, menus, the world map and the title install their own. */
static const uint8_t field_nmi[4] = {0x5C, 0x63, 0xEA, 0xC0};
static const uint8_t battle_nmi[4] = {0x5C, 0x7C, 0xE7, 0xD1};

/* BG character bases while the field runs ($210B = $11, $210C = $05). */
enum { CHR_BG12 = 0x1000, CHR_BG3 = 0x5000 };

static uint16_t tiles[CT_SCENE_LAYERS][CT_SCENE_STRIDE * 2 * CT_SCENE_MAX_CELLS];
static int deck_map;
static char shapes[2][CT_SCENE_STRIDE * 2 * CT_SCENE_MAX_CELLS];
static int have_shapes;
enum { BG3_HOFS = 0x1D8F, BG3_VOFS = 0x1D91 };   /* as BG1_HOFS (docs/SCENE.md A0.5) */
static ct_scene_cell cells[CT_SCENE_MAX_CELLS * CT_SCENE_MAX_CELLS];
static uint64_t last_hash;
static uint32_t generation;
static unsigned here;            /* the place on the screen (place_shown) */
/* The object slot of each object[] entry of the last field scene (poses). */
static int8_t slot_of[CT_SCENE_MAX_OBJECTS];
static int n_slots;
static int16_t whole_step[CT_SCENE_MAX_OBJECTS];   /* drawn whole (whole_objects): at which step of its animation; -1: as its OAM shows */

static unsigned u16at(const uint8_t *w, unsigned a) { return w[a] | w[a + 1] << 8; }

static uint64_t fnv(uint64_t h, const uint8_t *p, size_t n)
{
    for (size_t k = 0; k < n; k++)
        h = (h ^ p[k]) * 0x100000001B3ull;
    return h;
}

static uint8_t cell_class(unsigned c)
{
    if (c == 0)
        return CT_CELL_FLOOR;
    if (c == 1)
        return CT_CELL_SOLID;
    if (c <= 0x15)
        return CT_CELL_WALLISH;   /* shaped: corners and diagonals */
    if (c == 0x16 || c == 0x17)
        return CT_CELL_STAIRS;    /* up to the right, up to the left */
    return CT_CELL_UNKNOWN;
}

/* Expand the metatile grids into 8x8 tilemaps and decode the cells. */
/* The metatiles that show something giving light, by tileset: the flame's
   middle in it (px), how far it reaches, whether it flickers. */
static const struct {
    uint8_t tileset;
    uint16_t meta;
    int8_t x, y;
    uint8_t reach, flicker, kind, half;
} lamp_tiles[] = {
#define FIRE 1, CT_LAMP_FIRE
#define CANDLES 1, CT_LAMP_CANDLES
#define GLOW 0, CT_LAMP_GLOW
#define PIT 1, CT_LAMP_PIT
#define LIGHT 0, CT_LAMP_LIGHT
    {0x02, 0x010, 8, 12, 80, CANDLES},                           /* an oil lamp in its niche */
    {0x05, 0x133, 8, 14, 120, FIRE},                             /* a hearth */
    {0x05, 0x19D, 8, 0, 80, FIRE},   {0x04, 0x16E, 8, 6, 80, FIRE},   /* a stove */
    {0x04, 0x192, 8, 6, 100, FIRE},                              /* torches */
    {0x04, 0x002, 8, 8, 72, FIRE},   {0x04, 0x04E, 11, -4, 72, FIRE}, {0x04, 0x068, 3, -4, 72, FIRE},   /* blue fires */
    {0x0C, 0x100, 8, 8, 100, FIRE},  {0x0C, 0x120, 8, 8, 100, FIRE},  {0x0C, 0x140, 8, 8, 100, FIRE},
    {0x2C, 0x14A, 8, 6, 100, FIRE},  {0x2C, 0x156, 15, 8, 130, FIRE}, {0x2C, 0x146, 15, 8, 130, FIRE},
    {0x1B, 0x007, 8, 12, 110, FIRE},
    {0x0C, 0x109, 0, 8, 110, FIRE},                              /* fires */
    {0x03, 0x1BF, 16, 14, 140, FIRE, 12},  {0x1B, 0x11B, 2, 3, 140, FIRE},  {0x1B, 0x10B, 2, 8, 140, FIRE},
    {0x21, 0x0EE, 14, 8, 80, FIRE},  {0x21, 0x0EF, 2, 8, 80, FIRE},  {0x21, 0x1C3, 8, 8, 100, FIRE},
    {0x23, 0x172, 8, 8, 150, FIRE},
    {0x23, 0x051, 8, 8, 150, CANDLES}, {0x23, 0x0D4, 8, 9, 150, CANDLES},   /* candle stands, wall torches */
    {0x23, 0x085, 8, 4, 80, FIRE},                               /* the fire in a statue */
    {0x23, 0x165, 8, 10, 110, FIRE}, {0x23, 0x185, 8, 2, 110, FIRE},  {0x23, 0x177, 0, 4, 110, FIRE},
    {0x0F, 0x15A, 9, 9, 120, PIT},  {0x0F, 0x170, 8, 10, 90, FIRE},  {0x0F, 0x1AB, 0, 12, 80, LIGHT},
    {0x32, 0x051, 8, 9, 80, CANDLES},                            /* candles */
    {0x21, 0x125, 14, 12, 44, LIGHT},                            /* lit windows, lamps */
    {0x0B, 0x0F5, 14, 8, 60, GLOW},
    {0x2A, 0x166, 8, 12, 40, GLOW},  {0x2A, 0x062, 8, 12, 40, GLOW},  {0x1F, 0x1FE, 8, 4, 56, GLOW},
    {0x09, 0x0D6, 8, 8, 44, GLOW},
#undef FIRE
#undef CANDLES
#undef GLOW
#undef PIT
#undef LIGHT
};
static ct_scene_lamp lamps[CT_SCENE_MAX_LAMPS];
static unsigned n_lamps;

/* Where layer l (0, 1) has what it shows at cell (x, y): one smaller than the
   map repeats, as on the console. Past its end is what an earlier map left. */
static unsigned grid_at(const uint8_t *w, int l, unsigned x, unsigned y)
{
    unsigned lw = w[l ? L2_W : L1_W], lh = w[l ? L2_H : L1_H];
    return GRID + (lh ? y % lh : y) * 256 + (lw ? x % lw : x);
}

static unsigned metatile_at(const uint8_t *w, int l, unsigned x, unsigned y)
{
    unsigned g = grid_at(w, l, x, y);
    return w[g + 0x40 * (unsigned)l] | ((w[g + 0xC0] >> l) & 1) << 8;
}

static void find_lamps(const uint8_t *w, int tileset, unsigned mw, unsigned mh)
{
    n_lamps = 0;
    for (unsigned y = 0; y < mh; y++)
        for (unsigned x = 0; x < mw; x++)
            for (int l = 0; l < 2; l++) {
                unsigned m = metatile_at(w, l, x, y);
                for (size_t k = 0; k < sizeof lamp_tiles / sizeof *lamp_tiles; k++) {
                    if (lamp_tiles[k].tileset != tileset || lamp_tiles[k].meta != m)
                        continue;
                    int px = (int)(16 * x) + lamp_tiles[k].x, py = (int)(16 * y) + lamp_tiles[k].y;
                    unsigned j = 0;   /* one drawn of several tiles is one light */
                    while (j < n_lamps && (abs(lamps[j].x - px) > 12 || abs(lamps[j].y - py) > 12))
                        j++;
                    if (j == n_lamps && n_lamps < CT_SCENE_MAX_LAMPS)
                        lamps[n_lamps++] = (ct_scene_lamp){(int16_t)px, (int16_t)py, (uint8_t)l,
                                                           lamp_tiles[k].reach, lamp_tiles[k].flicker, lamp_tiles[k].kind, lamp_tiles[k].half};
                }
            }
}

static uint8_t mood_of(int tileset)
{
    static const uint8_t moods[64] = {
        [0x00] = CT_MOOD_DAY, [0x01] = CT_MOOD_DAY, [0x08] = CT_MOOD_DAY, [0x0E] = CT_MOOD_DAY,
        [0x14] = CT_MOOD_DAY, [0x15] = CT_MOOD_DAY, [0x16] = CT_MOOD_DAY, [0x1B] = CT_MOOD_DAY,
        [0x28] = CT_MOOD_DAY, [0x2D] = CT_MOOD_DAY, [0x2F] = CT_MOOD_DAY,
        [0x03] = CT_MOOD_NIGHT, [0x07] = CT_MOOD_NIGHT, [0x0D] = CT_MOOD_NIGHT, [0x1E] = CT_MOOD_NIGHT,
        [0x02] = CT_MOOD_HOME, [0x05] = CT_MOOD_HOME, [0x32] = CT_MOOD_HOME,
        [0x04] = CT_MOOD_STONE, [0x0B] = CT_MOOD_STONE, [0x2C] = CT_MOOD_STONE,
        [0x0C] = CT_MOOD_CAVE, [0x23] = CT_MOOD_GLOOM,
        [0x18] = CT_MOOD_MACHINE, [0x19] = CT_MOOD_MACHINE, [0x1F] = CT_MOOD_MACHINE,
        [0x20] = CT_MOOD_MACHINE, [0x2A] = CT_MOOD_MACHINE,
        [0x0F] = CT_MOOD_HOT, [0x21] = CT_MOOD_HOT,
    };
    return tileset < 64 ? moods[tileset] : CT_MOOD_PLAIN;
}

/* Who else lives there, by tileset (module.h: pictures only). */
static uint32_t life_of(int tileset)
{
    static const uint32_t life[64] = {
        [0x00] = CT_LIFE_FLOCKS | CT_LIFE_BIRDS, [0x01] = CT_LIFE_FLOCKS | CT_LIFE_BIRDS | CT_LIFE_BUTTERFLIES,
        [0x02] = CT_LIFE_DUST, [0x05] = CT_LIFE_DUST, [0x32] = CT_LIFE_DUST,
        [0x03] = CT_LIFE_FIREFLIES | CT_LIFE_LEAVES | CT_LIFE_WOODS,
        [0x06] = CT_LIFE_STEAM | CT_LIFE_FUMES, [0x18] = CT_LIFE_STEAM, [0x19] = CT_LIFE_STEAM, [0x1F] = CT_LIFE_STEAM,
        [0x20] = CT_LIFE_STEAM, [0x2A] = CT_LIFE_STEAM, [0x2B] = CT_LIFE_STEAM, [0x08] = CT_LIFE_COLD, [0x2F] = CT_LIFE_COLD,
        [0x2C] = CT_LIFE_FUMES,
        [0x04] = CT_LIFE_DUST | CT_LIFE_SPIDERS, [0x24] = CT_LIFE_DUST | CT_LIFE_SPIDERS,
        [0x09] = CT_LIFE_DUST | CT_LIFE_STEAM | CT_LIFE_CRAWLERS,
        [0x0B] = CT_LIFE_DUST | CT_LIFE_WISPS | CT_LIFE_SPIDERS | CT_LIFE_BATS | CT_LIFE_MICE,
        [0x0C] = CT_LIFE_BATS | CT_LIFE_DRIPS | CT_LIFE_CRAWLERS | CT_LIFE_SPORES,
        [0x0D] = CT_LIFE_FLOCKS,
        [0x0E] = CT_LIFE_HUMID | CT_LIFE_BUTTERFLIES | CT_LIFE_LEAVES | CT_LIFE_PTEROS | CT_LIFE_FISH,
        [0x0F] = CT_LIFE_ASH | CT_LIFE_BATS,
        [0x13] = CT_LIFE_MICE | CT_LIFE_DRIPS | CT_LIFE_SPIDERS | CT_LIFE_SPORES,
        [0x14] = CT_LIFE_FLOCKS | CT_LIFE_BIRDS | CT_LIFE_BUTTERFLIES | CT_LIFE_RED_LEAVES | CT_LIFE_FISH,
        [0x16] = CT_LIFE_FLOCKS | CT_LIFE_BUTTERFLIES, [0x1B] = CT_LIFE_HUMID | CT_LIFE_FIREFLIES | CT_LIFE_BATS,
        [0x1E] = CT_LIFE_BATS | CT_LIFE_STORM,
        [0x21] = CT_LIFE_SPIDERS | CT_LIFE_MICE | CT_LIFE_DRIPS,
        [0x23] = CT_LIFE_FUMES | CT_LIFE_WISPS | CT_LIFE_SPIDERS | CT_LIFE_BATS, [0x28] = CT_LIFE_FLOCKS, [0x2D] = CT_LIFE_FLOCKS,
    };
    return tileset < 64 ? life[tileset] : 0;
}

/* What grows, lies and crawls on its floor. */
static void grounds_of(int tileset, ct_scene *out)
{
    enum { TUFT = CT_FLORA_TUFTS, BLOOM = CT_FLORA_FLOWERS, FERN = CT_FLORA_FERNS, SHROOM = CT_FLORA_SHROOMS, CAPS = CT_FLORA_GLOWCAPS,
           LEAF = CT_FLORA_LITTER, STONE = CT_FLORA_PEBBLES, RUBBLE = CT_FLORA_RUBBLE, BONE = CT_FLORA_BONES,
           SCORP = CT_WILD_SCORPIONS, RAT = CT_WILD_RATS, SLIME = CT_WILD_SLIMES, BOT = CT_WILD_BOTS, LIZ = CT_WILD_LIZARDS,
           FROG = CT_WILD_FROGS, FLIT = CT_WILD_DRAGONFLIES, ROACH = CT_WILD_ROACHES, SPID = CT_WILD_SPIDERS,
           HARE = CT_WILD_HARES, FOX = CT_WILD_FOXES, OWL = CT_WILD_OWLS,
           ANT = CT_WILD_ANTS, GRUB = CT_WILD_GRUBS, GNAT = CT_WILD_GNATS };
    static const struct { uint32_t flora, wild; } of[64] = {
        [0x00] = {TUFT, ANT}, [0x01] = {TUFT | BLOOM | STONE, LIZ | ANT},
        [0x03] = {TUFT | FERN | SHROOM | LEAF, HARE | FOX | OWL | FROG | ANT | GRUB | GNAT},
        [0x06] = {0, BOT}, [0x07] = {STONE | BONE, SCORP | LIZ | ROACH}, [0x08] = {STONE, HARE | FOX},
        [0x09] = {RUBBLE, BOT | ROACH}, [0x0B] = {RUBBLE | BONE, RAT | ROACH | OWL | SPID},
        [0x0C] = {STONE | CAPS | BONE | CT_FLORA_ROOTS | CT_FLORA_STORY, SPID | SLIME | ROACH | RAT | GRUB}, [0x0D] = {TUFT | BLOOM | STONE, FROG | FLIT | ANT},
        [0x0E] = {TUFT | FERN | BLOOM | LEAF | STONE, FROG | FLIT | LIZ | ROACH | SCORP | ANT | GRUB | GNAT},
        [0x0F] = {STONE | BONE, SCORP | LIZ | ROACH}, [0x13] = {STONE | SHROOM | BONE | CT_FLORA_ROOTS, SPID | ROACH | RAT | ANT | GRUB},
        [0x14] = {TUFT | BLOOM | LEAF | STONE, HARE | FOX | FROG | FLIT | LIZ | ANT | GRUB}, [0x15] = {TUFT | BLOOM | LEAF, HARE | ANT},
        [0x16] = {TUFT | BLOOM | STONE, LIZ}, [0x18] = {0, BOT}, [0x19] = {0, BOT},
        [0x1B] = {TUFT | FERN | BLOOM | LEAF | STONE, HARE | OWL | LIZ | FROG | ANT | GNAT}, [0x1F] = {RUBBLE, BOT | ROACH},
        [0x21] = {RUBBLE | BONE, RAT | ROACH | SLIME | SPID | GRUB}, [0x23] = {RUBBLE | BONE, RAT | SPID | OWL},
        [0x25] = {0, RAT}, [0x2A] = {0, BOT}, [0x2B] = {0, BOT}, [0x2C] = {RUBBLE | SHROOM, RAT | SLIME | ROACH | SPID | GRUB | GNAT},
    };
    out->flora = tileset < 64 ? of[tileset].flora : 0;
    out->wild = tileset < 64 ? of[tileset].wild : 0;
}

/* Its chests: in each set of tiles that has them one metatile of the front
   layer, closed, and the next one open. */
static ct_scene_chest chests[CT_SCENE_MAX_CHESTS];
static int n_chests;
static void find_chests(const uint8_t *w, int tileset, unsigned mw, unsigned mh)
{
    static const struct { uint8_t set, seam, dark; uint16_t tile; } kinds[] = {
        {0x02, 9, 5, 0x1FE}, {0x03, 8, 4, 0x1FE}, {0x04, 11, 5, 0x1FE}, {0x05, 9, 5, 0x1FE}, {0x06, 8, 5, 0x1FE},
        {0x07, 9, 7, 0x1FE}, {0x08, 9, 5, 0x1FE}, {0x09, 9, 6, 0x1FE}, {0x0B, 10, 6, 0x1FE}, {0x0C, 8, 5, 0x1E0},
        {0x0E, 10, 7, 0x1FE}, {0x12, 8, 7, 0x1FE}, {0x14, 9, 8, 0x1FE}, {0x16, 9, 8, 0x1FE}, {0x19, 11, 5, 0x1FE},
        {0x21, 9, 4, 0x1FE}, {0x23, 10, 8, 0x1FE},
    };
    n_chests = 0;
    for (unsigned k = 0; k < sizeof kinds / sizeof *kinds; k++) {
        if (kinds[k].set != tileset)
            continue;
        for (unsigned y = 0; y < mh; y++)
            for (unsigned x = 0; x < mw && n_chests < CT_SCENE_MAX_CHESTS; x++) {
                unsigned m = metatile_at(w, 0, x, y);
                if ((m & ~1u) != kinds[k].tile)
                    continue;
                ct_scene_chest *c = &chests[n_chests++];
                *c = (ct_scene_chest){(int16_t)(16 * x), (int16_t)(16 * y), m & 1, kinds[k].seam, kinds[k].dark, {0}, {0}};
                for (int q = 0; q < 4; q++) {
                    c->pic[q] = (uint16_t)u16at(w, META12 + m * 8 + 2 * (unsigned)q);
                    c->shut[q] = (uint16_t)u16at(w, META12 + (m & ~1u) * 8 + 2 * (unsigned)q);
                }
            }
    }
}

/* The factories' works seen from above, through the mesh of a floor: drawn
   with what elsewhere is the front of a machine. */
static int under_mesh(const uint8_t *w, int tileset, unsigned x, unsigned y)
{
    unsigned f = metatile_at(w, 0, x, y), b = metatile_at(w, 1, x, y);
    if (tileset != 0x09 || (f != 0x0D0 && f != 0x0D4) ||
        !(b == 0x121 || b == 0x122 || b == 0x131 || b == 0x132 || b == 0x0DE || b == 0x0EE || b == 0x0EF))
        return 0;
    for (unsigned k = 1; k <= 2 && k <= y; k++) {   /* (the machine itself: its window is over it) */
        unsigned m = metatile_at(w, 1, x, y - k);
        if ((m >= 0x110 && m <= 0x113) || (m >= 0x153 && m <= 0x165))
            return 0;
    }
    return 1;
}

/* The flying palace's decks hang before its wall, which goes on down under
   them: from the first row of a deck on, in each column. */
static int over_shaft(const uint8_t *w, int tileset, unsigned x, unsigned y)
{
    if (tileset != 0x33 || !deck_map)
        return 0;
    for (unsigned k = 0; k <= y; k++) {
        unsigned m = metatile_at(w, 0, x, k);
        if (m && m != 0x08B)
            return 1;
    }
    return 0;
}

/* The hall of the queen ($14B-$14E, two pictures side by side): its throne is
   drawn on both layers, a sky outside its windows and far below its floor.
   What a cell shows there: nothing (-1), or the metatile of layer l. */
static int queens_hall(const uint8_t *w, int l, unsigned x, unsigned y, int *below)
{
    int m = (int)metatile_at(w, l, x, y), back = (int)metatile_at(w, 1, x, y);
    int throne = y >= 4 && y <= 5 && ((back & 0x1EF) >= 0x1C1 && (back & 0x1EF) <= 0x1C4);
    *below = l && y >= 11 && ((m >= 0x11F && m < 0x190) || !m);
    if (y >= 18 || (l && y < 10 && ((x + 1) & 15) <= 1))   /* (pieces kept for later; what the corner pillars hide) */
        return -1;
    return throne ? (l ? -1 : back) : m;
}

/* The statues of the palace under the sea, five cells from foot to head (1),
   and the ring on top (2; its far edge: 3). */
static int statue(const uint8_t *w, int tileset, unsigned x, unsigned y)
{
    for (int l = 0; l < 2 && tileset == 0x19; l++) {
        unsigned m = metatile_at(w, l, x, y), row = m >> 4, col = m & 15;
        if (row >= 2 && row <= 6 && ((col >= 7 && col <= 10) || (row >= 3 && row <= 5 && col >= 2 && col <= 5)))
            return 1;
        if (row <= 1 && ((col >= 2 && col <= 5) || (col >= 7 && col <= 10)))
            return row ? 2 : 3;
    }
    return 0;
}

static void build(const uint8_t *w, unsigned mw, unsigned mh)
{
    memset(tiles, 0, sizeof tiles);
    memset(cells, 0, sizeof cells);
    /* The location's record (docs/SCENE.md A0.1): byte 1 is its tileset. */
    int tileset = bus_rom()[0x360000 + 14 * (here) + 1];
    have_shapes = ct_shapes_of(tileset, 0) != NULL;
    find_lamps(w, tileset, mw, mh);
    find_chests(w, tileset, mw, mh);
    deck_map = here == 0x063 || here == 0x064 || here == 0x065 || (here >= 0x1A0 && here <= 0x1A2);
    for (unsigned y = 0; y < mh; y++)
        for (unsigned x = 0; x < mw; x++) {
            unsigned g = GRID + y * 256 + x, pb = w[g + 0xC0];
            unsigned over = 0, goo = 0, hot = 0;
            for (int l = 0; l < CT_SCENE_LAYERS; l++) {
                unsigned base;
                if (l < 2)   /* L1, L2: 9-bit index, bit 8 in the property byte */
                    base = META12 + metatile_at(w, l, x, y) * 8;
                else
                    base = META3 + w[g + 0x80] * 8;
                uint16_t *t = &tiles[l][(2 * y) * CT_SCENE_STRIDE + 2 * x];
                int under = 0, hall = l < 2 && tileset == 0x11 ? queens_hall(w, l, x, y, &under) : 0;
                if (hall)   /* (metatile 0 is empty) */
                    base = META12 + (hall > 0 ? (unsigned)hall * 8 : 0);
                if (l < 2 && have_shapes) {
                    unsigned m = hall > 0 ? (unsigned)hall : metatile_at(w, l, x, y);
                    const char *r = ct_shapes_of(tileset, (int)(m >> 4)) + 2 * (m & 15);
                    char *sh = &shapes[l][(2 * y) * CT_SCENE_STRIDE + 2 * x];
                    sh[0] = sh[1] = r[0];
                    sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = r[1];
                    const char *q4 = ct_shapes_quads(tileset, (int)m);
                    for (int q = 0; q4 && q < 4; q++)
                        sh[(q >> 1) * CT_SCENE_STRIDE + (q & 1)] = q4[q];
                    /* The terraces of the hall with the two dragons run into each
                       other: their faces stay painted. */
                    if (here == 0x0FB && ((m & 0x1CF) == 0x048 || (m & 0x1CF) == 0x04A || (m & 0x1CF) == 0x04B || (m & 0x1CF) == 0x049) && m >= 0x058)
                        sh[0] = sh[1] = sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = CT_SHAPE_FLOOR;
                    if (here == 0x13D && !l && (m == 0x070 || m == 0x073 || m == 0x080 || m == 0x083))   /* (outlines in the dark there) */
                        sh[0] = sh[1] = sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = CT_SHAPE_FLOOR;
                    if (l && under_mesh(w, tileset, x, y))
                        sh[0] = sh[1] = sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = CT_SHAPE_FLOOR;
                    /* A barrel whose head another hides is no whole one to turn. */
                    if (!l && ((m == 0x1D5 && (tileset == 0x02 || tileset == 0x05)) || (m == 0x1EC && tileset == 0x04)) &&
                        (!y || metatile_at(w, 0, x, y - 1) != m - 0x10))
                        sh[0] = sh[1] = sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = CT_SHAPE_CUTOUT;
                    if (under)
                        sh[0] = sh[1] = sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = CT_SHAPE_BELOW;
                    if (over_shaft(w, tileset, x, y))   /* (the deck itself is level) */
                        sh[0] = sh[1] = sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = l ? CT_SHAPE_BELOW : CT_SHAPE_FLOOR;
                }
                for (int q = 0; q < 4; q++) {   /* TL TR BL BR */
                    /* (The dark niche over a fridge: the planks of the wall behind.) */
                    int niche = have_shapes && tileset == 0x02 && l == 1 && q < 2 && metatile_at(w, 1, x, y) == 0x1AF;
                    uint16_t e = (uint16_t)u16at(w, (niche ? META12 + 0x032 * 8 : base) + 2 * q);
                    t[(q >> 1) * CT_SCENE_STRIDE + (q & 1)] = e;
                    if (l < 2 && (e & 0x2000))
                        over = 1;
                    /* the factories' acid: four rows of four tiles */
                    hot += tileset == 0x29 && (l == 1 ? (e >> 10 & 7) == 3 : l == 0 && metatile_at(w, 0, x, y) != 0 ? 16 : 0);   /* lava, bare */
                    goo += l == 1 && tileset == 0x06 && (e & 0x30C) == 0x204 && (e >> 4 & 15) - 1u < 4;
                }
            }
            unsigned cls = pb >> 2, a = w[PROPS + y * 256 + x], b = w[PROPS + 0x40 + y * 256 + x];
            ct_scene_cell *c = &cells[y * CT_SCENE_MAX_CELLS + x];
            c->cls = hot == 4 ? CT_CELL_FLAT : cell_class(cls);
            c->raw = (uint8_t)cls;
            c->plane = b & 3;
            int st = statue(w, tileset, x, y);
            c->flags = (over || st > 1 ? CT_CELL_OVERHEAD : 0) | (st == 1 ? CT_CELL_TALL : st == 3 ? CT_CELL_CAP : 0) | (goo > 1 ? CT_CELL_BUBBLES : 0) |
                       ((a & 0x10) || w[PROPS + 0x80 + y * 256 + x] != 0x80 ? CT_CELL_EVENT : 0);
        }
    /* The chief's tent: its pole is lit at the foot alone, and black above,
       as nothing is behind it there. It is a pole all the way up. */
    for (unsigned y = 0; tileset == 0x0F && y < 2 * mh; y++)
        for (unsigned x = 0; x < 2 * mw; x++) {
            uint16_t *t = &tiles[1][y * CT_SCENE_STRIDE + x];
            if (*t != 0x3DA8 && *t != 0x3DA9)
                continue;
            for (unsigned k = 1; k <= y && (t[-(int)k * CT_SCENE_STRIDE] == 0x69D0 || k < 3); k++)
                t[-(int)k * CT_SCENE_STRIDE] = (uint16_t)(*t + (k & 1 ? 0x10 : 0));
        }
}

/* A large sprite (Gato) draws with tiles outside its slot's first group,
   in OAM entries next to its own: those belong to it too, or its parts
   would stand at different depths. An entry no object owns joins the
   object before or after its run of entries when both have the same
   palette and priority and it touches one of the object's pieces. */
static void join_pieces(ct_scene *out)
{
    int own[128], x[128], y[128], size[128];
    for (int e = 0; e < 128; e++) {
        unsigned w0 = out->oam[2 * e], hi = out->oam[0x100 + e / 8] >> (2 * (e % 8));
        own[e] = -1;
        size[e] = out->obj_size[(hi >> 1) & 1];
        x[e] = (int)(w0 & 0xFF) - (hi & 1 ? 256 : 0);
        y[e] = (int)(w0 >> 8);
        if (y[e] >= 224)
            y[e] = y[e] + size[e] > 256 ? y[e] - 256 : 1000;   /* wraps to the top, or hidden */
    }
    for (int k = 0; k < out->n_objects; k++)
        for (int j = 0; j < out->object[k].n_pieces; j++)
            own[out->object[k].piece[j]] = k;
    for (int grew = 1; grew;) {
        grew = 0;
        for (int e = 0; e < 128; e++)
            for (int d = -1; own[e] < 0 && y[e] < 1000 && d <= 1; d += 2) {
                /* the first owned entry that way, over others of its kind */
                int n = e + d;
                while (n >= 0 && n <= 127 && own[n] < 0 && y[n] < 1000 &&
                       !((out->oam[2 * e + 1] ^ out->oam[2 * n + 1]) & 0x3E00))
                    n += d;
                if (n < 0 || n > 127 || own[n] < 0 ||
                    ((out->oam[2 * e + 1] ^ out->oam[2 * n + 1]) & 0x3E00))
                    continue;
                ct_scene_object *ob = &out->object[own[n]];
                int touch = 0;
                for (int j = 0; j < ob->n_pieces && !touch; j++) {
                    int p = ob->piece[j];
                    touch = x[e] <= x[p] + size[p] && x[e] + size[e] >= x[p] &&
                            y[e] <= y[p] + size[p] && y[e] + size[e] >= y[p];
                }
                if (!touch || ob->n_pieces >= CT_SCENE_MAX_PIECES)
                    continue;
                ob->piece[ob->n_pieces++] = (uint8_t)e;
                own[e] = own[n];
                grew = 1;
            }
    }
}

/* The animation of objects the game leaves still because they are far
   from its screen, stepped here as Obj_AnimTickAndQueue ($C0C98A) would. */
static struct { uint8_t anim, mode, step, timer; } far_anim[64];

static int far_step(const uint8_t *w, unsigned i)
{
    unsigned o = 2 * i, anim = w[OBJ_ANIM_ID + o], mode = w[OBJ_ANIM_MODE + o];
    if (w[OBJ_ACTIVE + o] & 0x80) {   /* the game steps it: follow */
        far_anim[i].anim = (uint8_t)anim;
        far_anim[i].mode = (uint8_t)mode;
        far_anim[i].step = w[OBJ_ANIM_STEP + o] == 0xFF ? 0 : w[OBJ_ANIM_STEP + o];
        far_anim[i].timer = w[OBJ_ANIM_TIMER + o];
        return -1;
    }
    if (far_anim[i].anim != anim || far_anim[i].mode != mode) {
        far_anim[i].anim = (uint8_t)anim;
        far_anim[i].mode = (uint8_t)mode;
        far_anim[i].step = 0;
        int t = ct_sprite_step_time((int)i, 0);
        far_anim[i].timer = (uint8_t)(t > 0 ? t : 0);
    } else if (far_anim[i].timer > 1) {
        far_anim[i].timer--;
    } else {
        int t = ct_sprite_step_time((int)i, far_anim[i].step + 1);
        if (t < 0)
            return -1;
        far_anim[i].step = t ? (uint8_t)(far_anim[i].step + 1) : 0;
        if (!t)
            t = ct_sprite_step_time((int)i, 0);
        far_anim[i].timer = (uint8_t)t;
    }
    return far_anim[i].step;
}

/* The things among them that can be made solid. */
static uint8_t form_of(unsigned id)
{
    switch (id) {
    case 0x5A: return CT_FORM_HEAD;
    case 0x5B: return CT_FORM_CHAIN;
    case 0x6E: case 0x7D: case 0xC7: case 0xB5:                         /* an iron ball, two bells, a bomb */
    case 0x98: case 0xE0: case 0xE1: case 0xE2: case 0xE3: return CT_FORM_ROUND;   /* balloons */
    case 0x6C: return CT_FORM_BARREL;
    case 0x60: return CT_FORM_GEM;
    case 0xAC: return CT_FORM_SPIRE;
    case 0x5D: return CT_FORM_SLAB;   /* a gravestone */
    case 0xB7: return CT_FORM_BOX;
    case 0xA7: return CT_FORM_FLAT;
    }
    return CT_FORM_NONE;
}

/* The effects among the NPC sprites (by id, $1101). Smoke, dust, stars that
   fall and the like stay as they are drawn. */
static uint8_t effect_of(const uint8_t *w, unsigned i)
{
    static const uint8_t what[256] = {
        [0x56] = CT_FX_BOLT,        /* lightning about a gate */
        [0xD4] = CT_FX_BOLT,        /* the same in white */
        [0x8F] = CT_FX_BOLT,        /* a golden stroke from the sky */
        [0x8E] = CT_FX_SHINE, [0xC2] = CT_FX_SHINE,   /* blue sparks, a glint */
        [0xA5] = CT_FX_SPARKS,      /* where a falling blade strikes */
        [0xE4] = CT_FX_SHINE, [0xE5] = CT_FX_SHINE, [0xE6] = CT_FX_SHINE,   /* stars that open into rings */
        [0x57] = CT_FX_GATE, [0x58] = CT_FX_GATE_LOW, [0x97] = CT_FX_ORB,
        [0x70] = CT_FX_SHINE, [0x71] = CT_FX_SHINE, [0x79] = CT_FX_SHINE,   /* sparkles */
        [0x7C] = CT_FX_SHINE, [0x7F] = CT_FX_SHINE, [0x88] = CT_FX_SHINE, [0x96] = CT_FX_SHINE,
        [0x82] = CT_FX_SHINE, [0xC3] = CT_FX_SHINE, [0xAC] = CT_FX_SHINE,
        [0xAB] = CT_FX_SHINE, [0xAD] = CT_FX_SHINE, [0xE7] = CT_FX_SHINE,
        [0x72] = CT_FX_FLAME, [0x73] = CT_FX_FIRE,
        [0x74] = CT_FX_BLAST, [0x75] = CT_FX_BLAST_BIG,
        [0x80] = CT_FX_SPLASH, [0x81] = CT_FX_ROCKET_GOLD, [0xD6] = CT_FX_ROCKET,
    };
    return w[OBJ_TYPE + 2 * i] == 4 ? what[w[OBJ_TYPE + 1 + 2 * i]] : CT_FX_NONE;
}

/* Which colors of a machine's picture are its eyes and lamps: the player's own
   by character, a foe by its number. */
static uint16_t eyes_of(int foe, unsigned id)
{
    static const struct { uint8_t foe, id; uint16_t eyes; } who[] = {
        {0, 0x03, 0x0060},
        {1, 0xC0, 0x0060}, {1, 0xF8, 0x0060},
        {1, 0x54, 0x0010}, {1, 0x55, 0x0010}, {1, 0x56, 0x0010},
        {1, 0x89, 0x0080}, {1, 0x8A, 0x0080}, {1, 0x8B, 0x0080},
        {1, 0x07, 0x1000}, {1, 0x80, 0x1C00}, {1, 0xD9, 0x0080}, {1, 0xF4, 0x0030},
    };
    for (size_t k = 0; k < sizeof who / sizeof *who; k++)
        if (who[k].foe == foe && who[k].id == id)
            return who[k].eyes;
    return 0;
}

/* What a character is made of: kind 0 one of the seven, 1 someone of the
   field, 2 an enemy. Enemies of one picture in other colors are the same. */
static uint32_t matter_of(int kind, unsigned id)
{
    static const struct { uint8_t gfx; uint32_t what; } is[] = {
#include "matter.inc"
    };
    uint32_t a = (kind == 2 ? 0x24F600u + 10 * id : kind == 1 ? 0x24F023u + 5 * id : 0x24F000u + 5 * id);
    for (size_t k = 0; k < sizeof is / sizeof *is; k++)
        if (is[k].gfx == bus_rom()[a])
            return is[k].what;
    return 0;
}

/* An object with a picture on the console's screen now. (An empty slot's
   palette address is 0, and so is Crono's.) */
static int shown(const uint8_t *w, unsigned q)
{
    return (w[OBJ_ACTIVE + q] & 0x80) && !(w[OBJ_TYPE + q] & 0x80) && w[OBJ_DRAWN + q] && !(w[OBJ_DRAWN + q] & 0x80);
}
/* The palette object q has its colors in, if it still holds those of object o;
   -1: another's are there. */
static int palette_row(const uint8_t *w, unsigned q, unsigned o)
{
    int row = w[OBJ_PAL_SLOT + q] >> 1 & 7;
    for (unsigned r = 0; r < 128; r += 2)
        if (shown(w, r) && (w[OBJ_PAL_SLOT + r] >> 1 & 7) == row && u16at(w, OBJ_PALETTE + r) != u16at(w, OBJ_PALETTE + o))
            return -1;
    return row;
}

/* The objects the console's screen cuts off or doesn't show (its OAM has
   only what is on it): their whole pictures, from the source graphics.
   The 3D view shows more of the map than the console. */
/* Nothing but the dark between rooms is painted where (x, y) of the map is. */
static int bare_at(const ct_scene *out, int x, int y)
{
    if (x < 0 || y < 0 || x >= 16 * out->map_w || y >= 16 * out->map_h)
        return 1;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = &out->layer[l];
        if (!L->present || !L->tiles || L->bpp != 4)
            continue;
        for (int q = 0; q < 4; q++) {
            uint16_t e = L->tiles[(y / 16 * 2 + (q >> 1)) * CT_SCENE_STRIDE + x / 16 * 2 + (q & 1)];
            for (int v = 0; v < 8; v++) {
                unsigned at = L->chr_base + (e & 0x3FFu) * 16 + (unsigned)v, a = out->vram[at & 0x7FFF], b = out->vram[(at + 8) & 0x7FFF];
                for (int u = 0; u < 8; u++) {
                    unsigned c = (a >> u & 1) | (a >> (u + 8) & 1) << 1 | (b >> u & 1) << 2 | (b >> (u + 8) & 1) << 3;
                    if (c && out->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF] & 0x739C)
                        return 0;
                }
            }
        }
    }
    return 1;
}

/* And that dark lies over the sprites on the console. */
static int dark_before(const ct_scene *out, int x, int y)
{
    for (int l = 0; l < 2 && x >= 0 && y >= 0 && x < 16 * out->map_w && y < 16 * out->map_h; l++)
        if (out->layer[l].present && out->layer[l].tiles && out->layer[l].tiles[(y / 8) * CT_SCENE_STRIDE + x / 8] & 0x2000)
            return 1;
    return 0;
}

static uint32_t waiting[4];   /* OAM entries of those */
static void whole_objects(const uint8_t *w, ct_scene *out)
{
    memset(waiting, 0, sizeof waiting);
    static uint16_t chr[CT_SCENE_MAX_OBJECTS * CT_SCENE_PART_WORDS];
    static uint16_t pal[CT_SCENE_MAX_OBJECTS * 16];
    out->part_chr = chr;
    out->part_pal = pal;
    for (int k = 0; k < out->n_objects; k++) {
        ct_scene_object *ob = &out->object[k];
        unsigned i = (unsigned)slot_of[k], o = 2 * i;
        int step = far_step(w, i);
        whole_step[k] = -1;
        ob->fx = effect_of(w, i);
        ob->fx_step = step >= 0 ? (uint8_t)step : w[OBJ_ANIM_STEP + o];
        if (ob->fx_step == 0xFF)   /* (it wraps) */
            ob->fx_step = 0;
        if (!w[OBJ_DRAWN + o] || (w[OBJ_DRAWN + o] & 0x80))
            continue;
        ct_sprite_info in;
        if (ct_sprite_describe_step((int)i, step, &in))
            continue;
        int x = in.x - in.origin_x - out->camera_x, y = in.y - in.origin_y - out->camera_y;
        /* (Who waits for their turn beside a room, where only the dark is, isn't
           shown: the console doesn't look there, or has that dark before them.) */
        if (k != out->player && have_shapes && ob->fx == CT_FX_NONE && !out->back_tiles && out->map_id != 0x0B0 && out->map_id != 0x1BE && out->vram && out->cgram && bare_at(out, in.x, in.y - 2) &&
            (x + in.w <= 0 || x >= 256 || y + in.h <= 0 || y + in.origin_y >= 232 ||
             dark_before(out, in.x, in.y - 2))) {
            for (int j = 0; j < ob->n_pieces; j++)
                waiting[(ob->piece[j] & 127) / 32] |= 1u << (ob->piece[j] & 31);
            continue;
        }
        if (x >= 0 && y >= 0 && x + in.w <= 256 && y + in.h <= 224)
            continue;   /* all on the console's screen: its OAM entries */
        whole_step[k] = (int16_t)step;
        for (int j = 0; j < in.n_pieces && j < CT_SCENE_MAX_PARTS; j++) {
            unsigned pr = w[OBJ_PRIO + o + !in.piece[j].top] >> 4 & 3;
            ob->part[j].dx = (int8_t)in.piece[j].dx;
            ob->part[j].dy = (int8_t)in.piece[j].dy;
            ob->part[j].prio = (uint8_t)(pr || ob->fx != CT_FX_NONE || (w[OBJ_ACTIVE + o] & 0x80) ? pr : 2);   /* never set: not shown yet
                (but an effect waits there on purpose: the water of a book nobody has opened) */
            for (int t = 0; t < 4; t++)
                ct_sprite_tile((int)i, in.piece[j].tile[t],
                               &chr[k * CT_SCENE_PART_WORDS + (4 * j + t) * 16]);
            ob->n_parts = (uint8_t)(j + 1);
        }
        /* Its colors as they are on the console now, if a palette there
           holds them (they fade, or are tinted), else as in the ROM. */
        int row = palette_row(w, o, o);
        for (unsigned q = 0; q < 128 && row < 0; q += 2)
            if (shown(w, q) && u16at(w, OBJ_PALETTE + q) == u16at(w, OBJ_PALETTE + o))
                row = palette_row(w, q, o);
        for (int c = 0; c < 16; c++)
            pal[k * 16 + c] = row >= 0 && out->cgram ? out->cgram[128 + 16 * row + c]
                                                     : in.palette[c];
    }
}

/* A battle is fought where the field's camera stopped: the map's tiles and
   palettes stay in video memory, but its grids in WRAM are written over, so
   the last field scene is kept for it. The fighters (0-2 the party, 3-10 the
   enemies) have their foot points on the screen in two tables; which OAM
   entries are whose is told by where they are. */
enum { FIGHTERS = 11, FIGHTER_X = 0x1D0C, FIGHTER_Y = 0x1D23, FIGHT_PARTY = 0x2980, FIGHT_FOES = 0xAF02 };
static ct_scene field_scene;
static int have_field, in_battle;

static int piece_box(const ct_scene *out, int e, int *x, int *y)
{
    unsigned hi = out->oam[0x100 + e / 8] >> (2 * (e % 8)), w0 = out->oam[2 * e];
    int size = out->obj_size[(hi >> 1) & 1];
    *x = (int)(w0 & 0xFF) - ((hi & 1) ? 256 : 0);
    *y = (int)(w0 >> 8);
    if (*y >= 224 && *y + size > 256)
        *y -= 256;   /* over the top edge */
    return *y < 224 && *x + size > 0 && (*x || *y) ? size : 0;
}

/* ---- what bursts, strikes and freezes (ct_scene.effect) ---- */
unsigned ct_sprite_px(const ct_scene *s, const uint16_t *vram, int e, int u, int v, unsigned *word, unsigned *bit);
static int piece_box(const ct_scene *out, int e, int *x, int *y);

static void effect(ct_scene *out, int kind, int who, int x, int y, int x2, int y2)
{
    if (out->n_effects == sizeof out->effect / sizeof *out->effect)
        return;
    int k = out->n_effects++;
    out->effect[k].kind = (uint8_t)kind, out->effect[k].who = (uint8_t)who;
    out->effect[k].x = (int16_t)x, out->effect[k].y = (int16_t)y;
    out->effect[k].x2 = (int16_t)x2, out->effect[k].y2 = (int16_t)y2;
}
static void no_effects(ct_scene *out)
{
    out->n_effects = 0;
    memset(out->sprite_gone, 0, sizeof out->sprite_gone);
}

/* The tank on the prison's bridge: its bolts (behind what is in front) and
   its explosions are objects with characters of their own. */
/* Whether all an object shows is lightning: thin strokes, pale blue to white,
   with nothing dark in them, as any person, beast or thing has. */
static int is_lightning(const ct_scene *s, const ct_scene_object *o, int box[4])
{
    int all = 0, pale = 0, blue = 0, edge = 0;
    box[0] = box[1] = 999, box[2] = box[3] = -999;
    if (o->n_pieces < 2)
        return 0;
    for (int j = 0; j < o->n_pieces; j++) {
        int e = o->piece[j] & 127, x0, y0, size = piece_box(s, e, &x0, &y0);
        for (int v = 0; v < size; v++)
            for (int u = 0; u < size; u++) {
                unsigned w, b, i = ct_sprite_px(s, s->vram, e, u, v, &w, &b);
                if (!i)
                    continue;
                unsigned c = s->cgram[128 + (s->oam[2 * e + 1] >> 9 & 7) * 16 + i];
                int R = c & 31, G = c >> 5 & 31, B = c >> 10 & 31;
                all++;
                pale += B >= 13 && G >= 10 && B + 1 >= R && B + 3 >= G;
                blue += B > R + 3;
                for (int k = 0; k < 4; k++) {
                    int p = u + (k == 0) - (k == 1), q = v + (k == 2) - (k == 3);
                    edge += p < 0 || q < 0 || p >= size || q >= size || !ct_sprite_px(s, s->vram, e, p, q, &w, &b);
                }
                box[0] = x0 + u < box[0] ? x0 + u : box[0], box[1] = y0 + v < box[1] ? y0 + v : box[1];
                box[2] = x0 + u > box[2] ? x0 + u : box[2], box[3] = y0 + v > box[3] ? y0 + v : box[3];
            }
    }
    int w = box[2] - box[0], h = box[3] - box[1];
    if (o->fx == CT_FX_BOLT)   /* (known to be) */
        return all > 2;
    return all >= 24 && pale * 10 >= all * 9 && blue * 5 >= all && edge * 10 >= all * 9 && (w > 14 || h > 14) && all * 3 < (w + 1) * (h + 1);
}

static void field_effects(ct_scene *out)
{
    no_effects(out);
    if (!out->oam || !out->vram || !out->cgram)
        return;
    if (out->map_id != 0x01C) {
        for (int k = 3; k < out->n_objects && !out->battle; k++) {
            const ct_scene_object *o = &out->object[k];
            int b[4];
            if (!is_lightning(out, o, b))
                continue;
            for (int j = 0; j < o->n_pieces; j++)
                out->sprite_gone[o->piece[j] / 32] |= 1u << (o->piece[j] % 32);
            effect(out, CT_EFFECT_STROKES, k, b[0], b[1], b[2], b[3]);
        }
        return;
    }
    int big = 0;
    for (int k = 1; k < out->n_objects; k++)
        big = out->object[k].n_pieces > out->object[big].n_pieces ? k : big;
    if (!out->n_objects || out->object[big].n_pieces < 12)   /* (no tank: who walks there may have such characters too) */
        return;
    for (int k = 0; k < out->n_objects; k++) {
        ct_scene_object *o = &out->object[k];
        int own = o->n_pieces > 0, front = 0;
        for (int j = 0; j < o->n_pieces; j++) {
            unsigned w1 = out->oam[2 * o->piece[j] + 1];
            own &= (w1 & 0x1FF) >= 0x180 && !(w1 >> 9 & 7);
            front |= w1 >> 12 & 1;
        }
        if (!own)
            continue;
        for (int j = 0; j < o->n_pieces; j++)
            out->sprite_gone[o->piece[j] / 32] |= 1u << (o->piece[j] % 32);
        o->n_pieces = 0;
        effect(out, front ? CT_EFFECT_BURST : CT_EFFECT_BOLTS, big, o->x - out->camera_x, o->y - out->camera_y - 9, 30, 0);
    }
}

/* A sword that freezes and the crescent it leaves: told by their characters.
   Their sprites, before anything else is made of them. */
static int star_x, star_y, star_on, iced, iced_left;   /* iced: whose blade it is, + 1, for so many frames more */
static void battle_effects(ct_scene *out)
{
    no_effects(out);
    star_on = 0;
    uint32_t h[2] = {2166136261u, 2166136261u};
    for (int k = 0; k < 0x40; k++)
        h[0] = (h[0] ^ out->vram[0xC00 + k]) * 16777619u, h[1] = (h[1] ^ out->vram[0xEA0 + k]) * 16777619u;
    if (h[0] != 0x792885AEu || h[1] != 0xC0789847u) {
        iced = 0;
        return;
    }
    int box[2][4] = {{999, 999, -999, -999}, {999, 999, -999, -999}};
    for (int e = 0; e < 128; e++) {
        int x, y, size = piece_box(out, e, &x, &y);
        unsigned w1 = out->oam[2 * e + 1], c = w1 & 0x1FF;
        if (!size || w1 >> 9 & 7 || c < 0x0C0 || c >= 0x130)
            continue;
        int *b = box[(c & 15) < 8 && c < 0x110];
        b[0] = x < b[0] ? x : b[0], b[1] = y < b[1] ? y : b[1];
        b[2] = x + size > b[2] ? x + size : b[2], b[3] = y + size > b[3] ? y + size : b[3];
        out->sprite_gone[e / 32] |= 1u << (e % 32);
    }
    if (box[0][2] > box[0][0]) {
        star_on = 1, star_x = (box[0][0] + box[0][2]) / 2, star_y = (box[0][1] + box[0][3]) / 2;
        effect(out, CT_EFFECT_FROST, 0xFF, star_x, star_y, 0, 0);
    }
    if (box[1][2] > box[1][0])
        iced_left = iced ? 20 : 0, effect(out, CT_EFFECT_SWEEP, 0xFF, box[1][0], box[1][1], box[1][2], box[1][3]);
}
/* ... and whose blade it is: the longest thin thing in their picture. */
static void iced_blade(ct_scene *out)
{
    iced_left -= iced_left > 0;
    iced = iced_left ? iced : 0;
    for (int k = 0; (star_on || iced) && k < 3; k++) {
        const ct_scene_object *o = &out->object[k];
        int best = 4, at[4] = {0}, mx = 0, my = 0, n = 0;
        for (int j = 0; j < o->n_pieces; j++) {
            int e = o->piece[j], x, y, run = 0, from[2] = {0, 0};
            unsigned w, b;
            if (piece_box(out, e, &x, &y) != 16)
                continue;
            mx += x + 8, my += y + 8, n++;
            for (int v = 0; v < 16; v++) {
                int c = 0, sum = 0;
                for (int u = 0; u < 16; u++)
                    if (ct_sprite_px(out, out->vram, e, u, v, &w, &b))
                        c++, sum += u;
                if (c < 1 || c > 5) {
                    run = 0;
                    continue;
                }
                if (!run++)
                    from[0] = x + sum / c, from[1] = y + v;
                if (run > best)
                    best = run, at[0] = from[0], at[1] = from[1], at[2] = x + sum / c, at[3] = y + v;
            }
        }
        if (!n || (iced ? iced != k + 1 : abs(mx / n - star_x) > 34 || abs(my / n - star_y) > 44))
            continue;
        iced_left = iced ? iced_left : 45;
        iced = k + 1;
        if (best < 6)
            continue;
        int a = abs(at[0] - mx / n) + abs(at[1] - my / n), b = abs(at[2] - mx / n) + abs(at[3] - my / n);
        effect(out, CT_EFFECT_ICED, k, at[a < b ? 0 : 2], at[a < b ? 1 : 3], at[a < b ? 2 : 0], at[a < b ? 3 : 1]);
        return;
    }
}

/* One of the corners that frame whoever is being picked: one picture turned
   four ways, before everything. */
static int is_mark(const ct_scene *out, int e)
{
    return (out->oam[2 * e + 1] & 0x31FF) == 0x3006;
}

/* What a move is of, by the game's own tables: one of the party's (a double
   or a triple is what the moves in it are), or one of the enemies'. */
static unsigned move_of(unsigned id, int foe, int deep)
{
    const uint8_t *rom = bus_rom(), *m = rom + (foe ? 0x0C6FCA : 0x0C1BEB) + 11 * id;
    if (!foe && (!id || id > 0x7B))
        return 0;
    unsigned e = m[foe ? 2 : 3] >> 4, is = (e & 8 ? CT_SPELL_BOLT : 0) | (e & 4 ? CT_SPELL_DARK : 0) | (e & 2 ? CT_SPELL_WATER : 0) | (e & 1 ? CT_SPELL_FIRE : 0);
    if (foe) {
        const uint8_t *f = rom + 0x0C7AC9 + 12 * m[4];
        return !is && m[4] != 0xFF && f[0] == 0 && f[1] ? CT_SPELL_MEND : is;
    }
    if (id > 0x38) {
        unsigned all = 0;
        for (int k = 0; k < 3 && deep; k++) {
            unsigned part = m[5 + k];
            is = part == 0x1B ? 0 : is;
            all |= part && part <= 0x38 && part != 0x12 ? move_of(part, 0, 0) : 0;
        }
        if (all & CT_SPELL_RAY)     /* (the beam, unless there is more to it) */
            all = all & ~(CT_SPELL_RAY | CT_SPELL_MEND) ? all & ~CT_SPELL_RAY : CT_SPELL_RAY;
        return id == 0x67 ? CT_SPELL_MEND : all & ~CT_SPELL_MEND ? all & ~CT_SPELL_MEND : is ? is : all;
    }
    if (id == 0x1B)   /* (shadow to the rules, and yet a laser) */
        return CT_SPELL_RAY;
    if (id == 0x12)
        return CT_SPELL_MIND;
    if (id == 0x02)   /* (a blade's wind) */
        return 0;
    if (id == 0x37)
        return CT_SPELL_DARK;
    if (is == CT_SPELL_WATER && (id == 0x0B || id == 0x0E || id == 0x32))
        return CT_SPELL_ICE;
    const uint8_t *f = rom + 0x0C213F + 12 * id;
    return is ? is : f[0] <= 1 || f[0] == 4 || (f[0] == 2 && (f[1] == 3 || f[1] == 4)) ? CT_SPELL_MEND : 0;
}
static void battle_spell(ct_scene *out)
{
    const uint8_t *w = bus_wram() + 0xAE91;     /* who, how (2: by skill), which; 0 once it is over */
    out->spell = w[1] == 2 && w[2] && w[0] < 11 ? (uint8_t)move_of(w[2], w[0] > 2, 1) : 0;
    out->spell_by = w[1] == 2 && w[2] && w[0] < out->n_objects ? w[0] : 0xFF;
}

static int battle_scene(const uint8_t *w, ct_scene *out)
{
    if (!have_field || here != field_scene.map_id || !out->oam)
        return -1;
    ct_scene con = *out;   /* the console's side, filled by the engine */
    *out = field_scene;
    out->vram = con.vram;
    out->cgram = con.cgram;
    out->oam = con.oam;
    memcpy(out->obj_chr, con.obj_chr, sizeof out->obj_chr);
    memcpy(out->obj_size, con.obj_size, sizeof out->obj_size);
    out->brightness = con.brightness;
    out->iris = 0;
    out->battle = 1;
    /* The ice's picture is in VRAM from $5270; its blue fades when it goes. */
    out->ice = 0;
    if (out->vram && out->cgram) {
        uint32_t h = 2166136261u;
        for (int k = 0; k < 0x400; k++)
            h = (h ^ out->vram[0x5270 + k]) * 16777619u;
        if (h == 0xA2DC9DFAu && (out->cgram[25] >> 10 & 31) >= (out->cgram[25] & 31))   /* (in brown it is a rock) */
            out->ice = (out->cgram[25] >> 10 & 31) < 30 ? 2 : 1;
    }
    battle_spell(out);
    battle_effects(out);
    /* (the flat shadow of one who leaps over an enemy is no shade on them) */
    for (int e = 0; e < 128; e++) {
        int x, y;
        if ((out->oam[2 * e + 1] & 0xFFF) != 0x202 || !piece_box(out, e, &x, &y))
            continue;
        for (int k = 3; k < FIGHTERS; k++)
            if (w[FIGHTER_Y + k] && abs(w[FIGHTER_X + k] - x - 8) < 40 && w[FIGHTER_Y + k] - y > 34 && w[FIGHTER_Y + k] - y < 100)
                out->sprite_gone[e / 32] |= 1u << (e % 32);
    }
    out->overlay_w = out->overlay_h = 0;   /* (its layer is the windows' now) */
    out->player = 0xFF;
    out->n_objects = FIGHTERS;
    memset(out->object, 0, sizeof out->object);
    int fx[FIGHTERS], fy[FIGHTERS], on[FIGHTERS];
    for (int k = 0; k < FIGHTERS; k++) {
        fx[k] = w[FIGHTER_X + k];
        fy[k] = w[FIGHTER_Y + k];
        on[k] = fx[k] || fy[k];
        out->object[k].x = out->camera_x + fx[k];
        out->object[k].y = out->camera_y + fy[k];
        out->object[k].facing = 0xFF;
        out->object[k].eyes = on[k] ? eyes_of(k >= 3, k < 3 ? w[FIGHT_PARTY + k] : w[FIGHT_FOES + k - 3]) : 0;
        out->object[k].matter = on[k] ? matter_of(k < 3 ? 0 : 2, k < 3 ? w[FIGHT_PARTY + k] : w[FIGHT_FOES + k - 3]) : 0;
    }
    /* Entries that touch, in the same colors, are one picture. */
    int group[128], bx[128], by[128], bs[128];
    for (int e = 0; e < 128; e++) {
        bs[e] = out->sprite_gone[e / 32] >> (e % 32) & 1 ? 0 : piece_box(out, e, &bx[e], &by[e]);
        group[e] = e;
    }
    for (int moved = 1; moved;) {
        moved = 0;
        for (int a = 0; a < 128; a++)
            for (int b = a + 1; bs[a] && b < 128; b++) {
                int marks = is_mark(out, a) + is_mark(out, b);
                /* (one lit up by a hit has the colors of the blow's own picture) */
                unsigned wa = out->oam[2 * a + 1], lit = (wa & 0x0E00) == 0x0800 && ((wa ^ out->oam[2 * b + 1]) & 0x0100);
                if (!bs[b] || group[a] == group[b] || marks == 1 || lit || (marks && a / 4 != b / 4) ||
                    (!marks && ((out->oam[2 * a + 1] ^ out->oam[2 * b + 1]) & 0x0E00) ||
                    bx[a] > bx[b] + bs[b] || bx[b] > bx[a] + bs[a] ||
                    by[a] > by[b] + bs[b] || by[b] > by[a] + bs[a]))
                    continue;
                group[a] = group[b] = group[a] < group[b] ? group[a] : group[b];
                moved = 1;
            }
    }
    /* Each fighter's pictures keep to characters of its own: whose they are is
       learned where only one can be meant, and holds where two overlap. */
    static int8_t char_of[0x100];   /* fighter + 1 */
    static int stood_[FIGHTERS], under[FIGHTERS], since;   /* under: whom it is on top of, + 1 */
    static uint8_t set_of[FIGHTERS];                       /* its own colors, + 1 */
    static uint8_t may_be[FIGHTERS];                       /* (or so it seems, where two stand in one) */
    int fresh = !in_battle;
    for (int k = 0; k < FIGHTERS; k++) {
        fresh |= stood_[k] != on[k] && on[k];
        stood_[k] = on[k];
    }
    if (fresh) {
        memset(char_of, 0, sizeof char_of);
        memset(under, 0, sizeof under);
        memset(set_of, 0, sizeof set_of);
        memset(may_be, 0, sizeof may_be);
        since = 0;
    }
    in_battle = 1;
    /* The party has sets 5-7, the enemies 1-3; in one fight it is the other
       way round (the party's characters are the first 0x40). */
    int swap = 0;
    for (int e = 0; e < 128; e++) {
        int set = out->oam[2 * e + 1] >> 9 & 7, c = out->oam[2 * e + 1] & 0x1FF;
        if (!bs[e] || !(set & 3) || c >= 0x100 || (c < 8 && set < 4))
            continue;
        if ((c < 0x40) != (set < 4)) {
            swap = 0;
            break;
        }
        swap |= c < 0x40 ? 1 : 2;
    }
    out->sets_swapped = swap == 3;
#define SET_OF(e) ((out->oam[2 * (e) + 1] >> 9 & 7) ^ (out->sets_swapped && (out->oam[2 * (e) + 1] >> 9 & 3) ? 4 : 0))
    /* Which colors a character of theirs has when no flash is on it. */
    static uint8_t own_set[0x200];
    if (fresh)
        memset(own_set, 0, sizeof own_set);
    for (int e = 0; e < 128; e++) {
        unsigned c = out->oam[2 * e + 1] & 0x1FF, set = out->oam[2 * e + 1] >> 9 & 7;
        if (bs[e] && c < 0x190 && set & 3)
            own_set[c] = (uint8_t)(set + 1);
    }
    for (int g = 0; g < 128; g++) {
        int x0 = 999, y0 = 999, x1 = -999, y1 = -999, whose[FIGHTERS], n = 0;
        for (int e = 0; e < 128; e++)
            if (bs[e] && group[e] == g) {
                x0 = bx[e] < x0 ? bx[e] : x0;
                y0 = by[e] < y0 ? by[e] : y0;
                x1 = bx[e] + bs[e] > x1 ? bx[e] + bs[e] : x1;
                y1 = by[e] + bs[e] > y1 ? by[e] + bs[e] : y1;
            }
        if (x1 < x0)
            continue;
        /* The fighters standing in it; else the nearest one it is by (a
           weapon, a number over a head); else a thing of its own. */
        unsigned chr = out->oam[2 * g + 1] & 0x1FF, pal = SET_OF(g);
        if (pal == 4 && own_set[chr])
            pal = (own_set[chr] - 1u) ^ (out->sets_swapped ? 4 : 0);
        int may[FIGHTERS];   /* colors 5-7: the party's, 1-3: the enemies' */
        for (int k = 0; k < FIGHTERS; k++)
            may[k] = on[k] && !(k < 3 ? pal >= 1 && pal <= 3 : pal >= 5);
        for (int k = 0; k < FIGHTERS; k++)
            if (may[k] && fx[k] > x0 && fx[k] < x1 && fy[k] > y0 + 8 && fy[k] <= y1 + 8)
                whose[n++] = k;
        int fits = 0;   /* (not one known to have other colors, if there is another) */
        for (int j = 0; j < n; j++)
            fits += !set_of[whose[j]] || set_of[whose[j]] == pal + 1;
        for (int j = 0; n > 1 && fits && pal >= 1 && pal <= 3 && j < n;)
            if (set_of[whose[j]] && set_of[whose[j]] != pal + 1)
                whose[j] = whose[--n];
            else
                j++;
        /* (two halves of one body, a step apart: as deep as each other) */
        for (int i = 0; i < n; i++)
            for (int j = 0; j < n; j++)
                if (whose[i] >= 3 && whose[j] >= 3 && fy[whose[j]] > fy[whose[i]] && fy[whose[j]] - fy[whose[i]] <= 2)
                    out->object[whose[i]].y = out->camera_y + fy[whose[j]];
        if (!n) {
            int best = 1 << 30;
            for (int k = 0; k < FIGHTERS; k++) {
                int dx = (x0 + x1) / 2 - fx[k], dy = (y0 + y1) / 2 - (fy[k] - 16);
                if (may[k] && dx * dx + dy * dy < best && dx * dx + dy * dy < 40 * 40) {
                    best = dx * dx + dy * dy;
                    whose[0] = k;
                    n = 1;
                }
            }
        }
        /* An attack's pictures, a spell's (their own characters, in two sets
           of colors), and the numbers and markers: things of their own, by
           whoever they are at, in their full colors. */
        int mark = is_mark(out, g), over = chr >= 0x190 || mark;
        int made = !pal || (chr >= 0x100 && pal == 4) || mark;   /* (a blade's sweep: pal 0) */
        /* A number belongs to whoever it is over, friend or enemy, however
           tall: it rises and falls, so the column counts for most. */
        if (made && over) {
            int best = 1 << 30;
            n = 0;
            for (int k = 0; k < FIGHTERS; k++) {
                int dx = (x0 + x1) / 2 - fx[k], dy = y1 - fy[k];
                int cost = 4 * dx * dx + (dy > 0 ? 9 : 1) * dy * dy;
                if (on[k] && cost < best) {
                    best = cost;
                    whose[0] = k;
                    n = 1;
                }
            }
        }
        if (made && out->n_objects < CT_SCENE_MAX_OBJECTS) {
            ct_scene_object *o = &out->object[out->n_objects];
            o->x = out->camera_x + (x0 + x1) / 2;
            o->y = n ? out->object[whose[0]].y + 1 : out->camera_y + y1;
            if (!over) {
                /* As deep as whoever it is at; between them, in between: so
                   it ends up on the one it hits, and flies there smoothly. */
                float sum = 0, at = 0;
                for (int k = 0; k < FIGHTERS; k++) {
                    if (!on[k])
                        continue;
                    float dx = (float)((x0 + x1) / 2 - fx[k]), cy = (float)(y0 + y1) / 2, top = (float)(fy[k] - 44);
                    float dy = cy > (float)fy[k] ? cy - (float)fy[k] : cy < top ? 0.5f * (top - cy) : 0;
                    float near_ = 1.0f / (dx * dx + dy * dy + 30.0f);
                    near_ *= near_;
                    sum += near_;
                    at += near_ * (float)fy[k];
                }
                if (sum > 0)
                    o->y = out->camera_y + (int)(at / sum + 0.5f) + 1;
                if (o->y < out->camera_y + y1 - 4)
                    o->y = out->camera_y + y1 - 4;   /* reaching lower than their feet: nearer, not higher up */
            }
            o->facing = 0xFF;
            o->fx = CT_FX_SHINE;
            o->lights = !over;
            o->top = over;
            whose[0] = out->n_objects++;
            n = 1;
        }
        if (!n) {
            if (out->n_objects >= CT_SCENE_MAX_OBJECTS)
                continue;
            whose[n++] = out->n_objects;
            ct_scene_object *o = &out->object[out->n_objects++];
            o->x = out->camera_x + (x0 + x1) / 2;
            o->y = out->camera_y + y1;
            o->facing = 0xFF;
        }
        int8_t to[128];
        for (int e = 0; e < 128; e++) {
            to[e] = -1;
            if (!bs[e] || group[e] != g)
                continue;
            int k = whose[0];
            for (int j = 1, best = -1; n > 1 && j <= n; j++) {   /* two in one: each to its nearest */
                int i = whose[j - 1], dx = bx[e] + bs[e] / 2 - fx[i], dy = by[e] + bs[e] / 2 - (fy[i] - 14);
                int d = dx * dx + dy * dy;
                if (best < 0 || d < best) {
                    best = d;
                    k = i;
                }
            }
            unsigned c = out->oam[2 * e + 1] & 0x1FF;
            int learned = c < 0x100 ? char_of[c] - 1 : -1;
            if (n == 1 && k < FIGHTERS && c < 0x100 && pal != 4 && !made)
                char_of[c] = (int8_t)(k + 1), set_of[k] = (uint8_t)(pal + 1);
            else if (n > 1 && k >= 3 && k < FIGHTERS && pal >= 1 && pal <= 3 && !may_be[k])
                may_be[k] = (uint8_t)(pal + 1);
            else if ((n > 1 || pal == 4) && learned >= 0 && on[learned])
                k = learned;
            int set = SET_OF(e);
            if (k >= 3 && k < FIGHTERS && !made && c < 0x100 && set >= 5 && on[set - 5])
                k = set - 5;   /* (the party's three each have their own colors, whoever they stand on) */
            to[e] = (int8_t)k;
        }
        /* Everyone's pieces follow each other in the list: a few given to
           one with others elsewhere, amid another's, are that other's. */
        for (int e = 1; n > 1 && e < 128; e++) {
            int k = to[e], by_ = to[e - 1], end = e, others = 0;
            if (k < 3 || by_ < 3 || k == by_ || k >= FIGHTERS || by_ >= FIGHTERS)
                continue;
            while (end < 128 && to[end] == k)
                end++;
            for (int i = 0; i < 128; i++)
                others += to[i] == k && (i < e || i >= end);
            if (end - e <= 3 && end < 128 && to[end] == by_ && others)
                for (int i = e; i < end; i++)
                    to[i] = (int8_t)by_;
        }
        for (int e = 0; e < 128; e++)
            if (to[e] >= 0 && out->object[to[e]].n_pieces < CT_SCENE_MAX_PIECES)
                out->object[to[e]].piece[out->object[to[e]].n_pieces++] = (uint8_t)e;
    }
    /* Someone all in the flash's colors is lit up; where those are not one
       bright color but many (frozen blue, glowing like coals), they are seen. */
    int dim = 31, bright = 0;
    for (int c = 1; c < 13 && out->cgram; c++) {
        int v = out->cgram[128 + 64 + c], l = ((v & 31) + 2 * (v >> 5 & 31) + (v >> 10 & 31)) / 4;
        dim = l < dim ? l : dim;
        bright = l > bright ? l : bright;
    }
    int plain = dim * 3 >= bright * 2;
    out->own_set = plain ? own_set : NULL;
    for (int k = 0; k < FIGHTERS; k++) {
        ct_scene_object *o = &out->object[k];
        int flash = 0;   /* (a loose piece or two may keep its own colors) */
        int own = 0;   /* (nor who stands on it, who counts as a part of it then) */
        for (int j = 0; j < o->n_pieces; j++) {
            int pal = SET_OF(o->piece[j]);
            flash += pal == 4;
            own += pal == 4 || k < 3 || pal < 5;
        }
        int its = set_of[k] ? set_of[k] : may_be[k];
        for (int j = 0; j < o->n_pieces && !its; j++) {
            int c = out->oam[2 * o->piece[j] + 1] & 0x1FF;
            its = own_set[c] ? ((own_set[c] - 1) ^ (out->sets_swapped ? 4 : 0)) + 1 : 0;
        }
        flash = flash && (flash == o->n_pieces || (its && flash * 4 >= own * 3));
        o->fx = flash && !its ? CT_FX_SHINE : CT_FX_NONE;
        o->hit = flash && plain ? out->sets_swapped && its ? ((its - 1) ^ 4) + 1 : its : 0;
    }
    /* A giant is two of them, one exactly over the other: as the fight begins
       it shows who that is, and both stand where the lower one does. */
    for (int k = 3; k < FIGHTERS && since < 60; k++)
        for (int j = 3; j < FIGHTERS; j++) {
            if (j == k || !on[j] || !on[k] || abs(fx[j] - fx[k]) > 4 || fy[j] <= fy[k] || fy[j] - fy[k] > 80)
                continue;
            int low = -999, high = 999;
            for (int i = 0; i < out->object[k].n_pieces; i++) {
                int e = out->object[k].piece[i];
                low = by[e] + bs[e] > low ? by[e] + bs[e] : low;
            }
            for (int i = 0; i < out->object[j].n_pieces; i++)
                high = by[out->object[j].piece[i]] < high ? by[out->object[j].piece[i]] : high;
            if (low > -999 && high < 999 && low >= high - 2)
                under[k] = j + 1;
        }
    since++;
    for (int k = 3; k < FIGHTERS; k++)
        if (under[k] && on[under[k] - 1] && abs(fx[under[k] - 1] - fx[k]) <= 8)
            out->object[k].y = out->object[under[k] - 1].y;
    iced_blade(out);
    return 0;
}

/* Where the camera is on the map. The console's counts round 2048 px: a
   little above or left of the map is a big number there. And a map wraps,
   so a view wholly beside it shows it again. */
static int32_t on_map(int c, int view, int size)
{
    if (c >= 1536)
        c -= 2048;
    while (c + view <= 0)
        c += size;
    while (c >= size)
        c -= size;
    return c;
}

/* How many of a picture's h rows make up its pattern: it is often painted
   only so far down, over and again, with nothing under it. */
static int pattern_rows(const uint16_t *t, int w, int h)
{
    int end = h;
    for (int plain = 1; end > 1 && plain;) {
        const uint16_t *r = t + (end - 1) * CT_SCENE_STRIDE;
        for (int x = 0; x < w; x++)
            plain &= r[x] == t[(h - 1) * CT_SCENE_STRIDE];
        end -= plain;
    }
    for (int p = 4; p < end; p++) {
        int same = 1;
        for (int y = 0; y + p < end && same; y++)
            same = !memcmp(t + y * CT_SCENE_STRIDE, t + (y + p) * CT_SCENE_STRIDE, (size_t)w * sizeof *t);
        if (same && end - p >= 4)   /* (enough of it seen twice) */
            return p;
    }
    return end < h && end > 28 ? end : h;
}

/* The console's camera follows the front layer. Where that one moves while
   the back one, as large as the map, stands still, it is no place but a thing
   passing over it: the view stays with the back layer, and everyone with it. */
static void loose_front(const uint8_t *w, ct_scene *out)
{
    static uint32_t map = ~0u;
    static int16_t was[4];
    static int off[2], never, runs;
    int16_t now[4] = {(int16_t)u16at(w, BG1_HOFS), (int16_t)u16at(w, BG1_VOFS),
                      (int16_t)u16at(w, 0x1D8B), (int16_t)u16at(w, 0x1D8D)};   /* (the back layer's) */
    int d[4];
    for (int k = 0; k < 4; k++)
        d[k] = (int16_t)(now[k] - was[k]), was[k] = now[k];
    out->front_loose = 0;
    /* (in the dark a place is being set up: the scroll of the one before goes back to 0) */
    if (map != out->map_id || !out->brightness || abs(d[0]) > 24 || abs(d[1]) > 24 || abs(d[2]) > 24 || abs(d[3]) > 24) {
        never = map == out->map_id ? never : 0;
        runs = map == out->map_id ? runs : 0;
        map = out->map_id;
        off[0] = off[1] = 0;
        return;
    }
    /* The other way round: a back layer that runs by under a front one at
       rest (but for some rocking) is what the place flies over (a picture
       that repeats, 512 px at most). It stays that for as long as one is
       here. */
    if (abs(d[0]) < 2 && abs(d[1]) < 2 && abs(d[2]) + abs(d[3]) > 2)
        runs += runs < 12;
    else if ((d[0] || d[1]) && runs < 12)
        runs = 0;
    if (runs >= 12 && w[L2_W] <= 32 && w[L2_H] <= 32 && !out->vista && out->layer[1].present && !out->back_tiles) {
        out->back_tiles = out->layer[1].tiles;
        out->back_w = (uint16_t)(2 * w[L2_W]);
        out->back_h = (uint16_t)pattern_rows(out->back_tiles, 2 * w[L2_W], 2 * w[L2_H]);
        out->back_chr = out->layer[1].chr_base;
        out->layer[1].present = 0;
    }
    if (w[L2_W] != w[L1_W] || w[L2_H] != w[L1_H] || out->vista || out->back_tiles || never || runs >= 12)
        return;
    if (!d[2] && !d[3])
        off[0] -= d[0], off[1] -= d[1];
    else if (d[2] != d[0] || d[3] != d[1]) {   /* each at its own speed: far and near */
        never = 1;
        return;
    }
    /* (the back layer may come a picture later than the front one: that is no way apart) */
    int near_ = abs(off[0]) + abs(off[1]) <= 8;
    if (near_ && (d[2] || d[3]))
        off[0] = off[1] = 0;
    if (near_)
        return;
    out->front_loose = 1;
    out->front_x = off[0], out->front_y = off[1];
    out->front_land = out->map_id == 0x0DB ? 168 : 0;   /* (the guardian of the dome drops in) */
    out->layer[0].present = 0;
    out->camera_x += off[0];
    out->camera_y += off[1];
    for (int k = 0; k < out->n_objects; k++)
        out->object[k].x += off[0], out->object[k].y += off[1];
}

/* The castle under the moon ($0A5), from its gate to the statue on its top. */
static const ct_scene_solid night_parts[] = {
    /* kind, outline, on, rows, side, half width, out, deep, base */
    {CT_SOLID_ROUND, 1, 0, 286, 452, 0, 0, 104, 104, -84, 0.36f, 0},       /* the dark keep */
    {CT_SOLID_ROUND, 1, 0, 186, 420, 0, 0, 36, 36, -64, 1.0f, 0},          /* the tower's drums */
    {CT_SOLID_ROUND, 0, 0, 292, 452, 38, 53, 19, 21, -44, 1.0f, 0},        /* two round towers */
    {CT_SOLID_SWEPT, 0, 0, 122, 176, 0, 0, 76, 76, -62, 0.45f, 0},         /* wings */
    {CT_SOLID_ROUND, 0, 0, 136, 162, 0, 0, 12, 14, -58, 1.0f, 0},          /* the head */
    {CT_SOLID_ROUND, 0, 0, 158, 192, 0, 0, 16, 25, -62, 0.7f, 0},          /* the body */
    {CT_SOLID_FLAT, 0, 0, 351, 361, 0, 0, 32, 32, -20, 0, 0},              /* the balcony */
    {CT_SOLID_FLAT, 0, 1, 450, 482, 0, 0, 128, 128, -6, 0, 482},           /* the wall */
    {CT_SOLID_FLAT, 0, 0, 360, 372, 0, 0, 4, 14, 0, 0, 0},                 /* the gate's crest */
    {CT_SOLID_FLAT, 0, 0, 372, 388, 0, 0, 14, 38, 0, 0, 0},
    {CT_SOLID_FLAT, 0, 0, 388, 487, 0, 0, 40, 48, 0, 0, 0},
    {CT_SOLID_DENT, 0, 0, 413, 424, 0, 0, 12, 21, -9, 0, 0},               /* its door */
    {CT_SOLID_DENT, 0, 0, 424, 487, 0, 0, 21, 22, -9, 0, 0},
};
static const ct_scene_vista night_castle = {
    128, 487, 616, 32, 264, 112, sizeof night_parts / sizeof *night_parts, night_parts};

/* The lights put there by hand (lights.inc), a map's all in a row. */
static const ct_scene_light lights[] = {
#include "lights.inc"
};
static const ct_scene_wear wears[] = {
#include "wear.inc"
};
static void wear_of(ct_scene *out)
{
    out->n_wear = 0;
    out->wear = NULL;
    for (unsigned k = 0; k < sizeof wears / sizeof *wears; k++)
        if (wears[k].map == out->map_id) {
            out->wear = out->wear ? out->wear : &wears[k];
            out->n_wear++;
        }
}
static void lights_of(ct_scene *out)
{
    out->n_lights = 0;
    out->light = NULL;
    out->dim = 0;
    for (unsigned k = 0; k < sizeof lights / sizeof *lights; k++) {
        if (lights[k].map != out->map_id)
            continue;
        if (!lights[k].reach) {   /* how dark the place is */
            out->dim = lights[k].amt;
            continue;
        }
        out->light = out->light ? out->light : &lights[k];
        out->n_lights++;
    }
}

/* A fight writes over the map's grids, and when it is lost they stay so, with
   the field's code running again and the place still on the screen. 1: what
   is in memory is the map last seen there (but for what events changed). */
static uint8_t map_kept[4][64 * 256];
static const struct { int at, n; } map_part[4] = {{GRID, 64 * 256}, {META12, 512 * 8}, {META3, 256 * 8}, {PROPS, 64 * 256}};
static int map_there(const uint8_t *w)
{
    for (int p = 0; p < 4; p++) {
        int same = 0;
        for (int k = 0; k < map_part[p].n; k++)
            same += w[map_part[p].at + k] == map_kept[p][k];
        if (same * 2 < map_part[p].n)
            return 0;
    }
    return 1;
}

/* On the way out the game says where it goes to first, with the place it
   leaves still on the screen: that is the one seen, until the screen was dark
   or another map lies there. */
static void place_shown(const uint8_t *w, int dark)
{
    static int late;
    unsigned to = u16at(w, LOCATION) & 0x1FF;
    if (to == here || !have_field || dark || ++late > 240 || !map_there(w))
        here = to, late = 0;
}

int ct_game_scene(ct_scene *out)
{
    const uint8_t *w = bus_wram();
    place_shown(w, out->brightness == 0);
    out->mode = CT_SCENE_OTHER;
    /* The machine in space: a picture of its own, told by its tilemap (the
       title and the race go by the same place's number). */
    out->fill_view = out->vram && (uint32_t)fnv(0xCBF29CE484222325ull, (const uint8_t *)(out->vram + 0x6800), 512) == 0x374D41B9u;
    n_slots = 0;
    if (!memcmp(w + NMI_VECTOR, battle_nmi, sizeof battle_nmi))
        return battle_scene(w, out);
    static int after;   /* a fight was on, and its map isn't back */
    after |= in_battle;
    if (after && have_field && u16at(w, LOCATION) == field_scene.map_id && !memcmp(w + NMI_VECTOR, field_nmi, sizeof field_nmi) && !map_there(w))
        return battle_scene(w, out);
    in_battle = 0;
    if (memcmp(w + NMI_VECTOR, field_nmi, sizeof field_nmi))
        return ct_world_scene(out);   /* the world map, or nothing */
    after = 0;
    unsigned mw = w[L1_W] > w[L2_W] ? w[L1_W] : w[L2_W];
    unsigned mh = w[L1_H] > w[L2_H] ? w[L1_H] : w[L2_H];
    if (!mw || !mh || mw > CT_SCENE_MAX_CELLS || mh > CT_SCENE_MAX_CELLS)
        return -1;

    /* The map changes on a load and in place (event tile copies, opened
       chests): the grids and metatile tables decide. */
    uint64_t h = fnv(0xCBF29CE484222325ull, w + GRID, 64 * 256);
    h = fnv(h, w + META12, 512 * 8);
    h = fnv(h, w + META3, 256 * 8);
    h = fnv(h, w + PROPS, 64 * 256);
    h = fnv(h, (const uint8_t *)&here, sizeof here);
    h = fnv(h, w + L1_W, 12);
    if (bus_rom()[0x360000 + 14 * (here) + 1] == 0x2F)   /* (its ledges go on past the camera's limits) */
        h = fnv(h, w + AREA, 4);
    if (h != last_hash || !generation) {
        last_hash = h;
        generation++;
        build(w, mw, mh);
        for (int p = 0; p < 4; p++)
            memcpy(map_kept[p], w + map_part[p].at, (size_t)map_part[p].n);
    }

    out->mode = CT_SCENE_FIELD;
    out->cell_px = 16;
    out->map_w = (uint16_t)mw;
    out->map_h = (uint16_t)mh;
    out->map_id = (uint16_t)here;
    out->map_generation = generation;
    /* By tileset (the location's record, as in build). */
    static const uint8_t outside[] = {0x00, 0x01, 0x03, 0x08, 0x0E, 0x14, 0x15, 0x16, 0x1B, 0x28, 0x2D, 0x2F};
    static const uint8_t wet[] = {0x00, 0x01, 0x0D, 0x14, 0x16, 0x1E};
    uint8_t ts = bus_rom()[0x360000 + 14 * out->map_id + 1];
    out->sky = memchr(outside, ts, sizeof outside) != NULL;
    out->mood = mood_of(ts);
    /* By the third layer's set. */
    uint8_t set3 = bus_rom()[0x360000 + 14 * out->map_id + 2];
    out->vapor = set3 == 0x0B || set3 == 0x07 ? CT_VAPOR_CLOUDS : set3 == 0x09 ? CT_VAPOR_MIST
                 : set3 == 0x10 ? ts == 0x0E ? CT_VAPOR_RAIN : CT_VAPOR_SNOW : CT_VAPOR_NONE;
    out->beams = ts == 0x13 && (w[L3_ON] & 1);   /* the burrows */
    out->sand = out->map_id >= 0x09F && out->map_id <= 0x0A1;   /* the desert, and the caves below it */
    out->desert = out->map_id == 0x09F;
    out->life = life_of(ts);
    static const ct_scene_relief shell = {0, 0, 256, 140, 128, 122, 30, 40, 46}, core = {0, 0, 256, 232, 128, 150, 78, 56, 34},
                                 court[] = {{0, 0, 104, 214, 0, 0, 0, 0, 30}, {152, 0, 256, 214, 0, 0, 0, 0, 30}, {0, 276, 98, 340, 0, 0, 0, 0, 22}, {158, 276, 256, 340, 0, 0, 0, 0, 22}},
                                 prow = {0, 88, 256, 240, 0, 0, 0, 0, 30}, peak = {0, 110, 256, 256, 128, 212, 84, 44, 34};
    const ct_scene_relief *rel = ts == 0x1D && out->map_id >= 0x1D2 ? &shell : ts == 0x2E ? &core : ts == 0x17 ? &prow : ts == 0x30 ? &peak : NULL;
    static const ct_scene_relief burst = {0, 0, 256, 256, 128, 112, 150, 130, 0, 110, 0}, tower = {0, 0, 176, 1024, 0, 0, 0, 0, 0, 0, 90},
                                 beast = {66, 0, 190, 104, 0, 0, 0, 0, 30, 0, 0};
    rel = ts == 0x1C ? court : ts == 0x35 ? &burst : out->map_id == 0x1A7 ? &shell : out->map_id == 0x1A6 ? &beast : ts == 0x24 ? &tower : rel;
    out->relief = rel, out->n_relief = ts == 0x1C ? 4 : rel != NULL;
    out->shaft = (uint8_t)deck_map;
    out->sewer = out->map_id == 0x0EC || out->map_id == 0x0ED;
    if (out->sewer)   /* (too wet for dust) */
        out->life = CT_LIFE_STEAM | CT_LIFE_CRAWLERS | CT_LIFE_MICE | CT_LIFE_SPIDERS | CT_LIFE_FUMES;
    out->cat[0] = out->cat[1] = 0;
    memset(out->prop, 0, sizeof out->prop);
    if (out->map_id == 0x039 || out->map_id == 0x057)   /* (the hall that is for everyone: nothing wicked shows there) */
        out->life &= ~(uint32_t)CT_LIFE_WISPS;
    grounds_of(ts, out);
    if (out->sewer) {
        out->flora = CT_FLORA_RUBBLE | CT_FLORA_SHROOMS | CT_FLORA_BONES;
        out->wild = CT_WILD_RATS | CT_WILD_SPIDERS | CT_WILD_ROACHES | CT_WILD_SLIMES | CT_WILD_GRUBS | CT_WILD_GNATS;
    }
    if (out->vapor == CT_VAPOR_SNOW) {   /* nothing that wants it warm */
        out->life = (out->life & ~(uint32_t)(CT_LIFE_BUTTERFLIES | CT_LIFE_FISH | CT_LIFE_LEAVES | CT_LIFE_RED_LEAVES | CT_LIFE_FIREFLIES)) | CT_LIFE_COLD;
        out->wild &= CT_WILD_HARES | CT_WILD_FOXES | CT_WILD_OWLS;
        out->flora &= CT_FLORA_PEBBLES;
    }
    if (out->map_id == 0x050 || out->map_id == 0x051)   /* the fair at night */
    {
        out->vapor = CT_VAPOR_LIGHTS;
        out->life = CT_LIFE_FIREFLIES;
    }
    /* Nothing lives or grows, and no weather comes, aboard what flies (the
       great machine, inside and out, and the time machine), nor in space and
       out of the world: the end of time, Lavos and what is in it, the places
       of the last fights (the third layer's set 12), the fortress over the
       planet, the void Flea fights in, the peak under the black sun. */
    static const uint8_t beyond[] = {0x1A, 0x1F, 0x22, 0x2A, 0x0A, 0x17, 0x1D, 0x2E, 0x30, 0x35};
    out->lifeless = memchr(beyond, ts, sizeof beyond) != NULL || set3 == 0x12 || out->map_id == 0x0AD || out->map_id == 0x1AD;
    if (out->lifeless) {
        out->life &= CT_LIFE_DUST | CT_LIFE_STEAM | CT_LIFE_FUMES;
        out->wild = out->flora = 0;
        if (out->vapor == CT_VAPOR_RAIN || out->vapor == CT_VAPOR_SNOW)
            out->vapor = CT_VAPOR_NONE;
    }
    out->vista = ts == 0x1E ? &night_castle : NULL;
    out->front = ts == 0x1C ? 1 : out->map_id == 0x1AD || out->map_id == 0xB6 || out->map_id == 0x4B || ts == 0x17 || ts == 0x1D || ts == 0x2E || ts == 0x30 || ts == 0x35 || ts == 0x25 ? 2 : 0;
    lights_of(out);
    wear_of(out);
    out->rocky = ts == 0x0C ? 255 : ts == 0x13 ? 190 : ts == 0x14 ? 150 : ts == 0x0F ? 170 : 0;
    static const uint8_t plates[][3] = {{0x06, 170, 255}, {0x07, 90, 200}, {0x09, 230, 120}, {0x1F, 220, 200}, {0x12, 200, 60}, {0x18, 255, 0}, {0x19, 255, 0}, {0x20, 255, 0}, {0x2A, 255, 0}, {0x2B, 200, 160}};
    out->metal = out->rust = 0;
    static const uint8_t lamps_in[] = {0x01, 0x06, 0x09, 0x18, 0x19, 0x1A, 0x1F, 0x20, 0x28, 0x2B};   /* machines with little lamps */
    out->panels = 0;
    for (size_t k = 0; k < sizeof lamps_in; k++)
        out->panels = lamps_in[k] == ts ? ts == 0x01 ? 150 : 255 : out->panels;
    out->shore = out->map_id == 0x1ED;
    out->dark_side = out->map_id == 0x15B ? 1 : out->map_id == 0x01C ? 2 : 0;
    out->halves[0] = out->map_id == 0x19F ? 24 : 0, out->halves[1] = 232;
    out->ends_here = out->map_id == 0x150 || out->map_id == 0x1AD;   /* (a gate, a peak) */
    for (size_t k = 0; k < sizeof plates / sizeof *plates; k++)
        if (plates[k][0] == ts)
            out->metal = plates[k][1], out->rust = plates[k][2];
    out->sky_art = ts == 0x16 ? 3 : 0;   /* (the clouds round the islands in the sky) */
    memset(out->sky_ink, 0, sizeof out->sky_ink);
    if (out->sky_art)
        out->sky_ink[2] = 0x00FE, out->sky_ink[6] = 0x0600, out->sky_ink[7] = 0xFFFE;
    out->flying = ts == 0x1A || ts == 0x22 || ts == 0x2A;
    out->n_chests = (uint8_t)n_chests;
    memcpy(out->chest, chests, sizeof chests);
    static const int16_t court_light[4] = {128, 96, 128, 262};
    if (ts == 0x1C)   /* (only there: not a tower at night, not what comes at the end) */
        memcpy(out->window, court_light, sizeof court_light);
    else
        memset(out->window, 0, sizeof out->window);
    out->ice = 0;
    /* The great flying machine, with nobody on it: the whole of it. */
    out->afar = out->south = 0;
    if (out->map_id == 0x16E) {
        int any = 0;
        for (int k = 0; k < out->n_objects; k++)
            any |= out->object[k].n_pieces > 0;
        if (!any)
            out->afar = 16, out->south = -15;
    }
    out->n_lamps = (uint16_t)n_lamps;
    out->lamp = lamps;
    out->lava = ts == 0x29;
    out->view_to = out->map_id == 0x12A && out->camera_y < 80 ? 256 : 0;   /* (views of the castle, one below the other) */
    const uint8_t *ar = w + AREA;
    memset(out->area, 0, sizeof out->area);
    if (ar[1] >= ar[0] + 15 && ar[3] >= ar[2] + 11 && ar[0] < mw && ar[2] < mh) {
        out->area[0] = (int16_t)(ar[0] * 16);
        out->area[1] = (int16_t)(ar[2] * 16);
        out->area[2] = (int16_t)((ar[1] < mw ? ar[1] + 1u : mw) * 16);
        out->area[3] = (int16_t)((ar[3] < mh ? ar[3] + 1u : mh) * 16);
    }
    out->water = ts == 0x0E ? 2 : memchr(wet, ts, sizeof wet) != NULL;
    out->camera_x = on_map(w[CAM_TX] * 8 + (u16at(w, BG1_HOFS) & 7), 256, (int)mw * 16);
    out->camera_y = on_map(w[CAM_TY] * 8 + (u16at(w, BG1_VOFS) & 7), 224, (int)mh * 16);
    if (ts == 0x18 && w[CAM_TY] >= 192)   /* (the view rises out of the hall: over it there is nothing) */
        out->camera_y = w[CAM_TY] >= 244 ? (int32_t)(w[CAM_TY] * 8 + (u16at(w, BG1_VOFS) & 7)) - 2048 : -96;
    if ((ts == 0x0B || ts == 0x23) && mh == 64 && out->camera_y < -70)   /* (seen in passing, over the top and up again from its foot) */
        out->camera_y += (int)mh * 16;
    /* (a tour past the limits of the place: they don't hold then) */
    if (out->area[2] && !out->battle && (out->camera_y > out->area[3] - 64 || out->camera_y + 224 < out->area[1] + 64))
        memset(out->area, 0, sizeof out->area);
    for (int l = 0; l < CT_SCENE_LAYERS; l++) {
        out->layer[l] = (ct_scene_layer){
            .present = l < 2 || (w[L3_ON] & 1),
            .bpp = l < 2 ? 4 : 2,
            .chr_base = l < 2 ? CHR_BG12 : CHR_BG3,
            .pal_base = 0,
            .tiles = tiles[l],
            .shapes = l < 2 && have_shapes ? shapes[l] : NULL,
        };
    }
    /* A back layer of 256 x 256 px under a larger place, or under one that
       moves on its own. (Not the castle under the moon: night_castle.) */
    out->back_tiles = NULL;
    int all_of_it = out->area[2] > 0 && out->area[2] <= 256 && out->area[3] <= 256;   /* (one never leaves it: it is the ground) */
    if (out->layer[1].present && !out->vista && !all_of_it && w[L2_W] == 16 && w[L2_H] == 16 && (mw > 16 || mh > 16)) {
        out->back_tiles = out->layer[1].tiles;
        out->back_w = out->back_h = 32;
        out->back_chr = out->layer[1].chr_base;
        out->layer[1].present = 0;
    }
    if (ts == 0x25 && out->layer[1].present && mh >= 16) {   /* the stairs up the tower: part of the moon is painted, behind the wall the rest would be */
        static uint16_t night[CT_SCENE_STRIDE * CT_SCENE_STRIDE];
        const uint16_t *t = out->layer[1].tiles;
        for (unsigned y = 0; y < CT_SCENE_STRIDE; y++)
            for (unsigned x = 0; x < CT_SCENE_STRIDE; x++)
                night[y * CT_SCENE_STRIDE + x] = x < 4 ? t[y * CT_SCENE_STRIDE + 3 - x] ^ 0x4000 : t[y * CT_SCENE_STRIDE + x - 4];
        out->layer[1].tiles = night;
    }
    if (ts == 0x2F && out->layer[1].present) {   /* the snow bridges: far mountains behind them, one screen of them */
        out->back_tiles = out->layer[1].tiles;
        out->back_w = out->back_h = 32;
        out->back_chr = out->layer[1].chr_base;
        out->layer[1].present = 0;
    }
    out->cabin = ts == 0x1A;
    out->painted_foe = out->map_id == 0x1DB;   /* (its arms and doors are sprites, before the fight too) */
    memset(out->back_disc, 0, sizeof out->back_disc);
    if (out->front == 2)   /* (all of a picture is seen, wherever its limits are) */
        memset(out->area, 0, sizeof out->area);
    if (out->map_id == 0x1A7 || out->map_id == 0x1CB || out->map_id == 0x1D3)   /* (spare parts are kept beside it) */
        out->area[2] = 256, out->area[3] = (int16_t)(16 * mh);
    out->once_to = out->map_id == 0x6B ? 44 : 0;
    static const int16_t bike[4] = {864, 112, 960, 160}, craft[4] = {24, 0, 232, 256}, none[4];
    memcpy(out->once, out->map_id == 0xE1 ? bike : out->map_id == 0x1D8 ? craft : none, sizeof out->once);   /* (one machine is parked there) */
    out->front_once = out->map_id == 0x1A7 && out->camera_y < 128;   /* (the machine that hangs there) */
    if (out->front_once) {   /* (what comes next lies below it on the map) */
        static uint16_t top[CT_SCENE_STRIDE * CT_SCENE_STRIDE];
        memcpy(top, out->layer[0].tiles, sizeof top);
        for (int y = 32; y < 64; y++)
            memcpy(&top[y * CT_SCENE_STRIDE], &top[24 * CT_SCENE_STRIDE], CT_SCENE_STRIDE * sizeof *top);
        out->layer[0].tiles = top;
    }
    if (out->map_id == 0x0AD && out->back_tiles && out->vram) {   /* (stars only once its dark has gone: that lies over them, all around) */
        unsigned e = out->layer[0].tiles[(out->area[1] / 8 + 1) * CT_SCENE_STRIDE + 1] & 0x3FFu, full_ = 0;
        for (unsigned v = 0; v < 8; v++) {
            unsigned at = out->layer[0].chr_base + e * 16 + v;
            full_ += (((out->vram[at & 0x7FFF] | out->vram[(at + 8) & 0x7FFF]) | (out->vram[at & 0x7FFF] | out->vram[(at + 8) & 0x7FFF]) >> 8) & 0xFF) == 0xFF;
        }
        if (full_ == 8)
            out->back_tiles = NULL;
    }
    if (out->map_id == 0x08D && out->layer[0].present) {   /* (a spare of its jar lies in a corner of the map) */
        static uint16_t tidy[2][CT_SCENE_STRIDE * CT_SCENE_STRIDE];
        for (int l = 0; l < 2; l++) {
            memcpy(tidy[l], out->layer[l].tiles, sizeof tidy[l]);
            for (int y = 30; y < 32; y++)
                for (int x = 0; x < 2; x++)
                    tidy[l][y * CT_SCENE_STRIDE + x] = tidy[l][y * CT_SCENE_STRIDE + 4];
            out->layer[l].tiles = tidy[l];
        }
    }
    if (out->map_id == 0x1D9 && out->layer[0].present) {   /* the time machine: its wings are kept beside it until it has them */
        static uint16_t hull[CT_SCENE_STRIDE * CT_SCENE_STRIDE];
        memcpy(hull, out->layer[0].tiles, sizeof hull);
        for (int y = 0; y < CT_SCENE_STRIDE; y++)
            for (int x = 32; x < CT_SCENE_STRIDE; x++)
                hull[y * CT_SCENE_STRIDE + x] = hull[0];
        out->layer[0].tiles = hull;
    }
    if (out->map_id == 0x1ED && out->layer[1].present) {   /* the great wave, as it comes up behind the shore */
        out->back_tiles = out->layer[1].tiles;
        out->back_w = 32;
        out->back_h = 64;
        out->back_chr = out->layer[1].chr_base;
        out->back_x = u16at(w, 0x1D8B), out->back_y = u16at(w, 0x1D8D);
        out->layer[1].present = 0;
    }
    if (out->map_id == 0x1AD && out->layer[1].present) {   /* the peak under the black sun: the sky is a picture with its own place */
        out->back_tiles = out->layer[1].tiles;
        out->back_w = 32;
        out->back_h = 64;
        static char flat[sizeof shapes[0]];   /* (seen from the front: a picture) */
        memset(flat, '_', sizeof flat);
        int sky_ = 0;   /* (no rim before there is a sky about it) */
        for (int c = 1; c < 128 && out->cgram; c++)
            sky_ += (out->cgram[c] & 31) + (out->cgram[c] >> 5 & 31) + (out->cgram[c] >> 10 & 31);
        out->back_disc[0] = 124, out->back_disc[1] = 6, out->back_disc[2] = 40;
        out->back_rim = (uint8_t)(sky_ < 80 ? 0 : sky_ > 4160 ? 255 : (sky_ - 80) / 16);
        out->back_x = u16at(w, 0x1D8B), out->back_y = u16at(w, 0x1D8D);
        out->layer[0].shapes = flat;
        out->back_chr = out->layer[1].chr_base;
        out->layer[1].present = 0;
    }
    out->cells = cells;
    /* The third layer: fog, light, water in front. As large as the map it
       lies on it; a smaller one repeats and has its own scroll. */
    unsigned ow = 2u * w[L1_W + 8], oh = 2u * w[L1_W + 10];
    out->overlay_w = out->overlay_h = 0;
    if ((w[L3_ON] & 1) && ow && oh && ow <= CT_SCENE_STRIDE && oh <= CT_SCENE_STRIDE) {
        out->overlay_w = (uint16_t)ow;
        out->overlay_h = (uint16_t)oh;
        int whole = ow >= 2 * mw && oh >= 2 * mh;
        out->overlay_x = whole ? out->camera_x : (int32_t)u16at(w, BG3_HOFS);
        out->overlay_y = whole ? out->camera_y : (int32_t)u16at(w, BG3_VOFS);
    }
    /* The spawn comes through a gate that the console cuts out of its picture. */
    if (!out->battle)
        out->spell = out->map_id == 0x60 || (out->map_id >= 0x4C && out->map_id <= 0x4E) ? CT_SPELL_DARK : 0;
    if (out->map_id == 0x6B)   /* (a band that the console doesn't show) */
        out->overlay_w = out->overlay_h = out->layer[2].present = 0;
    /* The barrier in the wood is drawn on it, a pyramid seen from before. */
    memset(out->prism, 0, sizeof out->prism);
    if (out->map_id == 0x2A && out->overlay_w && out->layer[2].present && (out->layer[2].tiles[12 * CT_SCENE_STRIDE + 15] & 0x3FF) == 0x47) {
        static const int16_t barrier[5] = {66, 134, 190, 222, 80};
        memcpy(out->prism, barrier, sizeof barrier);
        out->overlay_w = out->overlay_h = 0;
        out->layer[2].present = 0;
    }

    /* Objects, and the OAM entries each draws: a field sprite's pieces
       use tiles from its VRAM slot ($0D00: the slot's OAM tile number). */
    unsigned n = w[OBJ_COUNT] < CT_SCENE_MAX_OBJECTS ? w[OBJ_COUNT] : CT_SCENE_MAX_OBJECTS;
    unsigned leader = w[LEADER];
    out->player = 0xFF;
    out->n_objects = 0;
    int owner[64];   /* object index per slot tile group (tile9 >> 3), -1 none */
    memset(owner, -1, sizeof owner);
    for (unsigned i = 0; i < n; i++) {
        unsigned o = 2 * i, type = w[OBJ_TYPE + o];
        if ((type & 0x80) || type == 7)
            continue;
        ct_scene_object *ob = &out->object[out->n_objects];
        memset(ob, 0, sizeof *ob);
        ob->x = (int32_t)(u16at(w, OBJ_X + o) >> 4);
        ob->y = (int32_t)(u16at(w, OBJ_Y + o) >> 4);
        ob->facing = w[OBJ_FACING + o] <= 3 ? w[OBJ_FACING + o] : 0xFF;
        ob->party = type <= 2;
        ob->form = type == 4 ? form_of(w[OBJ_TYPE + 1 + o]) : CT_FORM_NONE;
        ob->eyes = type <= 3 || type == 5 || type == 6 ? eyes_of(type > 3, w[OBJ_TYPE + 1 + o]) : 0;
        ob->matter = type <= 6 ? matter_of(type <= 3 ? 0 : type == 4 ? 1 : 2, w[OBJ_TYPE + 1 + o]) : 0;
        if (w[OBJ_ACTIVE + o] & 0x80) {
            unsigned grp = (u16at(w, OBJ_SLOT_TILE + o) & 0x1F8) >> 3;
            if (owner[grp] < 0)
                owner[grp] = out->n_objects;
        }
        if (!(leader & 0x80) && leader == o)
            out->player = out->n_objects;
        slot_of[out->n_objects] = (int8_t)i;
        out->n_objects++;
    }
    n_slots = out->n_objects;
    if (out->oam)
        for (int e = 0; e < 128; e++) {
            unsigned w1 = out->oam[2 * e + 1], tile9 = w1 & 0x1FF;
            int k = owner[tile9 >> 3];
            if (k < 0)
                continue;
            /* Hidden entries (parked below the screen) draw nothing. */
            unsigned y = out->oam[2 * e] >> 8;
            unsigned size = out->obj_size[(out->oam[0x100 + e / 8] >> (2 * (e % 8) + 1)) & 1];
            if (y >= 224 && y + size <= 256)
                continue;
            ct_scene_object *ob = &out->object[k];
            if (ob->n_pieces < CT_SCENE_MAX_PIECES)
                ob->piece[ob->n_pieces++] = (uint8_t)e;
        }
    if (out->oam)
        join_pieces(out);
    whole_objects(w, out);
    loose_front(w, out);
    /* The cat in the sewer, that gives one away: the view draws it, as a life down there leaves one. */
    for (int k = 0; out->sewer && k < out->n_objects; k++) {
        unsigned o = 2u * (unsigned)slot_of[k];
        ct_scene_object *ob = &out->object[k];
        int id = w[OBJ_TYPE + 1 + o];
        if (w[OBJ_TYPE + o] != 4 || (id != 0x3B && id != 0x6A && id != 0x62))
            continue;
        int16_t *to = id == 0x3B ? out->cat : out->prop[id == 0x62];
        if (ob->n_pieces || ob->n_parts)
            to[0] = (int16_t)ob->x, to[1] = (int16_t)ob->y;
        for (int j = 0; j < ob->n_pieces; j++)
            out->sprite_gone[(ob->piece[j] & 127) / 32] |= 1u << (ob->piece[j] & 31);
        ob->n_pieces = ob->n_parts = 0;
    }
    field_effects(out);
    for (int k = 0; k < 4; k++)
        out->sprite_gone[k] |= waiting[k];
    field_scene = *out;
    have_field = 1;
    return 0;
}

/* Poses (module.h ct_module_pose_fn) from the sprite decoder (sprites.h):
   the key is kind << 16 | id << 8 | frame, the same pose on any map and
   in any slot; one sheet per sprite record (kind and id). The game
   mirrors 8x8 tiles inside a frame, never a whole frame, so a pose is
   never drawn flipped. */
int ct_game_pose(int obj, ct_scene_pose *out, uint8_t *rgba, int max)
{
    static const char *const kinds[4] = {"pc", "npc", "enemy", "other"};
    if (obj < 0 || obj >= n_slots)
        return -1;
    ct_sprite_info in;
    int r = rgba ? ct_sprite_frame(slot_of[obj], rgba, max, &in)
                 : ct_sprite_describe_step(slot_of[obj], whole_step[obj], &in);
    if (r || in.kind == CT_SPRITE_OTHER)
        return -1;
    memset(out, 0, sizeof *out);
    out->key = in.key | 1u << 24;   /* never 0 */
    out->sheet = (uint32_t)in.kind << 8 | in.id;
    out->w = in.w;
    out->h = in.h;
    out->origin_x = in.origin_x;
    out->origin_y = in.origin_y;
    snprintf(out->name, sizeof out->name, "%s%02x", kinds[in.kind & 3], in.id);
    return 0;
}
