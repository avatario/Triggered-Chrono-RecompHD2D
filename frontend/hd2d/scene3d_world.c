/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The world map as a diorama landscape (scene3d.h, CT_SCENE_WORLD).
 *
 * The scene gives two tile layers over a grid of 8 px cells and a walk
 * class per cell. The class says floor, water or blocked, and "blocked"
 * lumps mountains, forest, the shore band and buildings together, so the
 * relief comes from what the cell's pixels look like (BG1 over BG2, as
 * the console composites them), unless the module named the kind itself:
 *
 * - water: a water cell whose pixels are mostly blue (blue clearly above
 *   red and at least green), or any cell that is almost all blue. A
 *   "water" cell that isn't blue is blocked ground (some games mark
 *   mountain tops unwalkable that way).
 * - forest: blocked, and the cell's mean color is green-dominant.
 * - shore: blocked, within two cells of water, and not a dark red-brown
 *   (a mountain that reaches the sea stays a mountain).
 * - mountain: blocked, and the mean color is red-dominant (browns,
 *   rock), in a patch at least five cells across (a thinner one is a
 *   brown wall or roof); else flat (buildings, walls, bridges: they lie
 *   as drawn).
 *
 * Heights, px: water -5, flat; the shore band -1.5; floor and flat 0;
 * forest a canopy, 4 at its edge and 8 inside, bumped by the cell's
 * brightness (tree tops light, gaps dark); mountains a dome over their
 * footprint, up to 48 px at six cells from the edge, with the cell's
 * brightness against the mountain's mean as ridges. A tile corner takes
 * the mean of its four cells, or the water level if one of them is
 * water, so the water stays flat and the land slopes into it. */
#include "scene3d.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

int s3d_cell_hooked(const ct_scene *s, int x, int y, s3d_mesh *m);   /* scene3d.c */

#define WS CT_SCENE_WORLD_STRIDE
int s3d_no_names;

enum { DIST_CAP = 8 };
static const float WATER_Y = -5.0f, SHORE_Y = -1.5f;

static int gw, gh, gwrap;
static uint8_t wcls[WS][WS];
static float cellh[WS][WS];
static float vh[WS + 1][WS + 1];   /* corner (x, y): the top-left of cell (x, y) */
static uint8_t nrm[WS * WS * 4];
static float lum_[WS][WS];
/* Entrance marks: the middle of each group of touching event cells, px. */
enum { MAX_MARKS = 256 };
static float marks_xz[MAX_MARKS][2];
static int n_marks;

int s3d_world_class(int x, int y)
{
    return x < 0 || y < 0 || x >= gw || y >= gh ? S3D_W_FLOOR : wcls[y][x];
}

const uint8_t *s3d_world_normals(int *w, int *h)
{
    *w = gw;
    *h = gh;
    return nrm;
}

static int wrapi(int v, int n) { return ((v % n) + n) % n; }

static int cell_x(int x) { return gwrap ? wrapi(x, gw) : x < 0 ? 0 : x >= gw ? gw - 1 : x; }
static int cell_y(int y) { return gwrap ? wrapi(y, gh) : y < 0 ? 0 : y >= gh ? gh - 1 : y; }

static float corner(int x, int y)
{
    if (gwrap) {
        x = wrapi(x, gw);
        y = wrapi(y, gh);
    } else {
        x = x < 0 ? 0 : x > gw ? gw : x;
        y = y < 0 ? 0 : y > gh ? gh : y;
    }
    return vh[y][x];
}

float s3d_world_height(float x, float z)
{
    if (!gw || !gh)
        return 0.0f;
    float fx = x / 8.0f, fz = z / 8.0f;
    int ix = (int)floorf(fx), iz = (int)floorf(fz);
    float ax = fx - (float)ix, az = fz - (float)iz;
    float a = corner(ix, iz), b = corner(ix + 1, iz), c = corner(ix, iz + 1),
          d = corner(ix + 1, iz + 1);
    return (a * (1 - ax) + b * ax) * (1 - az) + (c * (1 - ax) + d * ax) * az;
}

/* ---- pixels ---- */

static const ct_scene_layer *layer_of(const ct_scene *s, int l)
{
    return s->layer[l].present && s->layer[l].tiles ? &s->layer[l] : NULL;
}

static uint16_t entry(const ct_scene_layer *L, int x, int y)
{
    return L->tiles[y * WS + x];
}

static uint32_t tile_addr(const ct_scene_layer *L, uint16_t e)
{
    return (L->chr_base + (e & 0x3FFu) * (L->bpp == 2 ? 8u : 16u)) & S3D_ADDR_MASK;
}

static int tile_empty(const ct_scene *s, const ct_scene_layer *L, uint16_t e)
{
    uint32_t a = tile_addr(L, e);
    int n = L->bpp == 2 ? 8 : 16;
    for (int k = 0; k < n; k++)
        if (s->vram[(a + (uint32_t)k) & S3D_ADDR_MASK])
            return 0;
    return 1;
}

/* Color index (0-15) of pixel (x, y) of the tile e names. */
static int pixel(const ct_scene *s, const ct_scene_layer *L, uint16_t e, int x, int y)
{
    if (e & 0x4000)
        x = 7 - x;
    if (e & 0x8000)
        y = 7 - y;
    uint32_t a = tile_addr(L, e);
    unsigned w0 = s->vram[(a + (uint32_t)y) & S3D_ADDR_MASK], sh = 7u - (unsigned)x;
    int c = (int)((w0 >> sh) & 1u) | (int)((w0 >> (sh + 8)) & 1u) << 1;
    if (L->bpp != 2) {
        unsigned w1 = s->vram[(a + 8 + (uint32_t)y) & S3D_ADDR_MASK];
        c |= (int)((w1 >> sh) & 1u) << 2 | (int)((w1 >> (sh + 8)) & 1u) << 3;
    }
    return c;
}

typedef struct {
    float r, g, b;   /* mean, 0-1 */
    float lum;
    float blue;      /* share of pixels that are blue */
} feat;

/* The cell as the console composites it: the front layer over the back
   one, color 0 of both the backdrop. */
static struct { uint32_t of; feat f; } known[4096];   /* (the same pair of tiles comes again and again; cleared with each map) */
static feat features(const ct_scene *s, int x, int y)
{
    const ct_scene_layer *F = layer_of(s, 0), *B = layer_of(s, 1);
    uint16_t ef = F ? entry(F, x, y) : 0, eb = B ? entry(B, x, y) : 0;
    uint32_t of = ((uint32_t)ef << 16 | eb) + 1, at = (of * 2654435761u) >> 20;
    if (of && known[at].of == of)
        return known[at].f;
    feat f = {0};
    int nblue = 0;
    for (int py = 0; py < 8; py++)
        for (int px = 0; px < 8; px++) {
            int c = F ? pixel(s, F, ef, px, py) : 0, ci = 0;
            if (c)
                ci = F->pal_base + (int)((ef >> 10) & 7) * (F->bpp == 2 ? 4 : 16) + c;
            else if (B && (c = pixel(s, B, eb, px, py)) != 0)
                ci = B->pal_base + (int)((eb >> 10) & 7) * (B->bpp == 2 ? 4 : 16) + c;
            uint16_t col = s->cgram[ci & 255];
            float r = (float)(col & 31) / 31.0f, g = (float)((col >> 5) & 31) / 31.0f,
                  b = (float)((col >> 10) & 31) / 31.0f;
            f.r += r;
            f.g += g;
            f.b += b;
            if (b > r + 0.06f && b >= g)
                nblue++;
        }
    f.r /= 64.0f;
    f.g /= 64.0f;
    f.b /= 64.0f;
    f.lum = 0.3f * f.r + 0.6f * f.g + 0.1f * f.b;
    f.blue = (float)nblue / 64.0f;
    known[at].of = of;
    known[at].f = f;
    return f;
}

/* ---- relief ---- */

/* Chessboard distance (cells, capped) to the nearest cell of another class. */
static uint8_t dist[WS][WS];

static void distances(int cls)
{
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            dist[y][x] = wcls[y][x] == cls ? DIST_CAP : 0;
    for (int it = 0; it < DIST_CAP; it++)
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++) {
                if (!dist[y][x])
                    continue;
                int m = dist[y][x];
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int nx = x + dx, ny = y + dy;
                        if (!gwrap && (nx < 0 || ny < 0 || nx >= gw || ny >= gh))
                            continue;   /* the map's edge doesn't end a mountain */
                        int v = dist[cell_y(ny)][cell_x(nx)] + 1;
                        m = v < m ? v : m;
                    }
                dist[y][x] = (uint8_t)m;
            }
}

/* How near each cell of water is to land, for the surf (0-255: 32 px away
   to there). */
static uint8_t shore_map[WS * WS][4];
static float cold_[WS][WS];   /* snow and ice, spread over what is near */
static uint8_t beach[WS][WS];    /* water by the game, mostly sand in the picture */
static float sea_blue[WS][WS];   /* how blue each cell is: a dull sea hardly moves */

static void spread(float f[WS][WS], int r)
{
    static float t[WS][WS];
    for (int pass = 0; pass < 4; pass++) {
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++) {
                float sum = 0;
                if (pass & 1) {
                    for (int k = -r; k <= r; k++)
                        sum += f[y + k >= 0 && y + k < gh ? y + k : cell_y(y + k)][x];
                } else {
                    for (int k = -r; k <= r; k++)
                        sum += f[y][x + k >= 0 && x + k < gw ? x + k : cell_x(x + k)];
                }
                t[y][x] = sum / (float)(2 * r + 1);
            }
        memcpy(f, t, sizeof t);
    }
}
static uint8_t part(float v, float lo, float hi)
{
    v = (v - lo) / (hi - lo);
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    return (uint8_t)(255.0f * v * v * (3 - 2 * v));
}

static struct { float x, y, n; } vent[S3D_MAX_VENTS];   /* the volcanoes' summits */
static int n_vents;
static uint8_t sand_[WS][WS], ground_[WS][WS][3];
static uint8_t red_[WS][WS];   /* lava: they stand in it */
int s3d_world_sand(float x, float z, float *rgb)
{
    int u = cell_x((int)floorf(x / 8)), v = cell_y((int)floorf(z / 8));
    for (int i = 0; i < 3; i++)
        rgb[i] = (float)ground_[v][u][i] / 255.0f;
    return sand_[v][u];
}

int s3d_world_lava(float x, float z)
{
    int cx = (int)floorf(x / 8), cy = (int)floorf(z / 8), n = 0;
    for (int k = 0; k < 9; k++) {
        int nx = cx + k % 3 - 1, ny = cy + k / 3 - 1;
        if (gwrap)
            nx = ((nx % gw) + gw) % gw, ny = ((ny % gh) + gh) % gh;
        n += nx >= 0 && ny >= 0 && nx < gw && ny < gh && red_[ny][nx];
    }
    return n == 9;
}
int s3d_world_vent(int k, const float near_[3], float at[3], float *size)
{
    if (k >= n_vents)
        return 0;
    float mw = 8.0f * (float)gw, mh = 8.0f * (float)gh;
    at[0] = vent[k].x, at[2] = vent[k].y;
    at[1] = s3d_world_height(at[0], at[2]) + 1;
    at[2] -= 9;   /* (the crater is behind the rim) */
    if (gwrap) {
        at[0] += mw * roundf((near_[0] - at[0]) / mw);
        at[2] += mh * roundf((near_[2] - at[2]) / mh);
    }
    *size = vent[k].n;
    return 1;
}

/* A distance field's cheapest way in from the eight cells about each. */
static void nearer(float d[WS][WS], int passes)
{
    for (int pass = 0; pass < passes; pass++) {
        int changed = 0;
        for (int y = 0; y < gh; y++) {
            int yn = y > 0 ? y - 1 : gwrap ? gh - 1 : y, ys = y + 1 < gh ? y + 1 : gwrap ? 0 : y;
            const float *n = d[yn], *s = d[ys];
            float *o = d[y];
            for (int x = 0; x < gw; x++) {
                if (o[x] <= 0)
                    continue;
                int w = x > 0 ? x - 1 : gwrap ? gw - 1 : x, e = x + 1 < gw ? x + 1 : gwrap ? 0 : x;
                float a = n[x] < s[x] ? n[x] : s[x], b = n[w] < n[e] ? n[w] : n[e], c = s[w] < s[e] ? s[w] : s[e];
                a = o[w] < a ? o[w] : a, a = o[e] < a ? o[e] : a;
                b = (c < b ? c : b) + 11.3f, a += 8.0f;
                a = b < a ? b : a;
                if (a < o[x])
                    o[x] = a, changed = 1;
            }
        }
        if (!changed)
            return;
    }
}
static void find_shores(void)
{
    spread(cold_, 4);
    static float d[WS][WS];
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            d[y][x] = wcls[y][x] != S3D_W_WATER ? 0.0f : beach[y][x] ? 3.0f : 40.0f;
    nearer(d, 5);
    /* (how blue the water is within three cells: along the rows, then down) */
    static float rb[WS][WS];
    static uint16_t rn[WS][WS];
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            float b = 0;
            int n = 0;
            for (int k = -3; k <= 3; k++) {
                int u = x + k;
                if (u < 0 || u >= gw) {
                    if (!gwrap)
                        continue;
                    u = cell_x(u);
                }
                if (wcls[y][u] == S3D_W_WATER)
                    b += sea_blue[y][u], n++;
            }
            rb[y][x] = b, rn[y][x] = (uint16_t)n;
        }
    memset(shore_map, 0, sizeof shore_map);
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
        {
            float blue = 0;
            int n = 0;
            for (int k = -3; k <= 3; k++) {
                int v = y + k;
                if (v < 0 || v >= gh) {
                    if (!gwrap)
                        continue;
                    v = cell_y(v);
                }
                blue += rb[v][x], n += rn[v][x];
            }
            blue = n ? (blue / (float)n - 0.045f) / 0.06f : 0;
            blue = blue < 0 ? 0 : blue > 1 ? 1 : blue;
            shore_map[y * WS + x][0] = d[y][x] >= 32 ? 0 : (uint8_t)(255.0f * (1 - d[y][x] / 32.0f));
            shore_map[y * WS + x][2] = part(cold_[y][x], 0.10f, 0.45f);
            shore_map[y * WS + x][1] = (uint8_t)(255.0f * (0.15f + 0.85f * blue * blue * (3 - 2 * blue)));
        }
}

const uint8_t *s3d_world_shores(void)
{
    return shore_map[0];
}

static void classify(const ct_scene *s)
{
    static uint8_t water[WS][WS];
    static feat fs[WS][WS];
    int seas = 0, blues = 0;   /* a grey sea, or one with ice on it? */
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            if (s->cells[y * WS + x].cls == CT_CELL_WATER)
                seas++, blues += features(s, x, y).blue >= 0.5f;
    int dull = blues < 0.85f * (float)seas;
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            const ct_scene_cell *c = &s->cells[y * WS + x];
            feat f = features(s, x, y);
            fs[y][x] = f;
            lum_[y][x] = f.lum;
            sea_blue[y][x] = f.b - f.r;
            cold_[y][x] = f.lum > 0.60f && fabsf(f.r - f.b) < 0.16f && fabsf(f.r - f.g) < 0.10f;
            red_[y][x] = f.r > 0.4f && f.r - 1.6f * f.g > 0.2f && f.b < 0.12f;
            sand_[y][x] = c->cls == CT_CELL_WATER || f.blue > 0.3f ? 0 :
                          f.lum > 0.42f && f.r > f.g && f.g > 0.70f * f.r && f.g > f.b + 0.05f && f.r - f.b < 0.46f ? 1 :
                          f.r >= f.g - 0.02f && f.r >= f.b - 0.03f && f.r < 0.9f && f.lum > 0.12f ? 2 : 0;
            ground_[y][x][0] = (uint8_t)(255 * f.r), ground_[y][x][1] = (uint8_t)(255 * f.g), ground_[y][x][2] = (uint8_t)(255 * f.b);
            beach[y][x] = f.blue < 0.5f && f.lum > 0.35f;
            int green = f.g > f.r + 0.016f && f.g > f.b + 0.016f, red = f.r > f.b + 0.02f && f.lum < 0.6f;
            water[y][x] = (c->cls == CT_CELL_WATER && (f.blue >= 0.5f || (dull && !green && !red))) || (f.blue >= 0.9f && f.lum < 0.5f);   /* (grey seas, and the ice on them) */
        }
    /* A dark blue patch by itself is a rock's shade; and a sky has no sea. */
    static uint8_t was[WS][WS];
    memcpy(was, water, sizeof was);
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            int n = 0;
            for (int k = 0; k < 25 && was[y][x]; k++)
                n += was[cell_y(y + k / 5 - 2)][cell_x(x + k % 5 - 2)];
            water[y][x] = n > 6 && s->climate != CT_CLIMATE_ENCHANTED;
        }
    /* The same tile elsewhere is the same sea, whatever the game lets pass there. */
    if (s->layer[1].tiles && s->layer[0].tiles) {
        static uint8_t sea[0x2000];
        memset(sea, 0, sizeof sea);
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++)
                if (water[y][x] && fs[y][x].blue >= 0.5f && !(s->layer[0].tiles[y * WS + x] & 0x3FF)) {
                    uint8_t *n = &sea[s->layer[1].tiles[y * WS + x] & 0x1FFF];
                    *n = *n < 8 ? *n + 1 : 8;
                }
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++)
                if (!(s->layer[0].tiles[y * WS + x] & 0x3FF) && sea[s->layer[1].tiles[y * WS + x] & 0x1FFF] >= 8)
                    water[y][x] = 1;
    }
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            const ct_scene_cell *c = &s->cells[y * WS + x];
            const feat *f = &fs[y][x];
            int k;
            if (water[y][x])
                k = S3D_W_WATER;
            else if (c->cls == CT_CELL_MOUNTAIN)
                k = S3D_W_MOUNTAIN;
            else if (c->cls == CT_CELL_FOREST)
                k = S3D_W_FOREST;
            else if (c->cls == CT_CELL_SHORE)
                k = S3D_W_SHORE;
            else if (c->cls == CT_CELL_FLAT || c->cls == CT_CELL_FLOOR ||
                     c->cls == CT_CELL_STAIRS || c->cls == CT_CELL_UNKNOWN)
                k = c->cls == CT_CELL_FLAT ? S3D_W_FLAT : S3D_W_FLOOR;
            else {   /* blocked, kind unknown: from the pixels */
                int near = 0;
                for (int dy = -2; dy <= 2 && !near; dy++)
                    for (int dx = -2; dx <= 2 && !near; dx++) {
                        int nx = x + dx, ny = y + dy;
                        if (gwrap || (nx >= 0 && ny >= 0 && nx < gw && ny < gh))
                            near = water[cell_y(ny)][cell_x(nx)];
                    }
                int green = f->g > f->r + 0.016f && f->g > f->b + 0.016f;
                int red = f->r >= f->g && f->r > f->b + 0.05f;
                int lava = f->r > 0.6f && f->g < 0.4f * f->r && f->b < 0.05f;
                if (lava)
                    k = S3D_W_FLAT;
                else if (green)
                    k = S3D_W_FOREST;
                else if (near && !(red && f->lum < 0.42f))
                    k = S3D_W_SHORE;
                else if (red)
                    k = S3D_W_MOUNTAIN;
                else
                    k = S3D_W_FLAT;
            }
            wcls[y][x] = (uint8_t)k;
        }
}

/* A volcano: a high peak with lava about its foot. Lava lights what is near
   it, a crater more (the shore map's alpha). */
static void find_vents(void)
{
    n_vents = 0;
    static float near_[WS][WS];
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            near_[y][x] = red_[y][x];
    int any = 0;
    for (int y = 0; y < gh && !any; y++)
        any = memchr(red_[y], 1, (size_t)gw) != NULL;
    if (!any)   /* (shore_map's other channel is 0 then) */
        return;
    spread(near_, 1);
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            shore_map[y * WS + x][3] = part(0.45f * near_[y][x], 0, 1);
    /* Over lava the first channel is how near its own shore is (0: 48 px out). */
    static float d[WS][WS];
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            d[y][x] = red_[y][x] ? 48.0f : 0.0f;
    nearer(d, 7);
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            int by_ = red_[y][x];
            for (int k = 0; k < 25 && !by_; k++)
                by_ = red_[cell_y(y + k / 5 - 2)][cell_x(x + k % 5 - 2)];
            if (by_ && wcls[y][x] != S3D_W_WATER)
                shore_map[y * WS + x][0] = (uint8_t)(255.0f * (1 - d[y][x] / 48.0f));
        }
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw && n_vents < S3D_MAX_VENTS; x++) {
            int red = 0, top = cellh[y][x] >= 30;
            for (int k = 0; top && k < 169; k++) {
                int nx = cell_x(x + k % 13 - 6), ny = cell_y(y + k / 13 - 6);
                float h = cellh[ny][nx];
                red += red_[ny][nx];
                top = h < cellh[y][x] || (h == cellh[y][x] && k >= 84);   /* (of equals, the last) */
            }
            if (!top || red < 28)
                continue;
            vent[n_vents].x = 8.0f * (float)x + 4, vent[n_vents].y = 8.0f * (float)y + 4, vent[n_vents++].n = 9;
            for (int k = 0; k < 15 * 15; k++) {
                int dx = k % 15 - 7, dy = k / 15 - 7;
                uint8_t *a = &shore_map[cell_y(y + dy) * WS + cell_x(x + dx)][3], v = part(1 - sqrtf((float)(dx * dx + dy * dy)) / 7.5f, 0, 1.3f);
                *a = v > *a ? v : *a;
            }
        }
}

static void heights(void)
{
    find_shores();
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            cellh[y][x] = wcls[y][x] == S3D_W_WATER ? WATER_Y
                          : wcls[y][x] == S3D_W_SHORE ? SHORE_Y : 0.0f;

    distances(S3D_W_FOREST);
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            if (wcls[y][x] == S3D_W_FOREST) {
                float h = dist[y][x] <= 1 ? 4.0f : 8.0f, j = (lum_[y][x] - 0.3f) * 14.0f;
                cellh[y][x] = h + (j < -2 ? -2 : j > 2 ? 2 : j);
            }

    /* Mountains: a dome, and each mountain's own brightness as ridges.
       A "mountain" too thin to have a middle (two cells across at most:
       walls and roofs in brown) lies flat. */
    distances(S3D_W_MOUNTAIN);
    static int16_t stack[WS * WS][2];
    static uint8_t seen[WS][WS];
    memset(seen, 0, sizeof seen);
    for (int y0 = 0; y0 < gh; y0++)
        for (int x0 = 0; x0 < gw; x0++) {
            if (wcls[y0][x0] != S3D_W_MOUNTAIN || seen[y0][x0])
                continue;
            int n = 0, top = 0, deep = 0;
            stack[top][0] = (int16_t)x0;
            stack[top++][1] = (int16_t)y0;
            seen[y0][x0] = 1;
            while (n < top) {   /* the component, breadth first; stack keeps it all */
                int x = stack[n][0], y = stack[n][1];
                n++;
                deep |= dist[y][x] >= 3;
                for (int k = 0; k < 9; k++) {
                    int nx = x + k % 3 - 1, ny = y + k / 3 - 1;
                    if (!gwrap && (nx < 0 || ny < 0 || nx >= gw || ny >= gh))
                        continue;
                    nx = cell_x(nx);
                    ny = cell_y(ny);
                    if (wcls[ny][nx] == S3D_W_MOUNTAIN && !seen[ny][nx]) {
                        seen[ny][nx] = 1;
                        stack[top][0] = (int16_t)nx;
                        stack[top++][1] = (int16_t)ny;
                    }
                }
            }
            if (!deep)
                for (int k = 0; k < top; k++)
                    wcls[stack[k][1]][stack[k][0]] = S3D_W_FLAT;
        }
    float lsum = 0;
    int ln = 0;
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            if (wcls[y][x] == S3D_W_MOUNTAIN) {
                lsum += lum_[y][x];
                ln++;
            }
    float lmean = ln ? lsum / (float)ln : 0.3f;
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++)
            if (wcls[y][x] == S3D_W_MOUNTAIN) {
                float t = (float)dist[y][x] / 6.0f;
                t = t > 1 ? 1 : t;
                float h = 48.0f * (1.0f - (1.0f - t) * (1.0f - t));
                float r = (lum_[y][x] - lmean) * 30.0f * t;
                cellh[y][x] = h + (r < -5 ? -5 : r > 5 ? 5 : r);
            }

    /* Corners. */
    int cw = gwrap ? gw : gw + 1, ch = gwrap ? gh : gh + 1;
    for (int y = 0; y < ch; y++)
        for (int x = 0; x < cw; x++) {
            float sum = 0;
            int wet = 0, n = 0;
            for (int k = 0; k < 4; k++) {
                int cx = x - 1 + (k & 1), cy = y - 1 + (k >> 1);
                if (!gwrap && (cx < 0 || cy < 0 || cx >= gw || cy >= gh))
                    continue;
                cx = cell_x(cx);
                cy = cell_y(cy);
                wet |= wcls[cy][cx] == S3D_W_WATER;
                sum += cellh[cy][cx];
                n++;
            }
            vh[y][x] = wet ? WATER_Y : n ? sum / (float)n : 0.0f;
        }
    if (gwrap) {   /* the last row and column repeat the first */
        for (int y = 0; y < gh; y++)
            vh[y][gw] = vh[y][0];
        for (int x = 0; x <= gw; x++)
            vh[gh][x] = vh[0][x];
    }

    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            float dx = (corner(x + 1, y) - corner(x - 1, y)) / 16.0f;
            float dz = (corner(x, y + 1) - corner(x, y - 1)) / 16.0f;
            float l = sqrtf(dx * dx + 1.0f + dz * dz);
            uint8_t *o = &nrm[(y * gw + x) * 4];
            o[0] = (uint8_t)lrintf((-dx / l * 0.5f + 0.5f) * 255.0f);
            o[1] = (uint8_t)lrintf((1.0f / l * 0.5f + 0.5f) * 255.0f);
            o[2] = (uint8_t)lrintf((-dz / l * 0.5f + 0.5f) * 255.0f);
            o[3] = 255;
        }
    find_vents();
}

/* ---- the mesh ---- */

static uint32_t pack(const ct_scene_layer *L, uint16_t e, int normal, uint32_t flags)
{
    return tile_addr(L, e) | (uint32_t)((e >> 10) & 7) << S3D_PAL_SHIFT |
           (L->bpp == 2 ? S3D_2BPP : 0) | (uint32_t)normal << S3D_NORMAL_SHIFT |
           (e & 0x2000 ? S3D_OVERHEAD : 0) | flags;
}

/* ---- what stands on it ----
   The overlay layer (BG1) draws towns, castles, domes and trees in front of
   transparent pixels, seen from the south and above: a point h up at depth
   z is drawn at row y = z - h. So a height for each of their pixels gives
   back the solid they are a picture of, and that picture its colors. The
   module says which tiles (layer[0].shapes): H, C, D, T.

   H, C: a pixel is a roof's by its color (their walls are stone and
   plaster), and the rows between a roof and what is drawn below it are its
   wall; walls stand, roofs lean back, the rest is a terrace a few px up.
   D: a mound over its picture's width. T: a cone. */
enum { PXW = WS * 8, TERRACE = 4 };
static uint8_t dome[PXW * PXW];   /* in a dome's round */
static uint8_t over[PXW * PXW];   /* a dome's picture above its entrance: nobody on foot is in front of it */
static int goes_in;               /* who is drawn now is in one: its front hides them */
static uint8_t pkind[PXW * PXW], proof[PXW * PXW], pown[PXW * PXW];
static int16_t ph[PXW * PXW];    /* a picture pixel's height */
static int16_t col[PXW * PXW];   /* the solid over (x, z): its height, -1 none */
static uint8_t lean[PXW * PXW];  /* its top is a slope's */
static int have_models;

static uint8_t shape_at(const ct_scene *s, int x, int y)
{
    uint8_t c = 0;
    for (int l = 0; l < 2 && (!c || c == '.'); l++)
        if (s->layer[l].present && s->layer[l].shapes)
            c = (uint8_t)s->layer[l].shapes[y * WS + x];
    return c == 'H' || c == 'C' || c == 'D' || c == 'T' ? c : 0;
}

/* The layer that tile is in: the overlay, or the ground's own. */
static const ct_scene_layer *model_layer(const ct_scene *s, int x, int y)
{
    const char *f = s->layer[0].shapes;
    return layer_of(s, f && f[y * WS + x] != '.' ? 0 : 1);
}

static int roof_color(uint16_t c)
{
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    return (b >= r + 4 && b >= g) || (g >= r + 6 && g > b) || (r >= 9 && 10 * r >= 19 * g && r - b >= 6);
}

/* Grass drawn in with a castle: a leaf green no roof has. */
static int grass_color(uint16_t c)
{
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    return g >= r + 5 && g > b && 4 * b >= g && 2 * r >= g - 5 && g <= 18;
}

/* The connected pixels of one mask, breadth first, into list. */
static int32_t list[PXW * PXW];
static int flood(const uint8_t *mask, uint8_t *seen, int at, int first)
{
    int W = gw * 8, H = gh * 8, n = first, top = first;
    list[top++] = at;
    seen[at] = 1;
    while (n < top) {
        int x = list[n] % PXW, y = list[n] / PXW;
        n++;
        for (int k = 0; k < 9; k++) {
            int nx = x + k % 3 - 1, ny = y + k / 3 - 1, a = ny * PXW + nx;
            if (nx < 0 || ny < 0 || nx >= W || ny >= H || seen[a] || mask[a] != mask[at])
                continue;
            seen[a] = 1;
            list[top++] = a;
        }
    }
    return top;
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void set_col(int x, int z, int h, int slope)
{
    if (z < 0 || z >= gh * 8 || h <= col[z * PXW + x])
        return;
    col[z * PXW + x] = (int16_t)h;
    lean[z * PXW + x] = (uint8_t)slope;
}

/* A town or a castle: the pixels list[0..n). */
static void model_houses(int n, int castle)
{
    static uint8_t seen[PXW * PXW];
    static uint8_t eave[PXW * PXW];
    int H = gh * 8, lo = castle ? 4 : 3, cap = castle ? 24 : 9;
    static int32_t own[PXW * PXW];
    memcpy(own, list, (size_t)n * sizeof *own);
    for (int k = 0; k < n; k++)
        seen[own[k]] = 0;
    for (int k = 0; k < n; k++) {
        if (!proof[own[k]] || seen[own[k]])
            continue;
        /* One roof: its eaves as high as the walls under it, mostly. */
        int m = flood(proof, seen, own[k], 0), runs[256], nr = 0;
        for (int j = 0; j < m && nr < 256; j++) {
            int a = list[j] + PXW, len = 0;
            if (a >= H * PXW || (proof[a] && pkind[a]))
                continue;
            while (a < H * PXW && pkind[a] && !proof[a] && len < 40)
                a += PXW, len++;
            if (len)
                runs[nr++] = len;
        }
        qsort(runs, (size_t)nr, sizeof *runs, cmp_int);
        int e = nr ? runs[nr / 2] : lo;
        e = e < lo ? lo : e > cap ? cap : e;
        for (int j = 0; j < m; j++) {
            eave[list[j]] = (uint8_t)e;
            if (m < 6)
                proof[list[j]] = 0;   /* a window, a door */
        }
    }
    /* Column by column, up from the bottom. */
    for (int k = 0; k < n; k++) {
        int a = own[k];
        if (a + PXW < H * PXW && pkind[a + PXW] == pkind[a])
            continue;   /* not the lowest */
        int up = 0, h = 0, roof = 0;   /* roof: twice the rise so far */
        int base = TERRACE;
        for (; a >= 0 && pkind[a] == pkind[own[k]]; a -= PXW, up++) {
            if (proof[a]) {
                h = base + eave[a] + (roof++ >> 1);
                ph[a] = (int16_t)h;
                pown[a] = 1;
                continue;
            }
            roof = 0;
            int d = 1, b = a - PXW;   /* rows up to the roof over it */
            while (b >= 0 && pkind[b] == pkind[a] && !proof[b] && d <= cap)
                b -= PXW, d++;
            int under = b >= 0 && pkind[b] == pkind[a] && proof[b];
            h = under && d <= eave[b] ? base + eave[b] - d : base;
            if (up < base)
                h = up;
            ph[a] = (int16_t)h;
        }
    }
    for (int k = 0; k < n; k++) {
        int a = own[k], x = a % PXW, z = a / PXW + ph[a];
        set_col(x, z, ph[a], pown[a]);
    }
    /* The terrace goes on behind what hides it. */
    for (int k = 0; k < n; k++) {
        int a = own[k], x = a % PXW;
        if (a + PXW < H * PXW && pkind[a + PXW] == pkind[a])
            continue;
        int zl = a / PXW, b = a;
        while (b - PXW >= 0 && pkind[b - PXW] == pkind[a])
            b -= PXW;
        for (int z = b / PXW + ph[b]; z <= zl; z++)
            set_col(x, z, TERRACE, 0);
    }
}

/* A dome or a tree, as round as it is wide: the pixels list[0..n). */
static void model_round(int n, int tree)
{
    int x0 = PXW, x1 = 0, y0 = PXW, y1 = 0;
    static int16_t lft[PXW], rgt[PXW];
    for (int k = 0; k < n; k++) {
        int x = list[k] % PXW, y = list[k] / PXW;
        x0 = x < x0 ? x : x0;
        x1 = x > x1 ? x : x1;
        y0 = y < y0 ? y : y0;
        y1 = y > y1 ? y : y1;
    }
    for (int y = y0; y <= y1; y++)
        lft[y] = PXW, rgt[y] = -1;
    for (int k = 0; k < n; k++) {
        int x = list[k] % PXW, y = list[k] / PXW;
        lft[y] = x < lft[y] ? (int16_t)x : lft[y];
        rgt[y] = x > rgt[y] ? (int16_t)x : rgt[y];
    }
    static int16_t low[PXW], high[PXW];   /* per column */
    for (int x = x0; x <= x1; x++)
        low[x] = -1, high[x] = PXW;
    for (int k = 0; k < n; k++) {
        int x = list[k] % PXW, y = list[k] / PXW;
        low[x] = y > low[x] ? (int16_t)y : low[x];
        high[x] = y < high[x] ? (int16_t)y : high[x];
    }
    int wood = tree && (x1 - x0 > 20 || y1 - y0 > 24);   /* many, drawn as one */
    float R = 0.5f * (float)(x1 - x0 + 1);
    float squash = tree ? 0.7f : 0.45f;
    float zc = (float)y1 - squash * R;
    if (zc < (float)y0)
        zc = (float)y0;
    for (int k = 0; k < n; k++) {
        int x = list[k] % PXW, y = list[k] / PXW;
        float r = 0.5f * (float)(rgt[y] - lft[y] + 1), dx = (float)x - 0.5f * (float)(rgt[y] + lft[y]);
        float in = r * r - dx * dx, b = in > 0 ? squash * sqrtf(in) : 0;
        int h;
        if (tree && !wood) {
            h = (int)floorf(zc + b - (float)y + 0.5f);
        } else {   /* up its front, then over the top */
            float up = (float)(low[x] - y), all = (float)(low[x] - high[x] + 1);
            h = (int)floorf(wood ? (up < 6 ? up : 6) : 0.62f * all * sinf(up / all * 1.5f) + 0.5f);
        }
        ph[list[k]] = (int16_t)(h < 0 ? 0 : h);
        pown[list[k]] = 1;
        int z = y + ph[list[k]];
        set_col(x, z, ph[list[k]], 1);
        int back = (int)floorf(2 * zc - (float)z + 0.5f);
        if (tree && !wood)
            set_col(x, back, ph[list[k]], 1);
    }
    for (int k = 0; !tree && R > 13 && k < n; k++)
        over[list[k]] = low[list[k] % PXW] - list[k] / PXW > 18;
    /* Solid between: as high as the lower of its neighbours along z. */
    for (int x = x0; x <= x1; x++) {
        int last = -1;
        for (int z = y0; z <= y1 + 1 && z < gh * 8; z++) {
            if (col[z * PXW + x] < 0)
                continue;
            for (int q = last + 1; last >= 0 && q < z; q++) {
                int a = col[last * PXW + x], b = col[z * PXW + x];
                set_col(x, q, a < b ? a : b, 1);
                dome[q * PXW + x] |= !tree && R > 13;
            }
            last = z;
            dome[z * PXW + x] |= !tree && R > 13;
        }
    }
}

/* The ground's most common tiles that aren't water, by their place in a
   metatile: under what stands there. */
static uint16_t plain[2][2];
static void find_plain(const ct_scene *s)
{
    static uint16_t n[4][1024];
    const ct_scene_layer *B = layer_of(s, 1);
    memset(n, 0, sizeof n);
    for (int y = 0; B && y < gh; y++)
        for (int x = 0; x < gw; x++) {
            uint16_t e = entry(B, x, y);
            int q = (y & 1) * 2 + (x & 1);
            if (s->cells[y * WS + x].cls != CT_CELL_FLOOR)
                continue;
            static uint16_t best[4];
            if (++n[q][e & 1023] == 1 && !best[q])
                best[q] = e;
            if (n[q][e & 1023] >= n[q][best[q] & 1023]) {
                best[q] = e;
                plain[y & 1][x & 1] = e;
            }
        }
}

static void find_models(const ct_scene *s)
{
    find_plain(s);
    static uint8_t seen[PXW * PXW];
    const ct_scene_layer *F = layer_of(s, 0);
    have_models = 0;
    if (!F || !F->shapes || F->bpp != 4)
        return;
    memset(dome, 0, sizeof dome);
    memset(over, 0, sizeof over);
    memset(pkind, 0, sizeof pkind);
    memset(proof, 0, sizeof proof);
    memset(pown, 0, sizeof pown);
    memset(seen, 0, sizeof seen);
    memset(lean, 0, sizeof lean);
    for (int k = 0; k < PXW * PXW; k++)
        col[k] = -1;
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            uint8_t c = shape_at(s, x, y);
            if (!c)
                continue;
            have_models = 1;
            const ct_scene_layer *F = model_layer(s, x, y);
            if (!F)
                continue;
            uint16_t e = entry(F, x, y);
            for (int k = 0; k < 64; k++) {
                int p = pixel(s, F, e, k & 7, k >> 3), a = (y * 8 + (k >> 3)) * PXW + x * 8 + (k & 7);
                if (!p)
                    continue;
                uint16_t color = s->cgram[(F->pal_base + (e >> 10 & 7) * 16 + p) & 255];
                pkind[a] = c;
                if (c == 'C' && grass_color(color)) {   /* on the ground */
                    pkind[a] = 'G';
                    set_col(x * 8 + (k & 7), y * 8 + (k >> 3), 0, 0);
                    continue;
                }
                proof[a] = (c == 'H' || c == 'C') &&
                           roof_color(color);
            }
        }
    for (int y = 0; have_models && y < gh * 8; y++)
        for (int x = 0; x < gw * 8; x++) {
            int a = y * PXW + x;
            if (!pkind[a] || pkind[a] == 'G' || seen[a])
                continue;
            int n = flood(pkind, seen, a, 0);
            if (pkind[a] == 'H' || pkind[a] == 'C')
                model_houses(n, pkind[a] == 'C');
            else
                model_round(n, pkind[a] == 'T');
        }
}

/* The picture's pixel a face shows: (x, y), or the nearest of the model's
   in that column (its sides and its back aren't in the picture). */
static int source(int x, int y)
{
    for (int k = 0; k < 24; k++) {
        if (y + k < gh * 8 && y + k >= 0 && pkind[(y + k) * PXW + x])
            return y + k;
        if (y - k >= 0 && y - k < gh * 8 && pkind[(y - k) * PXW + x])
            return y - k;
    }
    return -1;
}

/* A face showing w x h pixels of the overlay from (x, y), in one tile. */
static int emit_px(const ct_scene *s, s3d_mesh *m, float c[4][3], int x, int y, int w, int h, int normal)
{
    const ct_scene_layer *F = model_layer(s, x >> 3, y >> 3);
    uint16_t e = entry(F, x >> 3, y >> 3);
    int hf = e >> 14 & 1, vf = e >> 15 & 1;
    if (s3d_emit_corners(m, c, pack(F, e, normal, S3D_RAISED), 0, 0))
        return 1;
    float u0 = (float)(x & 7) + 0.02f, u1 = (float)((x & 7) + w) - 0.02f;
    float v0 = (float)(y & 7) + 0.02f, v1 = (float)((y & 7) + h) - 0.02f;
    s3d_vertex *q = &m->v[m->nv - 4];
    for (int k = 0; k < 4; k++) {
        float u = k & 1 ? u1 : u0, v = k >> 1 ? v1 : v0;
        q[k].u = hf ? 8 - u : u;
        q[k].v = vf ? 8 - v : v;
    }
    return 0;
}

static int col_at(int x, int z)
{
    return x < 0 || z < 0 || x >= gw * 8 || z >= gh * 8 ? -1 : col[z * PXW + x];
}

static int emit_models(const ct_scene *s, s3d_mesh *m)
{
    int W = gw * 8, H = gh * 8, bad = 0;
    enum { DOWN = -6 };   /* into the water, where they stand at the shore */
    for (int z = 0; z < H; z++)
        for (int x = 0; x < W; x++) {
            int h = col[z * PXW + x];
            if (h < 0)
                continue;
            int slope = lean[z * PXW + x];
            /* The top, and as many like it beside it as one tile shows. */
            int y = source(x, z - h);
            if (y < 0)
                continue;
            int first = x > 0 && (x & 7) && col[z * PXW + x - 1] == h &&
                        lean[z * PXW + x - 1] == slope && source(x - 1, z - h) == y;
            if (!first) {
                int w = 1;
                while (((x + w) & 7) && col_at(x + w, z) == h && lean[z * PXW + x + w] == slope &&
                       source(x + w, z - h) == y)
                    w++;
                float X = (float)x, X1 = (float)(x + w), Y = (float)h, Z = (float)z;
                float c[4][3] = {{X, Y, Z}, {X1, Y, Z}, {X, Y, Z + 1}, {X1, Y, Z + 1}};
                bad |= emit_px(s, m, c, x, y, w, 1, slope ? S3D_N_SPRITE : S3D_N_UP);
            }
            if (!h)
                continue;
            /* Its sides, as much of them at a time as one tile shows. */
            for (int side = 0; side < 4; side++) {
                static const int DX[4] = {0, 1, -1, 0}, DZ[4] = {1, 0, 0, -1};
                static const int N[4] = {S3D_N_SOUTH, S3D_N_EAST, S3D_N_WEST, S3D_N_NORTH};
                int to = col_at(x + DX[side], z + DZ[side]);
                int low = side ? (to < 0 ? 0 : to) : to < 0 ? DOWN : to;
                for (int q = h - 1, n; q >= low; q -= n) {
                    int v = source(x, z - q), step = -1, next;
                    if (v < 0)
                        break;
                    /* (n of them: each a row further down, or all the same one) */
                    for (n = 1; q - n >= low && (next = source(x, z - q + n)) >= 0; n++) {
                        if (step < 0)
                            step = next - v;
                        if (step < 0 || step > 1 || next != v + n * step || next >> 3 != v >> 3)
                            break;
                    }
                    int rows = n > 1 && step == 1 ? n : 1;
                    float X = (float)x, Z = (float)z, a = (float)(q - n + 1), b = (float)(q + 1);
                    float c[4][4][3] = {
                        {{X, b, Z + 1}, {X + 1, b, Z + 1}, {X, a, Z + 1}, {X + 1, a, Z + 1}},
                        {{X + 1, b, Z + 1}, {X + 1, b, Z}, {X + 1, a, Z + 1}, {X + 1, a, Z}},
                        {{X, b, Z}, {X, b, Z + 1}, {X, a, Z}, {X, a, Z + 1}},
                        {{X + 1, b, Z}, {X, b, Z}, {X + 1, a, Z}, {X, a, Z}}};
                    bad |= emit_px(s, m, c[side], x, v, 1, rows, slope && side == 0 ? S3D_N_SPRITE : N[side]);
                }
            }
        }
    return bad;
}

static int emit_cell(const ct_scene *s, s3d_mesh *m, int x, int y)
{
    float c[4][3];
    float hi = -1e9f, lo = 1e9f;
    for (int k = 0; k < 4; k++) {
        int cx = x + (k & 1), cy = y + (k >> 1);
        c[k][0] = (float)cx * 8;
        c[k][1] = corner(cx, cy);
        c[k][2] = (float)cy * 8;
        hi = c[k][1] > hi ? c[k][1] : hi;
        lo = c[k][1] < lo ? c[k][1] : lo;
    }
    int wet = wcls[y][x] == S3D_W_WATER;
    int normal = wet ? S3D_N_WATER : hi - lo < 0.01f ? S3D_N_UP : S3D_N_TERRAIN;
    uint32_t raised = hi > 0.75f ? S3D_RAISED : 0;
    const ct_scene_layer *B = layer_of(s, 1), *F = layer_of(s, 0);
    int bad = 0;
    if (B) {
        uint16_t e = entry(B, x, y);
        if (have_models && B->shapes && B->shapes[y * WS + x] != '.')
            e = plain[y & 1][x & 1];   /* what is drawn there stands: grass under it */
        bad |= s3d_emit_corners(m, c, pack(B, e, normal, raised | S3D_OPAQUE), e & 0x4000,
                                e & 0x8000);
    }
    if (F && !(have_models && shape_at(s, x, y))) {
        uint16_t e = entry(F, x, y);
        /* On the same corners, right after the back layer's quad: the
           renderer draws the world map with a depth test that lets the
           later of two equal depths win (a lift would show slivers of the
           back layer on the slopes). */
        if (!tile_empty(s, F, e))
            bad |= s3d_emit_corners(m, c, pack(F, e, normal, raised),
                                    e & 0x4000, e & 0x8000);
    }
    return bad;
}


/* One mark per group of touching event cells (an entrance several cells
   wide is one place). */
static void find_marks(const ct_scene *s)
{
    static uint8_t seen[WS][WS];
    static int16_t q[WS * WS][2];
    memset(seen, 0, sizeof seen);
    n_marks = 0;
    for (int y0 = 0; y0 < gh; y0++)
        for (int x0 = 0; x0 < gw; x0++) {
            if (seen[y0][x0] || !(s->cells[y0 * WS + x0].flags & CT_CELL_EVENT))
                continue;
            int n = 0, top = 1;
            long sx = 0, sy = 0;
            q[0][0] = (int16_t)x0;
            q[0][1] = (int16_t)y0;
            seen[y0][x0] = 1;
            while (n < top) {
                int x = q[n][0], y = q[n][1];
                n++;
                sx += x;
                sy += y;
                for (int k = 0; k < 9; k++) {
                    int nx = x + k % 3 - 1, ny = y + k / 3 - 1;
                    if (nx < 0 || ny < 0 || nx >= gw || ny >= gh || seen[ny][nx] ||
                        !(s->cells[ny * WS + nx].flags & CT_CELL_EVENT))
                        continue;
                    seen[ny][nx] = 1;
                    q[top][0] = (int16_t)nx;
                    q[top++][1] = (int16_t)ny;
                }
            }
            if (n_marks < MAX_MARKS) {
                marks_xz[n_marks][0] = (float)sx / (float)n * 8.0f + 4.0f;
                marks_xz[n_marks][1] = (float)sy / (float)n * 8.0f + 4.0f;
                n_marks++;
            }
        }
}

/* The first world of a session would wait for all this memory to be handed
   over, a page at a time: asked for before anything is to be seen. */
void s3d_world_warm(void)
{
    memset(dome, 0, sizeof dome);
    memset(over, 0, sizeof over);
    memset(pkind, 0, sizeof pkind);
    memset(proof, 0, sizeof proof);
    memset(pown, 0, sizeof pown);
    memset(lean, 0, sizeof lean);
    memset(ph, 0, sizeof ph);
    memset(col, 0, sizeof col);
    memset(list, 0, sizeof list);
}
int s3d_build_world(const ct_scene *s, s3d_mesh *m)
{
    s3d_find_forget();
    m->nv = m->ni = m->ni_floor = 0;
    if (s->mode != CT_SCENE_WORLD || !s->cells || !s->vram || !s->cgram || !s->map_w ||
        !s->map_h || s->map_w > WS || s->map_h > WS) {
        gw = gh = 0;
        return 0;
    }
    memset(known, 0, sizeof known);
    gw = s->map_w;
    gh = s->map_h;
    gwrap = s->wrap != 0;
    classify(s);
    find_models(s);
    for (int y = 0; y < gh; y++)   /* what stands there does so on flat ground */
        for (int x = 0; x < gw; x++)
            if (have_models && shape_at(s, x, y) && wcls[y][x] != S3D_W_WATER)
                wcls[y][x] = S3D_W_FLAT;
    heights();
    find_marks(s);
    int bad = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++) {
                float hi = corner(x, y);
                for (int k = 1; k < 4; k++) {
                    float v = corner(x + (k & 1), y + (k >> 1));
                    hi = v > hi ? v : hi;
                }
                if ((hi > 0.75f) == pass && !s3d_cell_hooked(s, x, y, m))
                    bad |= emit_cell(s, m, x, y);
            }
        if (pass == 0)
            m->ni_floor = m->ni;
    }
    if (have_models)
        bad |= emit_models(s, m);
    return bad ? -1 : m->ni / 6;
}

/* ---- sprites ---- */

static int oam_entry(const ct_scene *s, int e, int *x, int *y, int *size)
{
    unsigned tile = s->oam[2 * e + 1] & 0x1FF;
    if (s3d_no_names && tile >= 0x1E0 && tile < 0x1EC && s->oam[2 * e] >> 8 == 64)   /* (a place's name) */
        return 0;
    uint16_t w0 = s->oam[2 * e];
    unsigned hi = s->oam[0x100 + e / 8] >> (2 * (e % 8));
    *size = s->obj_size[(hi >> 1) & 1];
    *x = (w0 & 0xFF) | (int)(hi & 1) << 8;
    if (*x >= 256)
        *x -= 512;
    *y = w0 >> 8;
    if (*y >= 224 && *y + *size <= 256)
        return 0;
    if (*y + *size > 256)
        *y -= 256;
    return *x > -*size && *x < 256;
}

/* Target pixel (px, py) at view depth d, back in the world. */
static void unproject(const s3d_view *v, float px, float py, float d, float out[3])
{
    float a = (px - 0.5f * (float)v->w) / v->focal, b = (0.5f * (float)v->h - py) / v->focal;
    for (int k = 0; k < 3; k++)
        out[k] = v->eye[k] + d * (v->fwd[k] + a * v->right[k] + b * v->up[k]);
}

/* An OAM entry's pixels, into its figure (s3d_figure_begin). */
static void figure_entry(const ct_scene *s, int e, uint32_t matter)
{
    int x, y, size;
    if (!oam_entry(s, e, &x, &y, &size))
        return;
    uint16_t w1 = s->oam[2 * e + 1];
    int hf = (w1 >> 14) & 1, vf = (w1 >> 15) & 1, n = size / 8;
    if (s->cgram)
        s3d_figure_look(&s->cgram[128 + 16 * (w1 >> 9 & 7)], matter);
    for (int ty = 0; ty < n; ty++)
        for (int tx = 0; tx < n; tx++) {
            int col = hf ? n - 1 - tx : tx, row = vf ? n - 1 - ty : ty;
            int used = ((((w1 & 0xFF) >> 4) + row) << 4) | (((w1 & 0xF) + col) & 0xF);
            s3d_figure_add(s->vram, S3D_ADDR_MASK, s->obj_chr[(w1 >> 8) & 1] + (uint32_t)used * 16,
                           x + tx * 8, y + ty * 8, hf, vf, 16);
        }
}

/* One OAM entry's 8x8 pieces as a camera-facing rectangle at depth d:
   console pixel (cx, cy) goes to target pixel (ox + cx * kx, oy + cy * ky). */
/* How much nearer the 8x8 tile of a sprite whose corner is at (sx, sy) on the
   target, d away, has to be for no town or castle to cut into it: they are
   solids here, and the party walks over their picture. Where the console has
   them over the sprite (at (x, y) on its screen), it stays behind them. */
static float clear_of_models(const ct_scene *s, const s3d_view *v, int prio, int x, int y, float d, float sx,
                             float sy, float kk)
{
    enum { FAR = 56 };
    int W = gw * 8, H = gh * 8, under = 0;
    if (!have_models || !W || !H)
        return 0;
    for (int k = 0; k < 64; k++) {
        int mx = (s->camera_x + x + (k & 7)) % W, my = (s->camera_y + y + 1 + (k >> 3)) % H;
        mx += mx < 0 ? W : 0;
        my += my < 0 ? H : 0;
        for (int l = 0; l < 2; l++) {
            const ct_scene_layer *L = layer_of(s, l);
            uint16_t e = L ? entry(L, mx >> 3, my >> 3) : 0;
            if (L && prio < (e & 0x2000 ? 3 : 2) && pixel(s, L, e, mx & 7, my & 7)) {
                under++;
                break;
            }
        }
    }
    if (under > 32)
        return 0;
    float need = 0;
    for (int k = 0; k < 9; k++) {
        float a[3], b[3], px = sx + (float)(k % 3 * 4) * kk, py = sy + (float)(k / 3 * 4) * kk;
        unproject(v, px, py, d, a);
        unproject(v, px, py, d - FAR, b);
        for (int t = 0; t < FAR; t++) {
            float q[3];
            for (int i = 0; i < 3; i++)
                q[i] = a[i] + (b[i] - a[i]) * (float)t / FAR;
            int mx = (int)floorf(q[0]), mz = (int)floorf(q[2]);
            if (s->wrap) {
                mx = (mx % W + W) % W;
                mz = (mz % H + H) % H;
            }
            if (q[1] > -6 && (float)col_at(mx, mz) > q[1] && (float)t + 2 > need)
                need = (float)t + 2;
        }
    }
    return need;
}

static void emit_entry(const ct_scene *s, s3d_mesh *m, const s3d_view *v, int e, float d,
                       float ox, float oy, float kx, float ky, uint32_t flags)
{
    int x, y, size;
    if (!oam_entry(s, e, &x, &y, &size))
        return;
    uint16_t w1 = s->oam[2 * e + 1];
    int hf = (w1 >> 14) & 1, vf = (w1 >> 15) & 1, n = size / 8;
    uint32_t base = s->obj_chr[(w1 >> 8) & 1], pal = (w1 >> 9) & 7;
    for (int ty = 0; ty < n; ty++)
        for (int tx = 0; tx < n; tx++) {
            int col = (hf ? n - 1 - tx : tx) * 8, row = (vf ? n - 1 - ty : ty) * 8;
            int used = ((((w1 & 0xFF) >> 4) + (row >> 3)) << 4) | (((w1 & 0xF) + (col >> 3)) & 0xF);
            uint32_t addr = (base + (uint32_t)used * 16) & S3D_ADDR_MASK;
            float x0 = floorf(ox + (float)(x + tx * 8) * kx + 0.5f),
                  x1 = floorf(ox + (float)(x + tx * 8 + 8) * kx + 0.5f),
                  y0 = floorf(oy + (float)(y + ty * 8) * ky + 0.5f),
                  y1 = floorf(oy + (float)(y + ty * 8 + 8) * ky + 0.5f);
            float c[4][3], at = d;
            int hid = 0;
            if (flags & S3D_RAISED && have_models && !s->n_flyers)
                for (int k = 0; k < 64; k++) {
                    int mx = (s->camera_x + x + tx * 8 + (k & 7)) % (gw * 8), my = (s->camera_y + y + ty * 8 + (k >> 3)) % (gh * 8);
                    hid += over[(my < 0 ? my + gh * 8 : my) * PXW + (mx < 0 ? mx + gw * 8 : mx)];
                }
            if (hid > 24)
                at += 64;   /* (the dome is before it, whoever it is part of) */
            else if (flags & S3D_RAISED && !goes_in)
                at -= clear_of_models(s, v, w1 >> 12 & 3, x + tx * 8, y + ty * 8, d, x0, y0, kx);
            unproject(v, x0, y0, at, c[0]);
            unproject(v, x1, y0, at, c[1]);
            unproject(v, x0, y1, at, c[2]);
            unproject(v, x1, y1, at, c[3]);
            s3d_emit_corners(m, c,
                             addr | pal << S3D_PAL_SHIFT | S3D_OBJ |
                                 (uint32_t)S3D_N_SPRITE << S3D_NORMAL_SHIFT | flags,
                             hf, vf);
            if (flags & S3D_RAISED) {
                int cell = s3d_figure_cell(x + tx * 8, y + ty * 8, hf, vf);
                for (int i = m->nv - 4; i >= 0 && i < m->nv; i++)
                    m->v[i].cell = (float)cell;
            }
        }
}

/* What is in the air (ct_scene.flyer): each one's pixels about its middle. */
static uint8_t flyer_px[CT_SCENE_MAX_FLYERS][64][64];
static float flyer_at[CT_SCENE_MAX_FLYERS][4];   /* where; world px to one of its outline */
static int flyer_n;

static void flyer_entry(const ct_scene *s, int e, uint8_t px[64][64], int cx, int cy, int per)
{
    int x, y, size;
    if (!oam_entry(s, e, &x, &y, &size))
        return;
    uint16_t w1 = s->oam[2 * e + 1];
    int hf = (w1 >> 14) & 1, vf = (w1 >> 15) & 1;
    for (int v = 0; v < size; v++)
        for (int u = 0; u < size; u++) {
            int sx = hf ? size - 1 - u : u, sy = vf ? size - 1 - v : v, X = (x + u - cx) / per + 32, Y = (y + v - cy) / per + 32;
            int used = ((((w1 & 0xFF) >> 4) + (sy >> 3)) << 4) | (((w1 & 0xF) + (sx >> 3)) & 0xF);
            uint32_t a = s->obj_chr[(w1 >> 8) & 1] + (uint32_t)used * 16 + (uint32_t)(sy & 7);
            unsigned p = s->vram[a & S3D_ADDR_MASK], q = s->vram[(a + 8) & S3D_ADDR_MASK], b = 7 - (sx & 7);
            if (X >= 0 && Y >= 0 && X < 64 && Y < 64 && (((p | q) >> b | (p | q) >> (8 + b)) & 1))
                px[Y][X] = 255;
        }
}

int s3d_flyer_form(int k, uint8_t *out, int stride, float at[4])
{
    if (k >= flyer_n)
        return 0;
    for (int y = 0; y < 64; y++)
        memcpy(out + y * stride, flyer_px[k][y], 64);
    memcpy(at, flyer_at[k], sizeof flyer_at[k]);
    return 1;
}

int s3d_build_world_sprites(const ct_scene *s, const s3d_view *v, int marks, s3d_mesh *m)
{
    flyer_n = 0;
    m->nv = m->ni = m->ni_floor = 0;
    if (s->mode != CT_SCENE_WORLD || !s->oam || !s->vram || v->focal <= 0)
        return 0;
    s3d_edges_begin();
    float mw = (float)s->map_w * s->cell_px, mh = (float)s->map_h * s->cell_px;

    /* Entrance marks: a small diamond in the middle of each entrance,
       just above the ground (no sprite pixels: the shader draws it). */
    for (int k = 0; marks && k < n_marks; k++) {
        float cx = marks_xz[k][0], cz = marks_xz[k][1];
        if (s->wrap) {   /* the copy nearest the point looked at */
            cx += mw * roundf((v->at[0] - cx) / mw);
            cz += mh * roundf((v->at[2] - cz) / mh);
        }
        float h = s3d_world_height(cx, cz) + 0.6f;
        float c[4][3] = {{cx - 4, h, cz - 4}, {cx + 4, h, cz - 4}, {cx - 4, h, cz + 4},
                         {cx + 4, h, cz + 4}};
        s3d_emit_corners(m, c, S3D_OBJ | (uint32_t)S3D_N_WATER << S3D_NORMAL_SHIFT, 0, 0);
    }

    float to[3] = {v->at[0] - v->eye[0], v->at[1] - v->eye[1], v->at[2] - v->eye[2]};
    float focus = to[0] * v->fwd[0] + to[1] * v->fwd[1] + to[2] * v->fwd[2];
    uint8_t owned[128] = {0};
    for (int e = 0; e < 128; e++)
        owned[e] = s->sprite_off[e / 32] >> (e % 32) & 1;
    for (int k = 0; k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++) {
        const ct_scene_object *o = &s->object[k];
        if (!o->n_pieces)
            continue;
        for (int j = 0; j < o->n_pieces; j++)
            owned[o->piece[j] & 127] = 1;
        float fx = (float)o->x, fz = (float)o->y;
        if (s->wrap) {   /* the copy nearest the point looked at */
            fx += mw * roundf((v->at[0] - fx) / mw);
            fz += mh * roundf((v->at[2] - fz) / mh);
        }
        float F[3] = {fx, s3d_world_height(fx, fz), fz};
        goes_in = !s->n_flyers && o->z >= 0 && o->n_pieces <= 4 &&
                  dome[(((o->y - 3) % (gh * 8) + gh * 8) % (gh * 8)) * PXW + o->x % (gw * 8)];
        if (goes_in)   /* on the floor in there, not up on its roof */
            F[1] = 0;
        if (o->z < 0)   /* it floats: nearer the eye, so that it is seen in the same place */
            for (int i = 0; i < 3; i++)
                F[i] += (v->eye[i] - F[i]) * (float)-o->z / (v->eye[1] - s3d_world_height(fx, fz));
        int in_air = 0;
        for (int j = 0; j < s->n_flyers; j++)
            in_air |= s->flyer[j] == k;
        if (in_air)   /* (level, whatever goes by below) */
            F[1] += (S3D_FLIGHT - F[1]) * s->lift;
        float rel[3] = {F[0] - v->eye[0], F[1] - v->eye[1], F[2] - v->eye[2]};
        float d = rel[0] * v->fwd[0] + rel[1] * v->fwd[1] + rel[2] * v->fwd[2];
        if (d <= 1.0f)
            continue;
        /* Where the foot lands, snapped, and a whole number of target
           pixels per sprite pixel, the ground's own scale there. */
        float sx = 0.5f * (float)v->w +
                   v->focal * (rel[0] * v->right[0] + rel[1] * v->right[1] + rel[2] * v->right[2]) / d;
        float sy = 0.5f * (float)v->h -
                   v->focal * (rel[0] * v->up[0] + rel[1] * v->up[1] + rel[2] * v->up[2]) / d;
        /* All the same size, as the console's: one that sails down the picture
           doesn't double where the rounding does. */
        float kk = floorf(v->focal / focus + 0.5f);
        kk = kk < 1 ? 1 : kk;
        /* The foot's console position: the pieces keep their layout around it. */
        float fcx = (float)o->x - (float)s->moved_x[k] - (float)s->camera_x, fcy = (float)o->y - (float)s->camera_y;
        if (s->wrap) {
            fcx -= mw * roundf(fcx / mw);
            fcy -= mh * roundf(fcy / mh);
        }
        if (in_air)   /* (the console draws it above its place: it is that far up here) */
            fcy -= 16.0f * s->lift;
        float ox = floorf(sx + 0.5f) - fcx * kk, oy = floorf(sy + 0.5f) - fcy * kk;
        int first = m->nv;
        if (in_air && flyer_n < CT_SCENE_MAX_FLYERS) {
            memset(flyer_px[flyer_n], 0, sizeof flyer_px[0]);
            for (int j = 0; j < o->n_pieces; j++)
                flyer_entry(s, o->piece[j] & 127, flyer_px[flyer_n], (int)lroundf(fcx), (int)lroundf(fcy) - 8, 1);
            flyer_at[flyer_n][3] = 1;
            memcpy(flyer_at[flyer_n++], F, sizeof F);
        }
        if (o->z < 0 && flyer_n < CT_SCENE_MAX_FLYERS && !(k && s->object[k - 1].x == o->x && s->object[k - 1].y == o->y)) {
            memset(flyer_px[flyer_n], 0, sizeof flyer_px[0]);   /* (the chained mountain, all its objects) */
            for (int i = k; i < s->n_objects && s->object[i].x == o->x && s->object[i].y == o->y; i++)
                for (int j = 0; j < s->object[i].n_pieces; j++)
                    flyer_entry(s, s->object[i].piece[j] & 127, flyer_px[flyer_n], (int)lroundf(fcx), (int)lroundf(fcy) - 52, 2);
            flyer_at[flyer_n][3] = 2;
            memcpy(flyer_at[flyer_n++], F, sizeof F);
        }
        s3d_figure_begin();
        for (int i = 0; i < s->n_objects && i < CT_SCENE_MAX_OBJECTS; i++)   /* (one figure can be several objects) */
            for (int j = 0; (i == k || (s->object[i].x == o->x && s->object[i].y == o->y && o->n_pieces + s->object[i].n_pieces > 32)) && j < s->object[i].n_pieces; j++)
                figure_entry(s, s->object[i].piece[j] & 127, s->object[i].matter);
        for (int j = 0; j < o->n_pieces; j++) {
            int e = o->piece[j] & 127;
            /* Lower OAM entries draw in front: a hair toward the camera. */
            emit_entry(s, m, v, e, d - (float)(127 - e) * 0.01f, ox, oy, kk, kk, S3D_RAISED);
        }
        goes_in = 0;
        for (int i = first; (in_air || o->z < 0) && i < m->nv; i++)   /* (sky.frag has its shadow) */
            m->v[i].tile &= ~S3D_RAISED;
    }
    /* The rest (captions, cursors): flat over the picture where the console
       drew them, close to the camera. */
    float near_d = v->near * 1.5f;
    float kx = (float)(v->ui_w ? v->ui_w : v->w) / 256.0f, ky = (float)v->h / 224.0f;
    for (int e = 0; e < 128; e++) {
        int x, y, size;
        if (owned[e] || !oam_entry(s, e, &x, &y, &size))
            continue;
        emit_entry(s, m, v, e, near_d - (float)(127 - e) * 0.001f, (float)v->ui_x, 0.0f, kx, ky,
                   S3D_OVERHEAD);
    }
    return m->ni / 6;
}
