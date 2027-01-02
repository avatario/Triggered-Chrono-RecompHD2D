/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The world map scene (runtime/module.h CT_SCENE_WORLD, docs/SCENE.md
 * "World map" W1-W8): both BG layers' metatiles expanded to 8x8 tilemaps
 * over the whole 192 x 128 tile map, the terrain class of every 8 px
 * cell, the exits, the camera, the party and the BG3 cloud layer, read at
 * the frame edge. Called from scene.c; reads only.
 *
 * The terrain only says "blocked" for mountains, dense forest and the
 * shore band alike. The renderer tells them apart from the tile pixels
 * (frontend/hd2d/scene3d_world.c); relief[] below corrects the metatiles
 * that guess gets wrong, as a 3dSen profile would. */
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "module.h"

int ct_world_scene(ct_scene *out);

enum {
    NMI_VECTOR = 0x0500,
    LOCATION = 0x0100,             /* $1F0-$1F7: the world maps */
    PX_X = 0x0283, PX_Y = 0x0285,  /* the party, world px (u16) */
    BG1_HOFS = 0x0020, BG1_VOFS = 0x0026,
    BG3_HOFS = 0x0024, BG3_VOFS = 0x002A,   /* the NMI's shadow (D = 0) */
    DEFS_FG = 0x3000, DEFS_BG = 0x3800,     /* 256 metatiles x 4 tilemap words */
    MAP_FG = 0x4000, MAP_BG = 0x5800,       /* 96 x 64 metatile indices */
    PROPS = 0x7000,                /* 2 bytes per ground metatile: 4 nibbles */
    EXITS = 0x7E00, N_EXITS = 0x1B38,       /* 7-byte records */
    MW = 96, MH = 64,              /* metatiles */
    TW = 2 * MW, TH = 2 * MH,      /* tiles, cells */
    VRAM_BG2_MAP = 0x6800,         /* the ground around the view, 64 x 32 */
    VRAM_BG3_MAP = 0x7800,         /* $2109 = $79: 64 x 32 */
    CHR_BG12 = 0x2000, CHR_BG3 = 0x7000,
    PARTY_OAM_DX = 8, PARTY_OAM_DY = 17,    /* OAM position = foot - camera - this */
    LEADER_NODE = 0x0D70,          /* +$28: facing (W5) */
    TIME_MACHINE = 0x0294, BEASTS = 0x029E, /* bit 7: there is one, bit 6: the party is in the air on it */
    FLAT_SHADOW = 0x1EC,           /* its OBJ tiles: $1EC, and smaller $1EE */
    FLOATS = 34,                   /* how high the chained mountain is drawn over the land */
    CAPTION_Y = 184,               /* OAM entries from here down: the era caption */
};
static const uint8_t world_nmi[4] = {0x5C, 0x5E, 0x01, 0xC2};   /* JML $C2015E */

/* Metatiles the pixel guess gets wrong: (layer, index) -> class. Layer 1
   is the ground (BG2, $5800), 0 the overlay (BG1, $4000); the overlay's
   entry wins where both have one. Read from the 1000 A.D. map ($1F0);
   map 0 = every world map. Keep in sync with worldmap_probe.py's
   RELIEF (the scene_decode test compares the two). */
static const struct { uint16_t map; uint8_t layer, index, cls; } relief[] = {
    /* Guardia Castle on $1F0: grey-brown stone reads as mountain and its
       green-lit walls as forest; it stands on flat ground, as drawn. The
       metatiles are the castle's own (each used once on the map). */
    {0x1F0, 0, 161, CT_CELL_FLAT}, {0x1F0, 0, 162, CT_CELL_FLAT}, {0x1F0, 0, 163, CT_CELL_FLAT},
    {0x1F0, 0, 177, CT_CELL_FLAT}, {0x1F0, 0, 178, CT_CELL_FLAT}, {0x1F0, 0, 193, CT_CELL_FLAT},
    {0x1F0, 0, 194, CT_CELL_FLAT}, {0x1F0, 0, 195, CT_CELL_FLAT}, {0x1F0, 0, 196, CT_CELL_FLAT},
    {0x1F0, 1, 176, CT_CELL_FLAT}, {0x1F0, 1, 177, CT_CELL_FLAT}, {0x1F0, 1, 178, CT_CELL_FLAT},
    {0x1F0, 1, 179, CT_CELL_FLAT}, {0x1F0, 1, 180, CT_CELL_FLAT}, {0x1F0, 1, 193, CT_CELL_FLAT},
    {0x1F0, 1, 194, CT_CELL_FLAT}, {0x1F0, 1, 195, CT_CELL_FLAT}, {0x1F0, 1, 196, CT_CELL_FLAT},
    {0x1F0, 1, 209, CT_CELL_FLAT}, {0x1F0, 1, 210, CT_CELL_FLAT}, {0x1F0, 1, 211, CT_CELL_FLAT},
};

static const struct { uint16_t map; uint8_t index; char q[5]; } stands[] = {
#include "world_shapes.inc"
};

static uint16_t tiles[CT_SCENE_LAYERS][CT_SCENE_WORLD_STRIDE * TH];
static uint16_t ground[CT_SCENE_WORLD_STRIDE * TH];   /* BG2 as the console has it */
static char shapes[2][CT_SCENE_WORLD_STRIDE * TH];
static ct_scene_cell cells[CT_SCENE_WORLD_STRIDE * TH];
static uint64_t last_hash;
static uint32_t generation;

static unsigned u16at(const uint8_t *w, unsigned a) { return w[a] | w[a + 1] << 8; }

static uint64_t fnv(uint64_t h, const uint8_t *p, size_t n)
{
    for (size_t k = 0; k < n; k++)
        h = (h ^ p[k]) * 0x100000001B3ull;
    return h;
}

static uint8_t relief_of(unsigned map, int layer, unsigned index)
{
    for (size_t k = 0; k < sizeof relief / sizeof *relief; k++)
        if (relief[k].cls && relief[k].layer == layer && relief[k].index == index &&
            (!relief[k].map || relief[k].map == map))
            return relief[k].cls;
    return 0;
}

/* Nothing at all drawn by a cell: by its front metatile, its back one. */
static int blank(const uint8_t *w, unsigned fg, unsigned bg)
{
    int n = 0;
    for (unsigned q = 0; q < 8; q++)
        n |= w[DEFS_BG + bg * 8 + q] | (fg ? w[DEFS_FG + fg * 8 + q] : 0);
    return !n;
}

static void build(const uint8_t *w, unsigned map)
{
    memset(tiles[0], 0, sizeof tiles[0]);
    memset(tiles[1], 0, sizeof tiles[1]);
    memset(cells, 0, sizeof cells);
    memset(shapes, '.', sizeof shapes);
    const char *shape_of[256] = {0};
    for (size_t k = 0; k < sizeof stands / sizeof *stands; k++)
        if (stands[k].map == map)
            shape_of[stands[k].index] = stands[k].q;
    /* A map painted only in part, from its left: past that it goes on turned
       round, so that its coasts close, and else there is open sea (the one
       cell, all water, there is most of). */
    unsigned wide = 0, sea = 0, count[256] = {0};
    for (unsigned k = 0; k < MH * MW; k++) {
        unsigned b = w[MAP_BG + k];
        if (blank(w, w[MAP_FG + k], b))
            continue;
        wide = k % MW + 1 > wide ? k % MW + 1 : wide;
        if (!w[MAP_FG + k] && (w[PROPS + 2 * b] & w[PROPS + 2 * b + 1] & 0x22) == 0x22)
            sea = ++count[b] > count[sea] ? b : sea;
    }
    for (unsigned my = 0; my < MH; my++)
        for (unsigned mx = 0; mx < MW; mx++) {
            unsigned fg = w[MAP_FG + my * MW + mx], bg = w[MAP_BG + my * MW + mx], own = bg, turned = 0;
            if (wide > 32 && wide < MW - 4 && count[sea] > 40 && blank(w, fg, bg)) {
                unsigned from = mx >= wide && mx < 2 * wide ? 2 * wide - 1 - mx : MW;
                turned = from < MW && !blank(w, w[MAP_FG + my * MW + from], w[MAP_BG + my * MW + from]);
                fg = turned ? w[MAP_FG + my * MW + from] : 0;
                bg = turned ? w[MAP_BG + my * MW + from] : sea;
            }
            uint8_t cls_fg = fg ? relief_of(map, 0, fg) : 0, cls_bg = relief_of(map, 1, bg);
            for (unsigned q = 0; q < 4; q++) {   /* TL TR BL BR */
                unsigned x = 2 * mx + (q & 1), y = 2 * my + (q >> 1), at = y * CT_SCENE_WORLD_STRIDE + x, from = q ^ turned;
                uint16_t ef = fg ? (uint16_t)(u16at(w, DEFS_FG + fg * 8 + 2 * from) ^ turned << 14) : 0;
                uint16_t eb = (uint16_t)(u16at(w, DEFS_BG + bg * 8 + 2 * from) ^ turned << 14);
                tiles[0][at] = ef;
                if (fg && shape_of[fg])
                    shapes[0][at] = shape_of[fg][from];
                tiles[1][at] = eb;
                ground[at] = (uint16_t)u16at(w, DEFS_BG + own * 8 + 2 * q);
                /* BG2's tiles in front of BG1's (a mountain before the
                   clouds, in the opening): the one is what stands there,
                   the other what is behind it. */
                if (fg && eb & 0x2000 && !(ef & 0x2000)) {
                    tiles[0][at] = eb;
                    tiles[1][at] = ef;
                }
                /* The castle's front walls ($1F0, $1F1) are in the ground's layer. */
                if (map <= 0x1F1 && !fg && bg >= 176 && bg <= 180)
                    shapes[1][at] = 'C';
                /* Terrain: from the ground metatile, a nibble per tile. */
                unsigned b = w[PROPS + bg * 2 + (y & 1)], n = from & 1 ? b & 15 : b >> 4;
                ct_scene_cell *c = &cells[at];
                c->raw = (uint8_t)n;
                if (n & 2)
                    c->cls = CT_CELL_WATER;
                else if (n & 1)
                    c->cls = cls_fg ? cls_fg : cls_bg ? cls_bg : CT_CELL_SOLID;
                else
                    c->cls = CT_CELL_FLOOR;
                c->flags = (uint8_t)((n & 4 ? CT_CELL_COVER : 0) |
                                     ((ef | eb) & 0x2000 ? CT_CELL_OVERHEAD : 0));
            }
        }
    /* Exits: the metatile under the party (W6). */
    unsigned n = w[N_EXITS];
    for (unsigned i = 0; i < n && i < 128; i++) {
        const uint8_t *r = w + EXITS + 7 * i;
        unsigned mx = r[0] & 0x7F, my = r[1] & 0x3F;
        if (!(r[0] & 0x80) || mx >= MW || my >= MH)
            continue;
        for (unsigned q = 0; q < 4; q++)
            cells[(2 * my + (q >> 1)) * CT_SCENE_WORLD_STRIDE + 2 * mx + (q & 1)].flags |=
                CT_CELL_EVENT;
    }
}

/* Whether OAM entry e is a flat piece of black: a shadow painted under what floats. */
static int flat_black(const ct_scene *s, int e)
{
    unsigned w1 = s->oam[2 * e + 1], base = s->obj_chr[w1 >> 8 & 1], pal = 128 + (w1 >> 9 & 7) * 16, n = 0;
    for (unsigned y = 0; y < 16; y++)
        for (unsigned x = 0; x < 16; x++) {
            unsigned t = ((((w1 & 0xFF) >> 4) + (y >> 3)) << 4) | (((w1 & 15) + (x >> 3)) & 15), a = base + t * 16 + (y & 7), b = 7 - (x & 7);
            unsigned p = s->vram[a & 0x7FFF], q = s->vram[(a + 8) & 0x7FFF];
            unsigned c = (p >> b & 1) | (p >> (8 + b) & 1) << 1 | (q >> b & 1) << 2 | (q >> (8 + b) & 1) << 3;
            if (!c)
                continue;
            unsigned k = s->cgram[pal + c];
            if ((k & 31) > 1 || (k >> 5 & 31) > 1 || (k >> 10 & 31) > 1)
                return 0;
            n++;
        }
    return n > 0;
}

/* How much of the ground the console shows (percent) is the map's, with the
   screen's top left at (x, y). */
static int shown_at(const ct_scene *s, int x, int y)
{
    int n = 0, same = 0;
    x >>= 3;
    y >>= 3;
    for (int v = 1; v < 28; v += 2)
        for (int u = 1 + (v >> 1 & 1); u < 32; u += 2, n++) {
            unsigned tx = (unsigned)(x + u) & 63, ty = (unsigned)(y + v) & 31;
            same += s->vram[VRAM_BG2_MAP + (tx >> 5) * 1024 + ty * 32 + (tx & 31)] ==
                    ground[(y + v + TH) % TH * CT_SCENE_WORLD_STRIDE + (x + u + TW) % TW];
        }
    return 100 * same / n;
}

/* The word and bit of pixel (u, v) of the 16 x 16 sprite e; its color, 0: clear. */
unsigned ct_sprite_px(const ct_scene *s, const uint16_t *vram, int e, int u, int v, unsigned *word, unsigned *bit)
{
    unsigned w1 = s->oam[2 * e + 1];
    unsigned x = w1 & 0x4000 ? 15u - (unsigned)u : (unsigned)u, y = w1 & 0x8000 ? 15u - (unsigned)v : (unsigned)v;
    unsigned t = (((w1 >> 4 & 15) + (y >> 3)) & 15) << 4 | ((w1 + (x >> 3)) & 15);
    *word = (s->obj_chr[w1 >> 8 & 1] + t * 16 + (y & 7)) & 0x7FFF;
    *bit = 7 - (x & 7);
    unsigned p = vram[*word] >> *bit, q = vram[(*word + 8) & 0x7FFF] >> *bit;
    return (p & 1) | (p >> 8 & 1) << 1 | (q & 1) << 2 | (q >> 8 & 1) << 3;
}

/* A sprite of the lowest priority is behind both of the land's layers, and
   the ground has no holes: it is never seen. But it hides the sprites after
   it, whatever theirs, and there the ground shows: a stencil (what breaks out
   of the ground is cut off at it). So they are cut in a copy of the tiles. */
static void stencils(ct_scene *out)
{
    static uint16_t cut[0x8000];
    int ex[128], ey[128], under[128], n = 0, x0 = 256, x1 = 0, y0 = 224, pal = -1;
    out->erupt_w = 0;
    out->n_thrown = 0;
    if (!out->oam || !out->vram)
        return;
    for (int e = 0; e < 128; e++) {
        ex[e] = (int)(out->oam[2 * e] & 0xFF) - (out->oam[0x100 + e / 8] >> (2 * (e % 8)) & 1 ? 256 : 0);
        ey[e] = (int)(out->oam[2 * e] >> 8);
        under[e] = ey[e] < 224 && ex[e] > -16 && !(out->oam[2 * e + 1] >> 12 & 3);
        if (under[e])
            out->sprite_off[e / 32] |= 1u << (e % 32), n++, x0 = ex[e] < x0 ? ex[e] : x0, x1 = ex[e] + 16 > x1 ? ex[e] + 16 : x1, y0 = ey[e] < y0 ? ey[e] : y0;
    }
    if (!n)
        return;
    memcpy(cut, out->vram, sizeof cut);
    for (int e = 1; e < 128; e++) {
        if (under[e] || ey[e] >= 224 || ex[e] <= -16)
            continue;
        uint16_t gone[16] = {0};
        int shared = 0, lost = 0, all = 0;
        unsigned w, b;
        for (int k = 0; k < e; k++) {
            int dx = ex[e] - ex[k], dy = ey[e] - ey[k];
            if (!under[k] || abs(dx) >= 16 || abs(dy) >= 16)
                continue;
            for (int v = 0; v < 16; v++)
                for (int u = 0; u < 16; u++)
                    if (u + dx >= 0 && u + dx < 16 && v + dy >= 0 && v + dy < 16 && ct_sprite_px(out, out->vram, k, u + dx, v + dy, &w, &b))
                        gone[v] |= (uint16_t)(1u << u);
        }
        for (int v = 0; v < 16; v++)
            for (int u = 0; u < 16; u++)
                if (ct_sprite_px(out, out->vram, e, u, v, &w, &b))
                    all++, lost += gone[v] >> u & 1;
        if (!lost)
            continue;
        pal = (int)(out->oam[2 * e + 1] >> 9 & 7);
        for (int k = 0; k < 128; k++)
            shared |= k != e && ey[k] < 224 && !((out->oam[2 * k + 1] ^ out->oam[2 * e + 1]) & 0x1FF);
        if (lost == all || (shared && 2 * lost > all))
            out->sprite_off[e / 32] |= 1u << (e % 32);
        else if (!shared)
            for (int v = 0; v < 16; v++)
                for (int u = 0; u < 16; u++)
                    if (gone[v] >> u & 1) {
                        ct_sprite_px(out, out->vram, e, u, v, &w, &b);
                        cut[w] &= (uint16_t)~(0x101u << b);
                        cut[(w + 8) & 0x7FFF] &= (uint16_t)~(0x101u << b);
                    }
    }
    out->vram = cut;
    /* Fire, if its colors are: red, and no blue. */
    unsigned r = 0, b = 0;
    for (int k = 1; k < 16 && pal >= 0 && out->cgram; k++)
        r += out->cgram[128 + pal * 16 + k] & 31, b += out->cgram[128 + pal * 16 + k] >> 10 & 31;
    if (r < 100 || r < 2 * b || n < 3)
        return;
    out->erupt_x = (int16_t)(((out->camera_x + (x0 + x1) / 2) % (16 * MW) + 16 * MW) % (16 * MW));
    out->erupt_y = (int16_t)(((out->camera_y + y0) % (16 * MH) + 16 * MH) % (16 * MH));
    out->erupt_w = (int16_t)(x1 - x0);
    for (int e = 0; e < 128 && out->n_thrown < 24; e++) {
        int x = ex[e] + 8 - (x0 + x1) / 2, up = y0 - ey[e] - 8, all = 0;
        unsigned w, bit;
        if (under[e] || ey[e] >= 224 || ex[e] <= -16 || (int)(out->oam[2 * e + 1] >> 9 & 7) != pal || up < 18 || abs(x) > 90)
            continue;
        for (int k = 0; k < 64; k++)
            all += ct_sprite_px(out, cut, e, 2 * (k & 7), 2 * (k >> 3), &w, &bit) > 0;
        if (!all)
            continue;
        out->thrown[out->n_thrown].x = (int16_t)x;
        out->thrown[out->n_thrown].up = (int16_t)up;
        out->thrown[out->n_thrown++].size = (int16_t)(all > 20 ? 8 : 4);
    }
}

/* The ship as it leaps through time: it goes off one side of the screen and
   comes in from the other, with copies of itself behind it every other frame.
   A wider view sees past the console's sides, where no sprites can be: there
   the game's place for it says where it and its copies are. Its pieces there
   are entries nobody uses, in a copy of the OAM. */
enum { SHIP_X = 0x0CC4, GHOSTS = 14, SIDE = 232, OUT = 124, GHOST_X = 100 };
static int ghost_at[GHOSTS], n_ghosts, ghost_y, ghost_e[GHOSTS][3];
static void past_the_sides(const uint8_t *w, ct_scene *out)
{
    static struct { uint16_t attr; int dx, y; } part[3];
    static int known, gone;
    static uint32_t map;
    static uint16_t oam[0x110];
    n_ghosts = 0;
    if (!out->oam || !out->vram)
        return;
    int at = (w[SHIP_X] | w[SHIP_X + 1] << 8) - out->camera_x, n = 0, e3[4];
    at = ((at + 768) % 1536 + 1536) % 1536 - 768;
    if (map != out->map_id)
        known = 0;
    map = out->map_id;
    for (int e = 0; e < 128 && n < 4; e++) {
        int x = (int)(out->oam[2 * e] & 0xFF) - (out->oam[0x100 + e / 8] >> (2 * (e % 8)) & 1 ? 256 : 0), y = out->oam[2 * e] >> 8;
        if (y < 180 && abs(x - at + 8) < 14)
            e3[n++] = e;
    }
    if (at > 40 && at < 200 && n == 3) {    /* all of it, where its place says: its looks */
        int lo = 999, hi = -999;
        for (int k = 0; k < 3; k++) {
            part[k].attr = out->oam[2 * e3[k] + 1];
            part[k].dx = (int)(out->oam[2 * e3[k]] & 0xFF) - at;
            part[k].y = out->oam[2 * e3[k]] >> 8;
            lo = part[k].dx < lo ? part[k].dx : lo, hi = part[k].dx > hi ? part[k].dx : hi;
        }
        known = hi - lo == 16 && !(part[0].attr == part[1].attr || part[1].attr == part[2].attr);
        gone = 0;
    }
    if (!known || (at > 16 && at < SIDE - 8 && gone > 90))
        return;
    gone = at < -OUT || at > 256 + OUT ? gone + 1 : gone;
    if (gone > 600) {
        known = 0;
        return;
    }
    /* Its own sprites: those near the sides go, all of a copy comes back. */
    int copies = 0;
    memcpy(oam, out->oam, sizeof oam);
    for (int e = 0; e < 128; e++) {
        int x = (int)(oam[2 * e] & 0xFF) - (oam[0x100 + e / 8] >> (2 * (e % 8)) & 1 ? 256 : 0), y = oam[2 * e] >> 8;
        for (int k = 0; k < 3; k++)
            if (y == part[k].y && oam[2 * e + 1] == part[k].attr && x > -16) {
                int p = x - part[k].dx;
                copies |= abs(p - at) > 4;
                if (p > SIDE - 8 || p < 17)
                    oam[2 * e] = 0xF000u;
            }
    }
    if (at < 0 && !copies)      /* (none of them on the screen yet: every other step) */
        copies = (at & 15) == 8;
    for (int p = at, k = 0; n_ghosts < GHOSTS && k < 48 && (!k || copies); k++, p -= 16)
        if ((p > SIDE - 8 && p < 256 + OUT) || (at < 128 && p < 17 && p > -OUT))
            ghost_at[n_ghosts++] = p;
    int e = 0, m = 0;
    for (; m < n_ghosts; m++)
        for (int k = 0; k < 3; k++) {
            while (e < 128 && (oam[2 * e] >> 8) < 0xE0)
                e++;
            if (e == 128) {
                n_ghosts = m;
                break;
            }
            oam[2 * e] = (uint16_t)((GHOST_X + part[k].dx) | part[k].y << 8);
            oam[2 * e + 1] = part[k].attr;
            oam[0x100 + e / 8] &= (uint16_t)~(1u << (2 * (e % 8)));
            ghost_e[m][k] = e;
        }
    ghost_y = 0;
    for (int k = 0; k < 3; k++)
        ghost_y = part[k].y + 16 > ghost_y ? part[k].y + 16 : ghost_y;
    for (int i = 0; i < n_ghosts; i++)      /* (no one's sprites until ghosts() takes them) */
        for (int k = 0; k < 3; k++)
            out->sprite_off[ghost_e[i][k] / 32] |= 1u << (ghost_e[i][k] % 32);
    out->oam = oam;
}
static void ghosts(ct_scene *out)
{
    for (int i = 0; i < n_ghosts && out->n_objects < CT_SCENE_MAX_OBJECTS; i++) {
        int k = out->n_objects++;
        ct_scene_object *o = &out->object[k];
        memset(o, 0, sizeof *o);
        o->facing = 0xFF;
        o->x = ((out->camera_x + ghost_at[i] - 8) % (16 * MW) + 16 * MW) % (16 * MW);
        o->y = ((out->camera_y + ghost_y) % (16 * MH) + 16 * MH) % (16 * MH);
        out->moved_x[k] = (int16_t)(ghost_at[i] - GHOST_X);
        for (int j = 0; j < 3; j++) {
            o->piece[o->n_pieces++] = (uint8_t)ghost_e[i][j];
            out->sprite_off[ghost_e[i][j] / 32] &= ~(1u << (ghost_e[i][j] % 32));
        }
    }
}

int ct_world_scene(ct_scene *out)
{
    const uint8_t *w = bus_wram();
    out->mode = CT_SCENE_OTHER;
    unsigned map = u16at(w, LOCATION) & 0x1FF;
    if (memcmp(w + NMI_VECTOR, world_nmi, sizeof world_nmi) || map < 0x1F0 || map > 0x1F7)
        return -1;

    uint64_t h = fnv(0xCBF29CE484222325ull, w + DEFS_FG, 0x4000);   /* defs and both maps */
    h = fnv(h, w + PROPS, 512);
    h = fnv(h, w + N_EXITS, 1);
    h = fnv(h, w + EXITS, 7 * (w[N_EXITS] < 128 ? w[N_EXITS] : 128));
    h = fnv(h, w + LOCATION, 2);
    if (h != last_hash || !generation) {
        last_hash = h;
        generation++;
        build(w, map);
    }

    out->mode = CT_SCENE_WORLD;
    out->cell_px = 8;
    out->map_w = TW;
    out->map_h = TH;
    out->map_id = map;
    out->map_generation = generation;
    int px = (int)u16at(w, PX_X), py = (int)u16at(w, PX_Y);
    out->camera_x = ((px - 128) % (16 * MW) + 16 * MW) % (16 * MW);
    out->camera_y = ((py - 112) % (16 * MH) + 16 * MH) % (16 * MH);
    /* The console's own scroll (mod 512, the tilemap's size) where it isn't
       the party's: the opening pans from the pier to the fair. Which 512 it
       is in: the one nearest the last frame's. */
    {
        static int last_x, last_y, last_map = -1, pan;
        int dx = ((int)u16at(w, BG1_HOFS) - out->camera_x) & 511;
        int dy = ((int)u16at(w, BG1_VOFS) - out->camera_y) & 511;
        dx = dx > 255 ? dx - 512 : dx;
        dy = dy > 255 ? dy - 512 : dy;
        int off = abs(dx) > 8 || abs(dy) > 8;
        if (last_map != (int)map || (!dx && !dy))
            pan = 0;
        if (off || pan) {
            int rx = pan ? last_x : out->camera_x, ry = pan ? last_y : out->camera_y;
            dx = ((int)u16at(w, BG1_HOFS) - rx) & 511;
            dy = ((int)u16at(w, BG1_VOFS) - ry) & 511;
            out->camera_x = (rx + (dx > 255 ? dx - 512 : dx) + 16 * MW) % (16 * MW);
            out->camera_y = (ry + (dy > 255 ? dy - 512 : dy) + 16 * MH) % (16 * MH);
            pan = 1;
        }
        /* The opening shows maps the party isn't on, and no frame before the
           first tells where: the tiles on the screen do. */
        if (out->vram && shown_at(out, out->camera_x, out->camera_y) < 60) {
            int most = 0, sx = (int)u16at(w, BG1_HOFS) & 511, sy = (int)u16at(w, BG1_VOFS) & 511;
            for (int k = 0; k < 6; k++) {
                int x = sx + k % 3 * 512, y = sy + k / 3 * 512, m = shown_at(out, x, y);
                if (m > most) {
                    most = m;
                    out->camera_x = x;
                    out->camera_y = y;
                }
            }
            if (most < 35) {   /* it isn't the map at all: a painting of its own, or nothing yet */
                last_map = -1;
                out->mode = CT_SCENE_OTHER;
                return -1;
            }
            pan = 1;
        }
        last_x = out->camera_x;
        last_y = out->camera_y;
        last_map = (int)map;
    }
    out->cells = cells;
    out->wrap = 1;
    memset(out->sprite_off, 0, sizeof out->sprite_off);
    out->n_flyers = 0;
    out->erupt_w = 0;
    out->lift = 0;
    static const uint32_t life[8] = {CT_LIFE_FLOCKS | CT_LIFE_LEAPERS, CT_LIFE_FLOCKS | CT_LIFE_LEAPERS, 0,
                                     CT_LIFE_PTEROS | CT_LIFE_LEAPERS | CT_LIFE_DINOSAURS, 0, CT_LIFE_FLOCKS, 0, CT_LIFE_FLOCKS};
    static const uint8_t climate[8] = {CT_CLIMATE_FAIR, CT_CLIMATE_MISTY, CT_CLIMATE_RUINED, CT_CLIMATE_PRIMEVAL,
                                       CT_CLIMATE_FROZEN, CT_CLIMATE_ENCHANTED, CT_CLIMATE_FROZEN, CT_CLIMATE_DOOMED};
    out->climate = climate[map & 7];
    out->sky_art = map == 0x1F5 ? 7 : 0;
    out->sky_line = 344;
    memset(out->sky_ink, 0, sizeof out->sky_ink);
    out->sky_ink[6] = 0xFFFF;
    out->life = life[map & 7];
    out->mood = map == 0x1F2 || map == 0x1F4 || map == 0x1F6 ? CT_MOOD_GLOOM : CT_MOOD_DAY;   /* (under a dark sky) */

    /* The clouds: BG3's 64 x 32 tilemap (two 32 x 32 screens side by
       side), from VRAM as the console has it, half-added (W1: $2131 =
       $44), scrolled on their own. */
    for (unsigned y = 0; y < 32; y++)
        for (unsigned x = 0; x < 64; x++)
            tiles[2][y * CT_SCENE_WORLD_STRIDE + x] =
                out->vram ? out->vram[(VRAM_BG3_MAP + (x >> 5) * 1024 + y * 32 + (x & 31)) & 0x7FFF]
                          : 0;
    out->overlay_blend = 8;
    out->overlay_w = 64;
    out->overlay_h = 32;
    out->overlay_x = (int32_t)(u16at(w, BG3_HOFS) & 511);
    out->overlay_y = (int32_t)(u16at(w, BG3_VOFS) & 255);
    for (int l = 0; l < CT_SCENE_LAYERS; l++)
        out->layer[l] = (ct_scene_layer){
            .present = 1,
            .bpp = l < 2 ? 4 : 2,
            .chr_base = l < 2 ? CHR_BG12 : CHR_BG3,
            .pal_base = 0,
            .tiles = tiles[l],
            .shapes = l < 2 ? shapes[l] : NULL,
        };

    /* The party: the OAM entries at its sprite's place (W5: the leader's
       16x16 piece is at its foot - camera - (8, 17)). */
    out->n_objects = 1;
    out->player = 0;
    ct_scene_object *ob = &out->object[0];
    memset(ob, 0, sizeof *ob);
    ob->x = px % (16 * MW);
    ob->y = py % (16 * MH);
    ob->facing = w[LEADER_NODE + 0x28] <= 3 ? w[LEADER_NODE + 0x28] : 0xFF;
    if (!out->oam)
        return 0;
    memset(out->moved_x, 0, sizeof out->moved_x);
    stencils(out);
    past_the_sides(w, out);
    int ex[128], ey[128], vis[128], cap[128];
    for (int e = 0; e < 128; e++) {
        unsigned w0 = out->oam[2 * e];
        ex[e] = (int)(w0 & 0xFF) | ((out->oam[0x100 + e / 8] >> (2 * (e % 8))) & 1) << 8;
        if (ex[e] >= 256)
            ex[e] -= 512;
        ey[e] = (int)(w0 >> 8);
        /* The caption plate: tiles $180 up, on the bottom rows. The ferry
           sails down there too, and must not be cut at that line. */
        cap[e] = ey[e] >= CAPTION_Y && (out->oam[2 * e + 1] & 0x1FF) >= 0x180;
        vis[e] = ey[e] < 224 && ex[e] > -16 && !(out->sprite_off[e / 32] >> (e % 32) & 1);   /* all pieces 16 x 16 here (OBSEL $60) */
    }
    for (int e = 0; e < 128; e++)   /* (nor is the lower half of something that reaches down there) */
        for (int k = 0; k < 128 && cap[e]; k++)
            if (vis[k] && !cap[k] && ex[k] == ex[e] && ey[k] == ey[e] - 16 && !((out->oam[2 * k + 1] ^ out->oam[2 * e + 1]) & 0x0E00))
                cap[e] = 0;
    /* In the air: the flat shadows are out, and mark the places below. */
    static float lift;
    int shade[CT_SCENE_MAX_FLYERS], n_shade = 0;
    if ((w[TIME_MACHINE] & 0xC0) == 0xC0 || (w[BEASTS] & 0xC0) == 0xC0)
        for (int e = 0; e < 128; e++)
            if (vis[e] && !cap[e] && (out->oam[2 * e + 1] & 0x1FD) == FLAT_SHADOW) {
                out->sprite_off[e / 32] |= 1u << (e % 32);
                vis[e] = 0;
                if (n_shade < CT_SCENE_MAX_FLYERS)
                    shade[n_shade++] = e;
            }
    int floats = 0;   /* the chained mountain: its shadow is a real one too */
    if (out->climate == CT_CLIMATE_FROZEN && out->vram && out->cgram)
        for (int e = 0; e < 128; e++)
            if (vis[e] && !cap[e] && flat_black(out, e)) {
                out->sprite_off[e / 32] |= 1u << (e % 32);
                vis[e] = 0;
                floats++;
            }
    int taken[128] = {0};
    int sx = 128 - PARTY_OAM_DX, sy = 112 - PARTY_OAM_DY;
    for (int e = 0; e < 128 && ob->n_pieces < CT_SCENE_MAX_PIECES; e++)
        /* The 16 x 16 piece, and any piece on top of it (a 32 px tall pose). */
        if (vis[e] && ex[e] == sx && (ey[e] == sy || ey[e] == sy - 16)) {
            ob->piece[ob->n_pieces++] = (uint8_t)e;
            vis[e] = 0;
        }
    /* The other sprites in the play area (the ferry, people): one object
       per group of touching pieces, standing at the group's bottom middle.
       The era caption (y = 192, W5)
       belongs to no object: the renderer lays them flat over the picture. */
    for (int e = 0; e < 128 && out->n_objects < CT_SCENE_MAX_OBJECTS; e++) {
        if (!vis[e] || cap[e])
            continue;
        ct_scene_object *o = &out->object[out->n_objects++];
        memset(o, 0, sizeof *o);
        o->facing = 0xFF;
        o->piece[o->n_pieces++] = (uint8_t)e;
        vis[e] = 0;
        int x0 = ex[e], x1 = ex[e] + 16, y1 = ey[e] + 16;
        /* (one figure can have more pieces than an object holds, the chained
           mountain does: then several objects, all standing where it stands) */
        uint8_t all[128];
        int n_all = 1;
        all[0] = (uint8_t)e;
        for (int grew = 1; grew;) {
            grew = 0;
            for (int k = 0; k < 128 && n_all < 128; k++) {
                /* (A piece just off the bottom counts: the group's foot must
                   not move as it leaves the screen.) */
                int below = ey[k] > 224 && ey[k] < 240 && ex[k] > -16 && !taken[k] &&
                            !((out->oam[2 * k + 1] ^ out->oam[2 * e + 1]) & 0x0E00);
                if ((!vis[k] && !below) || cap[k])
                    continue;
                for (int j = 0; j < n_all; j++) {
                    int p = all[j];
                    if (ex[k] <= ex[p] + 16 && ex[k] + 16 >= ex[p] && ey[k] <= ey[p] + 16 &&
                        ey[k] + 16 >= ey[p]) {
                        all[n_all++] = (uint8_t)k;
                        vis[k] = 0;
                        taken[k] = 1;
                        x0 = ex[k] < x0 ? ex[k] : x0;
                        x1 = ex[k] + 16 > x1 ? ex[k] + 16 : x1;
                        y1 = ey[k] + 16 > y1 ? ey[k] + 16 : y1;
                        grew = 1;
                        break;
                    }
                }
            }
        }
        /* People who touch are each one of their own, told by their colors:
           the first one's pieces stay, the others' are found again after. */
        int mixed = 0;
        #define COLORS(p) (out->oam[2 * (p) + 1] & 0x0E00)
        for (int j = 1; j < n_all; j++)
            mixed |= COLORS(all[j]) != COLORS(e);
        if (mixed && n_all <= 9) {
            int kept = 1;
            x0 = ex[e], x1 = ex[e] + 16, y1 = ey[e] + 16;
            for (int j = 1; j < n_all; j++) {
                int p = all[j], on = 0;
                for (int i = 0; i < kept && COLORS(p) == COLORS(e); i++)   /* (two can wear the same) */
                    on |= abs(ex[p] - ex[all[i]]) < 16 && abs(ey[p] - ey[all[i]]) <= 16;
                if (on) {
                    all[kept++] = (uint8_t)p;
                    x0 = ex[p] < x0 ? ex[p] : x0;
                    x1 = ex[p] + 16 > x1 ? ex[p] + 16 : x1;
                    y1 = ey[p] + 16 > y1 ? ey[p] + 16 : y1;
                } else {
                    vis[p] = ey[p] < 224;
                    taken[p] = 0;
                }
            }
            n_all = kept;
        }
        #undef COLORS
        o->x = ((out->camera_x + (x0 + x1) / 2) % (16 * MW) + 16 * MW) % (16 * MW);
        o->y = ((out->camera_y + y1) % (16 * MH) + 16 * MH) % (16 * MH);
        if (floats > 3 && n_all > 12)
            o->z = -FLOATS;
        for (int j = 1; j < n_all; j++) {
            if (o->n_pieces == CT_SCENE_MAX_PIECES) {
                if (out->n_objects == CT_SCENE_MAX_OBJECTS)
                    break;
                ct_scene_object *more = &out->object[out->n_objects++];
                *more = *o;
                more->n_pieces = 0;
                o = more;
            }
            o->piece[o->n_pieces++] = all[j];
        }
    }
    float want = 0;
    for (int k = 0; k < n_shade; k++) {
        /* Whose it is: the group over it. */
        int cx = ex[shade[k]] + 8, cy = ey[shade[k]] + 8, best = -1, near_ = 15, up = 0;
        for (int j = 1; j < out->n_objects; j++) {
            const ct_scene_object *o = &out->object[j];
            int x0 = 999, x1 = -999, y0 = 999, y1 = -999, used = 0;
            for (int i = 0; i < o->n_pieces; i++) {
                int p = o->piece[i];
                x0 = ex[p] < x0 ? ex[p] : x0;
                x1 = ex[p] + 16 > x1 ? ex[p] + 16 : x1;
                y0 = ey[p] < y0 ? ey[p] : y0;
                y1 = ey[p] + 16 > y1 ? ey[p] + 16 : y1;
            }
            for (int i = 0; i < out->n_flyers; i++)
                used |= out->flyer[i] == j;
            int off = abs((x0 + x1) / 2 - cx), gap = cy - (y0 + y1) / 2;
            if (!used && off < near_ && gap > -4 && gap < 48)
                best = j, near_ = off, up = gap;
        }
        if (best < 0)
            continue;
        ct_scene_object *o = &out->object[best];
        o->x = ((out->camera_x + cx) % (16 * MW) + 16 * MW) % (16 * MW);
        o->y = ((out->camera_y + cy) % (16 * MH) + 16 * MH) % (16 * MH);
        if (!(w[BEASTS] & 0x40))   /* (the time machine, not the dactyls: metal) */
            out->object[best].matter = 0x55555554u;
        out->flyer[out->n_flyers++] = (uint8_t)best;
        float h = (float)(up - 4) / 14.0f;
        h = h < 0 ? 0 : h > 1 ? 1 : h;
        want = h > want ? h : want;
    }
    ghosts(out);
    lift = out->n_flyers ? lift + (want - lift) * 0.07f : 0;
    out->lift = lift;
    return 0;
}
