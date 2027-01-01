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
static char shapes[2][CT_SCENE_STRIDE * 2 * CT_SCENE_MAX_CELLS];
static int have_shapes;
enum { BG3_HOFS = 0x1D8F, BG3_VOFS = 0x1D91 };   /* as BG1_HOFS (docs/SCENE.md A0.5) */
static ct_scene_cell cells[CT_SCENE_MAX_CELLS * CT_SCENE_MAX_CELLS];
static uint64_t last_hash;
static uint32_t generation;
/* The object slot of each object[] entry of the last field scene (poses). */
static int8_t slot_of[CT_SCENE_MAX_OBJECTS];
static int n_slots;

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
    uint8_t reach, flicker, kind;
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
    {0x03, 0x1BF, 8, 8, 140, FIRE},  {0x1B, 0x11B, 2, 3, 140, FIRE},  {0x1B, 0x10B, 2, 8, 140, FIRE},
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
                                                           lamp_tiles[k].reach, lamp_tiles[k].flicker, lamp_tiles[k].kind};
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
        [0x03] = CT_LIFE_FIREFLIES | CT_LIFE_LEAVES,
        [0x04] = CT_LIFE_DUST | CT_LIFE_SPIDERS, [0x24] = CT_LIFE_DUST | CT_LIFE_SPIDERS,
        [0x09] = CT_LIFE_DUST | CT_LIFE_CRAWLERS,
        [0x0B] = CT_LIFE_SPIDERS | CT_LIFE_BATS | CT_LIFE_MICE,
        [0x0C] = CT_LIFE_BATS | CT_LIFE_DRIPS | CT_LIFE_CRAWLERS,
        [0x0D] = CT_LIFE_FLOCKS,
        [0x0E] = CT_LIFE_BUTTERFLIES | CT_LIFE_LEAVES | CT_LIFE_PTEROS | CT_LIFE_FISH,
        [0x0F] = CT_LIFE_ASH | CT_LIFE_BATS,
        [0x13] = CT_LIFE_MICE | CT_LIFE_DRIPS | CT_LIFE_SPIDERS,
        [0x14] = CT_LIFE_FLOCKS | CT_LIFE_BIRDS | CT_LIFE_BUTTERFLIES | CT_LIFE_RED_LEAVES | CT_LIFE_FISH,
        [0x16] = CT_LIFE_FLOCKS | CT_LIFE_BUTTERFLIES, [0x1B] = CT_LIFE_FIREFLIES | CT_LIFE_BATS,
        [0x1E] = CT_LIFE_BATS | CT_LIFE_STORM,
        [0x21] = CT_LIFE_SPIDERS | CT_LIFE_MICE | CT_LIFE_DRIPS,
        [0x23] = CT_LIFE_SPIDERS | CT_LIFE_BATS, [0x28] = CT_LIFE_FLOCKS, [0x2D] = CT_LIFE_FLOCKS,
    };
    return tileset < 64 ? life[tileset] : 0;
}

static void build(const uint8_t *w, unsigned mw, unsigned mh)
{
    memset(tiles, 0, sizeof tiles);
    memset(cells, 0, sizeof cells);
    /* The location's record (docs/SCENE.md A0.1): byte 1 is its tileset. */
    int tileset = bus_rom()[0x360000 + 14 * (u16at(w, LOCATION) & 0x1FF) + 1];
    have_shapes = ct_shapes_of(tileset, 0) != NULL;
    find_lamps(w, tileset, mw, mh);
    for (unsigned y = 0; y < mh; y++)
        for (unsigned x = 0; x < mw; x++) {
            unsigned g = GRID + y * 256 + x, pb = w[g + 0xC0];
            unsigned over = 0;
            for (int l = 0; l < CT_SCENE_LAYERS; l++) {
                unsigned base;
                if (l < 2)   /* L1, L2: 9-bit index, bit 8 in the property byte */
                    base = META12 + metatile_at(w, l, x, y) * 8;
                else
                    base = META3 + w[g + 0x80] * 8;
                uint16_t *t = &tiles[l][(2 * y) * CT_SCENE_STRIDE + 2 * x];
                if (l < 2 && have_shapes) {
                    unsigned m = metatile_at(w, l, x, y);
                    const char *r = ct_shapes_of(tileset, (int)(m >> 4)) + 2 * (m & 15);
                    char *sh = &shapes[l][(2 * y) * CT_SCENE_STRIDE + 2 * x];
                    sh[0] = sh[1] = r[0];
                    sh[CT_SCENE_STRIDE] = sh[CT_SCENE_STRIDE + 1] = r[1];
                    const char *q4 = ct_shapes_quads(tileset, (int)m);
                    for (int q = 0; q4 && q < 4; q++)
                        sh[(q >> 1) * CT_SCENE_STRIDE + (q & 1)] = q4[q];
                }
                for (int q = 0; q < 4; q++) {   /* TL TR BL BR */
                    uint16_t e = (uint16_t)u16at(w, base + 2 * q);
                    t[(q >> 1) * CT_SCENE_STRIDE + (q & 1)] = e;
                    if (l < 2 && (e & 0x2000))
                        over = 1;
                }
            }
            unsigned cls = pb >> 2, a = w[PROPS + y * 256 + x], b = w[PROPS + 0x40 + y * 256 + x];
            ct_scene_cell *c = &cells[y * CT_SCENE_MAX_CELLS + x];
            c->cls = cell_class(cls);
            c->raw = (uint8_t)cls;
            c->plane = b & 3;
            c->flags = (over ? CT_CELL_OVERHEAD : 0) |
                       ((a & 0x10) || w[PROPS + 0x80 + y * 256 + x] != 0x80 ? CT_CELL_EVENT : 0);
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

/* The effects among the NPC sprites (by id, $1101). Smoke, dust, stars that
   fall and the like stay as they are drawn. */
static uint8_t effect_of(const uint8_t *w, unsigned i)
{
    static const uint8_t what[256] = {
        [0x56] = CT_FX_SHINE,       /* lightning about a gate */
        [0x57] = CT_FX_GATE, [0x58] = CT_FX_GATE_LOW, [0x97] = CT_FX_ORB,
        [0x70] = CT_FX_SHINE, [0x71] = CT_FX_SHINE, [0x79] = CT_FX_SHINE,   /* sparkles */
        [0x7C] = CT_FX_SHINE, [0x7F] = CT_FX_SHINE, [0x88] = CT_FX_SHINE, [0x96] = CT_FX_SHINE,
        [0xAB] = CT_FX_SHINE, [0xAD] = CT_FX_SHINE, [0xE7] = CT_FX_SHINE,
        [0x72] = CT_FX_FLAME, [0x73] = CT_FX_FIRE,
        [0x74] = CT_FX_BLAST, [0x75] = CT_FX_BLAST_BIG,
        [0x80] = CT_FX_SPLASH, [0x81] = CT_FX_ROCKET_GOLD, [0xD6] = CT_FX_ROCKET,
    };
    return w[OBJ_TYPE + 2 * i] == 4 ? what[w[OBJ_TYPE + 1 + 2 * i]] : CT_FX_NONE;
}

/* The objects the console's screen cuts off or doesn't show (its OAM has
   only what is on it): their whole pictures, from the source graphics.
   The 3D view shows more of the map than the console. */
static void whole_objects(const uint8_t *w, ct_scene *out)
{
    static uint16_t chr[CT_SCENE_MAX_OBJECTS * CT_SCENE_PART_WORDS];
    static uint16_t pal[CT_SCENE_MAX_OBJECTS * 16];
    out->part_chr = chr;
    out->part_pal = pal;
    for (int k = 0; k < out->n_objects; k++) {
        ct_scene_object *ob = &out->object[k];
        unsigned i = (unsigned)slot_of[k], o = 2 * i;
        int step = far_step(w, i);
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
        if (x >= 0 && y >= 0 && x + in.w <= 256 && y + in.h <= 224)
            continue;   /* all on the console's screen: its OAM entries */
        for (int j = 0; j < in.n_pieces && j < CT_SCENE_MAX_PARTS; j++) {
            unsigned pr = w[OBJ_PRIO + o + !in.piece[j].top] >> 4 & 3;
            ob->part[j].dx = (int8_t)in.piece[j].dx;
            ob->part[j].dy = (int8_t)in.piece[j].dy;
            ob->part[j].prio = (uint8_t)(pr || (w[OBJ_ACTIVE + o] & 0x80) ? pr : 2);   /* never set: not shown yet */
            for (int t = 0; t < 4; t++)
                ct_sprite_tile((int)i, in.piece[j].tile[t],
                               &chr[k * CT_SCENE_PART_WORDS + (4 * j + t) * 16]);
            ob->n_parts = (uint8_t)(j + 1);
        }
        /* Its colors as they are on the console now, if a palette there
           holds them (they fade, or are tinted), else as in the ROM. */
        int row = -1;
        for (unsigned q = 0; q < 128 && row < 0; q += 2)
            if ((w[OBJ_ACTIVE + q] & 0x80) && !(w[OBJ_TYPE + q] & 0x80) &&
                u16at(w, OBJ_PALETTE + q) == u16at(w, OBJ_PALETTE + o))
                row = w[OBJ_PAL_SLOT + q] >> 1 & 7;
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
enum { FIGHTERS = 11, FIGHTER_X = 0x1D0C, FIGHTER_Y = 0x1D23 };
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

static int battle_scene(const uint8_t *w, ct_scene *out)
{
    if (!have_field || u16at(w, LOCATION) != field_scene.map_id || !out->oam)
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
    }
    /* Entries that touch, in the same colors, are one picture. */
    int group[128], bx[128], by[128], bs[128];
    for (int e = 0; e < 128; e++) {
        bs[e] = piece_box(out, e, &bx[e], &by[e]);
        group[e] = e;
    }
    for (int moved = 1; moved;) {
        moved = 0;
        for (int a = 0; a < 128; a++)
            for (int b = a + 1; bs[a] && b < 128; b++) {
                if (!bs[b] || group[a] == group[b] ||
                    ((out->oam[2 * a + 1] ^ out->oam[2 * b + 1]) & 0x0E00) ||
                    bx[a] > bx[b] + bs[b] || bx[b] > bx[a] + bs[a] ||
                    by[a] > by[b] + bs[b] || by[b] > by[a] + bs[a])
                    continue;
                group[a] = group[b] = group[a] < group[b] ? group[a] : group[b];
                moved = 1;
            }
    }
    /* Each fighter's pictures keep to characters of its own: whose they are is
       learned where only one can be meant, and holds where two overlap. */
    static int8_t char_of[0x100];   /* fighter + 1 */
    static int stood_[FIGHTERS];
    int fresh = !in_battle;
    for (int k = 0; k < FIGHTERS; k++) {
        fresh |= stood_[k] != on[k] && on[k];
        stood_[k] = on[k];
    }
    if (fresh)
        memset(char_of, 0, sizeof char_of);
    in_battle = 1;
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
        unsigned chr = out->oam[2 * g + 1] & 0x1FF, pal = out->oam[2 * g + 1] >> 9 & 7;
        int may[FIGHTERS];   /* colors 5-7: the party's, 1-3: the enemies' */
        for (int k = 0; k < FIGHTERS; k++)
            may[k] = on[k] && !(k < 3 ? pal >= 1 && pal <= 3 : pal >= 5);
        for (int k = 0; k < FIGHTERS; k++)
            if (may[k] && fx[k] > x0 && fx[k] < x1 && fy[k] > y0 + 8 && fy[k] <= y1 + 8)
                whose[n++] = k;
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
        int made = chr >= 0x100 && (pal == 0 || pal == 4);
        if (made && out->n_objects < CT_SCENE_MAX_OBJECTS) {
            ct_scene_object *o = &out->object[out->n_objects];
            o->x = out->camera_x + (x0 + x1) / 2;
            o->y = n ? out->object[whose[0]].y + 1 : out->camera_y + y1;
            o->facing = 0xFF;
            o->fx = CT_FX_SHINE;
            o->lights = chr < 0x190;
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
        for (int e = 0; e < 128; e++) {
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
                char_of[c] = (int8_t)(k + 1);
            else if ((n > 1 || pal == 4) && learned >= 0 && on[learned])
                k = learned;
            ct_scene_object *o = &out->object[k];
            if (o->n_pieces < CT_SCENE_MAX_PIECES)
                o->piece[o->n_pieces++] = (uint8_t)e;
        }
    }
    /* Someone all in the flash's colors is lit up. */
    for (int k = 0; k < FIGHTERS; k++) {
        ct_scene_object *o = &out->object[k];
        int flash = o->n_pieces > 0;
        for (int j = 0; j < o->n_pieces; j++)
            flash &= (out->oam[2 * o->piece[j] + 1] >> 9 & 7) == 4;
        o->fx = flash ? CT_FX_SHINE : CT_FX_NONE;
    }
    return 0;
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

int ct_game_scene(ct_scene *out)
{
    const uint8_t *w = bus_wram();
    out->mode = CT_SCENE_OTHER;
    n_slots = 0;
    if (!memcmp(w + NMI_VECTOR, battle_nmi, sizeof battle_nmi))
        return battle_scene(w, out);
    in_battle = 0;
    if (memcmp(w + NMI_VECTOR, field_nmi, sizeof field_nmi))
        return ct_world_scene(out);   /* the world map, or nothing */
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
    h = fnv(h, w + LOCATION, 2);
    h = fnv(h, w + L1_W, 12);
    if (h != last_hash || !generation) {
        last_hash = h;
        generation++;
        build(w, mw, mh);
    }

    out->mode = CT_SCENE_FIELD;
    out->cell_px = 16;
    out->map_w = (uint16_t)mw;
    out->map_h = (uint16_t)mh;
    out->map_id = u16at(w, LOCATION) & 0x1FF;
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
    out->life = life_of(ts);
    if (out->map_id == 0x050 || out->map_id == 0x051)   /* the fair at night */
    {
        out->vapor = CT_VAPOR_LIGHTS;
        out->life = CT_LIFE_FIREFLIES;
    }
    out->vista = ts == 0x1E ? &night_castle : NULL;
    out->n_lamps = (uint16_t)n_lamps;
    out->lamp = lamps;
    out->water = ts == 0x0E ? 2 : memchr(wet, ts, sizeof wet) != NULL;
    out->camera_x = w[CAM_TX] * 8 + (u16at(w, BG1_HOFS) & 7);
    out->camera_y = w[CAM_TY] * 8 + (u16at(w, BG1_VOFS) & 7);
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
                 : ct_sprite_describe(slot_of[obj], &in);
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
