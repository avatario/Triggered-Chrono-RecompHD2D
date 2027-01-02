/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 3D diorama geometry (scene3d.h).
 *
 * Heights, which the scene does not have, are inferred per map column:
 *
 * - A cell is "raised" if it is blocked (solid or wall-ish) or has tiles
 *   drawn over sprites (overhead), and is not empty (no tile pixels in
 *   any layer: the void around a map).
 * - Each run of raised cells in a column, seen from the south, stands up
 *   from its south edge: its first hmax cells (fewer for a shorter run)
 *   become a wall facing the camera, cell k of the run from the bottom at
 *   height k..k+1 cells. The rest of the run lies flat at the wall's top,
 *   moved south by the wall's height, so its screen row (z - height) is
 *   where the original drew it: a roof, or the top of a hedge.
 * - A run blocked deeper than its wall is a box: where neighboring
 *   columns' boxes differ in height, side walls close it, textured with
 *   the wall's own tiles. Other runs (posts, trunks, canopies, arches)
 *   stay thin cut-outs.
 * - Overhead tiles over walkable cells belong to the blocked run north of
 *   them (a canopy over its trunk, eaves behind a roof), and only those
 *   tiles rise: the ground under a canopy stays a floor. A long run of
 *   them with nothing blocked (railings, edges) stays on the floor.
 * - Floor the raised cells leave uncovered (behind a wall, north of its
 *   box) is filled with the ground of the cell north of the run.
 *
 * Every quad is an 8x8 tile, so a tile never stretches. */
#include "scene3d.h"
#include "scene3d_spell.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAXC CT_SCENE_MAX_CELLS
#define HMAX_CAP 8

int s3d_cell_hooked(const ct_scene *s, int x, int y, s3d_mesh *m);   /* for scene3d_world.c */
static s3d_cell_hook cell_hook;
static void *cell_hook_user;

void s3d_set_cell_hook(s3d_cell_hook fn, void *user)
{
    cell_hook = fn;
    cell_hook_user = user;
}

/* scene3d_world.c's way to the hook. */
int s3d_cell_hooked(const ct_scene *s, int x, int y, s3d_mesh *m)
{
    return cell_hook && cell_hook(cell_hook_user, s, x, y, m);
}

static s3d_sprite_hook sprite_hook;
static void *sprite_hook_user;

void s3d_set_sprite_hook(s3d_sprite_hook fn, void *user)
{
    sprite_hook = fn;
    sprite_hook_user = user;
}

void s3d_mesh_free(s3d_mesh *m)
{
    free(m->v);
    free(m->idx);
    memset(m, 0, sizeof *m);
}

static int grow(s3d_mesh *m)
{
    int cap = m->cap ? m->cap * 2 : 4096;
    s3d_vertex *v = realloc(m->v, sizeof *v * 4 * (size_t)cap);
    if (!v)
        return -1;
    m->v = v;
    uint32_t *idx = realloc(m->idx, sizeof *idx * 6 * (size_t)cap);
    if (!idx)
        return -1;
    m->idx = idx;
    /* Every quad's two triangles, once for all. */
    static const uint32_t order[6] = {0, 1, 2, 2, 1, 3};
    for (int q = m->cap; q < cap; q++)
        for (int k = 0; k < 6; k++)
            idx[6 * q + k] = 4 * (uint32_t)q + order[k];
    m->cap = cap;
    return 0;
}

static int oom;

/* Room for a big place, had before the first comes (memory not touched yet
   costs a frame then). */
static s3d_mesh tmp;   /* (a place's quads in the order they are found) */
void s3d_reserve(s3d_mesh *map)
{
    for (int k = 0; k < 2; k++) {
        s3d_mesh *m = k ? map : &tmp;
        int had = m->cap;
        while (m->cap < 65536 && !grow(m))
            ;
        if (m->cap > had)
            memset(m->v + 4 * (size_t)had, 0, sizeof *m->v * 4 * (size_t)(m->cap - had));
    }
}

/* s3d_vertex.near of what is emitted now (s3d_build_sprites). */
static float near_px;

void s3d_emit(s3d_mesh *m, const float tl[3], const float u[3], const float v[3], uint32_t tile,
              int hflip, int vflip)
{
    if (m->nv / 4 >= m->cap && grow(m)) {
        oom = 1;
        return;
    }
    s3d_vertex *q = &m->v[m->nv];
    for (int k = 0; k < 4; k++) {
        float a = (float)(k & 1), b = (float)(k >> 1);   /* tl tr bl br */
        q[k].x = tl[0] + 8 * (a * u[0] + b * v[0]);
        q[k].y = tl[1] + 8 * (a * u[1] + b * v[1]);
        q[k].z = tl[2] + 8 * (a * u[2] + b * v[2]);
        q[k].u = 8 * (hflip ? 1 - a : a);
        q[k].v = 8 * (vflip ? 1 - b : b);
        q[k].tile = tile;
        q[k].near = near_px;
        q[k].side = q[k].up = q[k].cell = 0;
    }
    m->nv += 4;
    m->ni += 6;
}

int s3d_emit_corners(s3d_mesh *m, float c[4][3], uint32_t tile, int hflip, int vflip)
{
    if (m->nv / 4 >= m->cap && grow(m)) {
        oom = 1;
        return -1;
    }
    s3d_vertex *q = &m->v[m->nv];
    for (int k = 0; k < 4; k++) {
        float a = (float)(k & 1), b = (float)(k >> 1);   /* tl tr bl br */
        q[k].x = c[k][0];
        q[k].y = c[k][1];
        q[k].z = c[k][2];
        q[k].u = 8 * (hflip ? 1 - a : a);
        q[k].v = 8 * (vflip ? 1 - b : b);
        q[k].tile = tile;
        q[k].near = near_px;
        q[k].side = q[k].up = q[k].cell = 0;
    }
    m->nv += 4;
    m->ni += 6;
    return 0;
}

/* ---- figures' edges ---- */

#define EDGE_CELLS (S3D_EDGE_ROW * S3D_EDGE_ROW)
#define FIG 640          /* the screen and what may hang past it */
#define FIG_AT 192
static uint8_t edge_px[S3D_EDGE_ROW * 8][S3D_EDGE_ROW * 8][4];
static int n_edge;
static uint8_t fig[FIG][FIG];
static uint8_t fig_l[FIG][FIG], fig_k[FIG][FIG];   /* how light it is; 1: matt, 2: metal, 3: gives light, 4: glossy */
static int8_t fig_n[FIG][FIG][2];                  /* which way it faces: right, up */
static int fig_formed;
static uint8_t look_l[16];
static uint32_t look_matter;
static int fig_who;            /* whose figure it is: 1-63 (0: nobody's) */
static int fig_x0 = FIG, fig_y0 = FIG, fig_x1, fig_y1;

const uint8_t *s3d_edges(int *rows)
{
    *rows = (n_edge + S3D_EDGE_ROW - 1) / S3D_EDGE_ROW;
    return edge_px[0][0];
}

void s3d_edges_begin(void) { n_edge = 0; }

void s3d_figure_begin(void)
{
    for (int y = fig_y0; y < fig_y1; y++)
        memset(&fig[y][fig_x0], 0, (size_t)(fig_x1 - fig_x0));
    fig_formed = 0;
    look_matter = 0;
    fig_who = 0;
    memset(look_l, 128, sizeof look_l);
    fig_x0 = fig_y0 = FIG;
    fig_x1 = fig_y1 = 0;
}

void s3d_figure_add(const uint16_t *chr, int mask, uint32_t addr, int x, int y, int hf, int vf, int from)
{
    x += FIG_AT;
    y += FIG_AT;
    if (x < 2 || y < 2 || x + 10 > FIG || y + 10 > FIG)
        return;
    for (int v = 0; v < 8; v++) {
        uint32_t a = addr + (uint32_t)(vf ? 7 - v : v);
        unsigned p = chr[a & (uint32_t)mask], q = chr[(a + 8) & (uint32_t)mask];
        for (int u = 0; u < 8; u++) {
            int b = hf ? u : 7 - u;
            int i = (int)((p >> b & 1) | (p >> (8 + b) & 1) << 1 | (q >> b & 1) << 2 | (q >> (8 + b) & 1) << 3);
            if (i && i < from)
                fig[y + v][x + u] = 1, fig_l[y + v][x + u] = look_l[i],
                fig_k[y + v][x + u] = (uint8_t)(1 + (look_matter >> (2 * i) & 3));
        }
    }
    fig_x0 = x < fig_x0 ? x : fig_x0;
    fig_y0 = y < fig_y0 ? y : fig_y0;
    fig_x1 = x + 8 > fig_x1 ? x + 8 : fig_x1;
    fig_y1 = y + 8 > fig_y1 ? y + 8 : fig_y1;
}

void s3d_figure_look(const uint16_t *pal, uint32_t matter)
{
    look_matter = matter;
    for (int i = 0; i < 16; i++) {
        float l = 0;
        static const float by[3] = {0.21f, 0.72f, 0.07f};
        for (int c = 0; c < 3; c++)
            l += by[c] * powf((float)(pal[i] >> (5 * c) & 31) / 31.0f, 2.2f);
        look_l[i] = (uint8_t)(255 * cbrtf(l));
    }
}

/* in, smeared over sd pixels, of what the mask has only. */
enum { FORM_ROOM = S3D_CRAFT * S3D_CRAFT };
static void smear(const float *in, const uint8_t *mask, int w, int h, float sd, float *out)
{
    static float a[FORM_ROOM], b[FORM_ROOM];
    float g[16];
    int r = (int)(2.4f * sd + 0.9f);
    for (int i = 0; i <= r; i++)
        g[i] = expf(-0.5f * (float)(i * i) / (sd * sd));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float p = 0, q = 0;
            for (int i = x - r < 0 ? -x : -r; i <= r && x + i < w; i++)
                if (mask[y * w + x + i])
                    p += g[abs(i)] * in[y * w + x + i], q += g[abs(i)];
            a[y * w + x] = p, b[y * w + x] = q;
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float p = 0, q = 0;
            if (mask[y * w + x])
                for (int i = y - r < 0 ? -y : -r; i <= r && y + i < h; i++)
                    p += g[abs(i)] * a[(y + i) * w + x], q += g[abs(i)] * b[(y + i) * w + x];
            out[y * w + x] = q > 0 ? p / q : 0;
        }
}

/* The form of what mask has, l: how light it is. n: which way each pixel
   faces, two bytes; d: how high it is. */
static void form_of(const uint8_t *mask, const float *l, int w, int h, float *d, int8_t *n)
{
    static float p[FORM_ROOM], q[FORM_ROOM];
    /* how far in, then as high as a round body is there */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int i = y * w + x;
            float a = x ? d[i - 1] + 1 : 1, b = y ? d[i - w] + 1 : 1;
            float c = x && y ? d[i - w - 1] + 1.41f : 1, e = y && x + 1 < w ? d[i - w + 1] + 1.41f : 1;
            d[i] = mask[i] ? fminf(fminf(a, b), fminf(c, e)) : 0;
        }
    for (int y = h - 1; y >= 0; y--)
        for (int x = w - 1; x >= 0; x--) {
            int i = y * w + x;
            float a = x + 1 < w ? d[i + 1] + 1 : 1, b = y + 1 < h ? d[i + w] + 1 : 1;
            float c = x + 1 < w && y + 1 < h ? d[i + w + 1] + 1.41f : 1, e = x && y + 1 < h ? d[i + w - 1] + 1.41f : 1;
            d[i] = mask[i] ? fminf(d[i], fminf(fminf(a, b), fminf(c, e))) : 0;
        }
    /* (as round as it is wide: what is larger than a person isn't flat between its rims) */
    float R = 6.5f;
    for (int i = 0; i < w * h; i++)
        R = fmaxf(R, fminf(0.9f * d[i], 24.0f));
    for (int i = 0; i < w * h; i++) {
        float in = R - fminf(d[i], R);
        d[i] = mask[i] ? sqrtf(R * R - in * in) : 0;
    }
    smear(d, mask, w, h, 1.0f, d);
    smear(l, mask, w, h, 1.25f, p);
    smear(l, mask, w, h, 3.5f, q);
    for (int i = 0; i < w * h; i++)
        d[i] += mask[i] ? 4.0f * (p[i] - q[i]) : 0;
#define AT(x, y) ((x) < 0 || (y) < 0 || (x) >= w || (y) >= h ? 0 : d[(y) * w + (x)])
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float gx = 0, gy = 0;
            if (mask[y * w + x]) {
                gx = (AT(x + 1, y - 1) + 2 * AT(x + 1, y) + AT(x + 1, y + 1) - AT(x - 1, y - 1) - 2 * AT(x - 1, y) - AT(x - 1, y + 1)) / 16;
                gy = (AT(x - 1, y + 1) + 2 * AT(x, y + 1) + AT(x + 1, y + 1) - AT(x - 1, y - 1) - 2 * AT(x, y - 1) - AT(x + 1, y - 1)) / 16;
            }
            float g = sqrtf(gx * gx + gy * gy), m = g > 0.8f ? 0.8f / g : 1, u = 127.0f / sqrtf(m * m * g * g + 0.85f * 0.85f);
            n[2 * (y * w + x)] = (int8_t)(-gx * m * u);
            n[2 * (y * w + x) + 1] = (int8_t)(gy * m * u);
        }
#undef AT
}

/* Which way every pixel of the figure faces: round as its body is, its light
   parts a little forward, and nothing of its pixels' own steps (they would
   look like bricks). Kept for the pictures seen lately. */
static void figure_form(void)
{
    static struct { uint32_t key, used; int w, h; int8_t *n; } kept[96];
    static uint32_t now;
    static uint8_t mask[S3D_FORM_MAX];
    static float d[S3D_FORM_MAX], l[S3D_FORM_MAX];
    int w = fig_x1 - fig_x0, h = fig_y1 - fig_y0, old = 0;
    fig_formed = 1;
    if (w <= 0 || h <= 0)
        return;
    if (w * h > S3D_FORM_MAX) {
        for (int y = fig_y0; y < fig_y1; y++)
            memset(fig_n[y][fig_x0], 0, 2 * (size_t)w);
        return;
    }
    uint32_t key = 2166136261u;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int i = y * w + x;
            mask[i] = fig[fig_y0 + y][fig_x0 + x];
            l[i] = mask[i] ? (float)fig_l[fig_y0 + y][fig_x0 + x] / 255.0f : 0;
            key = (key ^ (mask[i] ? 1u + fig_l[fig_y0 + y][fig_x0 + x] : 0u)) * 16777619u;
        }
    now++;
    for (int k = 0; k < 96; k++) {
        if (kept[k].n && kept[k].key == key && kept[k].w == w && kept[k].h == h) {
            kept[k].used = now;
            for (int y = 0; y < h; y++)
                memcpy(fig_n[fig_y0 + y][fig_x0], kept[k].n + 2 * y * w, 2 * (size_t)w);
            return;
        }
        old = kept[k].used < kept[old].used ? k : old;
    }
    static int8_t way[2 * S3D_FORM_MAX];
    form_of(mask, l, w, h, d, way);
    for (int y = 0; y < h; y++)
        memcpy(fig_n[fig_y0 + y][fig_x0], way + 2 * y * w, 2 * (size_t)w);
    int8_t *n = realloc(kept[old].n, 2 * (size_t)(w * h));
    if (!n)
        return;
    kept[old].n = n, kept[old].key = key, kept[old].w = w, kept[old].h = h, kept[old].used = now;
    for (int y = 0; y < h; y++)
        memcpy(n + 2 * y * w, fig_n[fig_y0 + y][fig_x0], 2 * (size_t)w);
}

int s3d_figure_cell(int x, int y, int hf, int vf)
{
    x += FIG_AT;
    y += FIG_AT;
    if (n_edge >= EDGE_CELLS || x < 2 || y < 2 || x + 10 > FIG || y + 10 > FIG)
        return 0;
    int c = n_edge++;
    if (!fig_formed)
        figure_form();
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            const uint8_t *f = &fig[y + v][x + u];
            int l = f[-1], rt = f[1], up = f[-FIG], dn = f[FIG], e = 0;
            if (*f && !(l && rt && up && dn)) {
                /* thin: nothing of it is left between its two edges */
                int wide = l && rt ? 3 : l ? 1 + l + f[-2] : rt ? 1 + rt + f[2] : 1;
                int high = up && dn ? 3 : up ? 1 + up + f[-2 * FIG] : dn ? 1 + dn + f[2 * FIG] : 1;
                e = wide < 3 || high < 3 ? 2 : 1;
            }
            uint8_t *to = edge_px[c / S3D_EDGE_ROW * 8 + (vf ? 7 - v : v)][c % S3D_EDGE_ROW * 8 + (hf ? 7 - u : u)];
            const int8_t *way = fig_n[y + v][x + u];
            to[0] = (uint8_t)(e | fig_who << 2);
            to[1] = (uint8_t)(128 + (*f ? way[0] : 0));
            to[2] = (uint8_t)(128 + (*f ? way[1] : 0));
            to[3] = *f ? fig_k[y + v][x + u] : 0;
        }
    return c + 1;
}

static void set_cell(s3d_mesh *m, int cell)
{
    for (int i = m->nv - 4; i >= 0 && i < m->nv; i++)
        m->v[i].cell = (float)cell;
}

/* ---- the map ---- */

typedef struct {
    const ct_scene *s;
    s3d_mesh *m;
    uint8_t empty[MAXC][MAXC];      /* [y][x]: no pixels in any layer */
    uint8_t raised[MAXC][MAXC];
    int8_t run_a[MAXC][MAXC], run_b[MAXC][MAXC], run_h[MAXC][MAXC];   /* -1: not in a run */
    uint8_t solid[MAXC][MAXC];
    uint8_t boxed[MAXC][MAXC];      /* its floor is inside a box */
    uint8_t hooked[MAXC][MAXC];     /* the cell hook drew it (or nothing) */
} build_ctx;

static build_ctx ctx;   /* the last build's, also for placing sprites */
static int ctx_ok;

/* Per world cell (x, z), z up to MAXC + HMAX_CAP: the box top there (px)
   and the run's bottom row, for the side walls. */
static int16_t box_h[MAXC + HMAX_CAP][MAXC];
static int8_t box_b[MAXC + HMAX_CAP][MAXC];

/* Cells with pixels, from the last build: [x0, x1) x [z0, z1), px. */
static int bounds[4];

void s3d_map_bounds(int *x0, int *z0, int *x1, int *z1)
{
    *x0 = bounds[0];
    *z0 = bounds[1];
    *x1 = bounds[2];
    *z1 = bounds[3];
}

int s3d_height_at(int x, int z)
{
    return x < 0 || x >= MAXC || z < 0 || z >= MAXC + HMAX_CAP ? 0 : box_h[z][x];
}

static const ct_scene_layer *layer_of(const ct_scene *s, int l)
{
    return s->layer[l].present && s->layer[l].tiles ? &s->layer[l] : NULL;
}

static uint16_t entry_at(const ct_scene_layer *L, int x, int y, int q)
{
    return L->tiles[(2 * y + (q >> 1)) * CT_SCENE_STRIDE + 2 * x + (q & 1)];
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

/* The color entry e of layer L has all over, or -1. */
static int plain_color(const ct_scene *s, const ct_scene_layer *L, uint16_t e)
{
    uint32_t a = tile_addr(L, e);
    unsigned c = 0;
    for (int p = 0; p < 4; p++) {   /* each plane is all 0 or all 1 */
        unsigned b = s->vram[(a + (p >> 1) * 8u) & S3D_ADDR_MASK] >> (8 * (p & 1)) & 0xFF;
        if (b && b != 0xFF)
            return -1;
        c |= (b & 1) << p;
        for (int r = 1; r < 8; r++)
            if ((s->vram[(a + (p >> 1) * 8u + (unsigned)r) & S3D_ADDR_MASK] >> (8 * (p & 1)) & 0xFF) != b)
                return -1;
    }
    return s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF];
}

/* The void of a map: the tile in its corner, if that is of one color; where
   a few spare ones are kept there, the dark one both right corners have. Its
   place in the layer's tiles, or -1. */
static int void_at(const ct_scene *s, int *layer, uint16_t *color)
{
    if (s->mode != CT_SCENE_FIELD || !s->vram || !s->cgram)
        return -1;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        if (!L || L->bpp != 4 || tile_empty(s, L, L->tiles[0]))
            continue;
        int c = plain_color(s, L, L->tiles[0]);
        if (c < 0)
            break;
        *color = (uint16_t)c, *layer = l;
        return 0;
    }
    int right = 2 * s->map_w - 1, low = (2 * s->map_h - 1) * CT_SCENE_STRIDE;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        uint16_t e = L ? L->tiles[right] : 0;
        if (!L || L->bpp != 4 || tile_empty(s, L, e))
            continue;
        int c = plain_color(s, L, e);
        if (c < 0 || L->tiles[low + right] != e || (c & 31) + (c >> 5 & 31) + (c >> 10 & 31) > 9)
            break;
        *color = (uint16_t)c, *layer = l;
        return right;
    }
    return -1;
}

/* Whether tile (x, y) shows nothing but the void, of color vc. */
static int all_void(const ct_scene *s, int x, int y, uint16_t vc)
{
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        uint16_t e = L ? L->tiles[y * CT_SCENE_STRIDE + x] : 0;
        if (!L || L->bpp != 4 || tile_empty(s, L, e))
            continue;
        return plain_color(s, L, e) == vc;
    }
    return 1;
}

int s3d_void_color(const ct_scene *s, uint16_t *color)
{
    int l;
    return void_at(s, &l, color) >= 0;
}

/* Of the 256 px of cell (x, y), how many show nothing but the void. */
static int void_px(const ct_scene *s, int x, int y, uint16_t vc)
{
    int n = 0;
    for (int q = 0; q < 4; q++)
        for (int k = 0; k < 64; k++) {
            int shown = 0;
            for (int l = 0; l < 2 && !shown; l++) {
                const ct_scene_layer *L = layer_of(s, l);
                if (!L || L->bpp != 4)
                    continue;
                uint16_t e = entry_at(L, x, y, q);
                int u = e & 0x4000 ? k & 7 : 7 - (k & 7), v = e & 0x8000 ? 7 - (k >> 3) : k >> 3;
                uint32_t a = tile_addr(L, e) + (uint32_t)v;
                unsigned w0 = s->vram[a & S3D_ADDR_MASK] >> u, w1 = s->vram[(a + 8) & S3D_ADDR_MASK] >> u;
                unsigned c = (w0 & 1) | (w0 >> 8 & 1) << 1 | (w1 & 1) << 2 | (w1 >> 8 & 1) << 3;
                if (!c)
                    continue;
                shown = 1;
                n += s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF] == vc;
            }
            n += !shown;
        }
    return n;
}

int s3d_rooms(const ct_scene *s, uint8_t *label)
{
    enum { N = S3D_ROOM_TILES };
    static uint8_t on[N][N];
    static uint16_t from[N * N], of[N][N];
    uint16_t vc;
    int void_l = -1, void_i = void_at(s, &void_l, &vc), hides = void_i >= 0 && !void_l ? s->layer[0].tiles[void_i] : -1;
    memset(label, 0, N * N);
    if (!s->cells || void_i < 0 || s->map_w * 2 > N || s->map_h * 2 > N)
        return 0;
    int W = 2 * s->map_w, H = 2 * s->map_h;
    memset(on, 0, sizeof on);
    memset(of, 0, sizeof of);
    for (int y = 0; y < H / 2; y++)
        for (int x = 0; x < W / 2; x++)
            for (int q = 0; q < 4; q++)
                for (int l = 0; l < 2; l++) {
                    const ct_scene_layer *L = layer_of(s, l);
                    if (!L || L->bpp != 4)
                        continue;
                    uint16_t e = entry_at(L, x, y, q);
                    if (!l && e == hides)   /* (what the void covers isn't there) */
                        break;
                    uint32_t a = tile_addr(L, e);
                    for (int r = 0; r < 8; r++) {
                        unsigned p = s->vram[(a + (unsigned)r) & S3D_ADDR_MASK], w = s->vram[(a + 8 + (unsigned)r) & S3D_ADDR_MASK];
                        for (int k = 0; k < 8; k++) {
                            unsigned c = (p >> k & 1) | (p >> (8 + k) & 1) << 1 | (w >> k & 1) << 2 | (w >> (8 + k) & 1) << 3;
                            if (c && s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF] != vc)
                                on[2 * y + (q >> 1)][2 * x + (q & 1)] = 1;
                        }
                    }
                }
    int n = 0, shown[256] = {0}, sizes[256] = {0}, corner = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (!on[y][x] || of[y][x] || n >= 254)
                continue;
            n++;
            int head = 0, tail = 0, floors = 0;
            from[tail++] = (uint16_t)(y * N + x);
            of[y][x] = (uint16_t)n;
            while (head < tail) {
                int at = from[head++], ty = at / N, tx = at % N;
                const ct_scene_cell *c = &s->cells[ty / 2 * CT_SCENE_MAX_CELLS + tx / 2];
                floors += c->cls != CT_CELL_SOLID && c->cls != CT_CELL_UNKNOWN;
                for (int b = -2; b <= 2; b++)
                    for (int a = -2; a <= 2; a++) {
                        int v = ty + b, u = tx + a;
                        if (v < 0 || u < 0 || v >= H || u >= W || !on[v][u] || of[v][u])
                            continue;
                        of[v][u] = (uint16_t)n;
                        from[tail++] = (uint16_t)(v * N + u);
                    }
            }
            sizes[n] = tail;
            corner = y < 2 && x < 4 && tail <= 40 ? n : corner;   /* (a few in the very corner: spare ones, below) */
            if (floors >= 8 && corner != n)
                shown[n] = 1;
        }
    int rooms = 0, spare = 0;
    for (int k = 1; k <= n; k++)
        shown[k] = shown[k] ? ++rooms : 0;
    /* A few tiles far from any floor: what the game keeps there to change
       the map with. Never shown. */
    for (int k = 1; k <= n; k++) {
        if (shown[k] || sizes[k] > 160)
            continue;
        int near = 0, kept = corner == k;
        for (int y = 0; y < H && !near && !kept; y++)
            for (int x = 0; x < W && !near; x++)
                for (int b = -8; of[y][x] == k && b <= 8 && !near; b += 2)
                    for (int a = -8; a <= 8 && !near; a += 2)
                        near = y + b >= 0 && x + a >= 0 && y + b < H && x + a < W && of[y + b][x + a] != k &&
                                       shown[of[y + b][x + a]] != S3D_ROOM_NEVER
                                   ? shown[of[y + b][x + a]] : 0;
        shown[k] = near ? near : S3D_ROOM_NEVER;   /* (part of the room it is by) */
        spare |= !near;
    }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            label[y * N + x] = (uint8_t)shown[of[y][x]];
    /* (its outer walls stand on the line to the bare tile beside it: that one too) */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int k = 0; k < 9 && !of[y][x] && !label[y * N + x]; k++) {
                int u = x + (k * 4 + 1) % 9 % 3 - 1, v = y + (k * 4 + 1) % 9 / 3 - 1;
                if (u >= 0 && v >= 0 && u < W && v < H && of[v][u])
                    label[y * N + x] = (uint8_t)shown[of[v][u]];
            }
    return rooms > 1 || spare ? rooms : 0;
}

static float sinks[S3D_MAX_SINKS][3], sand_col[3];
static int n_sinks;
/* Sand: what has the hue of the commonest color there, with more of it all
   round. Where it lies dark it sinks. */
static void find_sand(const ct_scene *s, uint8_t *out, int W, int H)
{
    enum { S = 8 * CT_SCENE_STRIDE };
    static uint32_t count[32768];
    static uint8_t is[S][S], cell[S / 16][S / 16];
    int best = 0;
    memset(count, 0, sizeof count);
    memset(is, 0, sizeof is);
    memset(cell, 0, sizeof cell);
    for (int y = 1; y < H; y += 3)
        for (int x = 1; x < W; x += 3) {
            int c = s3d_color_at(s, x, y);
            if (c > 0 && (c & 31) > (c >> 10 & 31) + 3)
                best = ++count[c] > count[best] ? c : best;
        }
    float l = 0;
    for (int k = 0; k < 3; k++)
        sand_col[k] = (float)(best >> (5 * k) & 31) / 31.0f, l += sand_col[k] * sand_col[k];
    l = sqrtf(l);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int c = s3d_color_at(s, x, y);
            float v[3] = {(float)(c & 31) / 31.0f, (float)(c >> 5 & 31) / 31.0f, (float)(c >> 10 & 31) / 31.0f};
            float m = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), dot = c > 0 ? (v[0] * sand_col[0] + v[1] * sand_col[1] + v[2] * sand_col[2]) / (m * l + 1e-4f) : 0;
            is[y][x] = (uint8_t)(dot > 0.982f && m > 0.48f * l && m < 1.3f * l ? m < 0.80f * l ? 2 : 1 : 0);
        }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int n = 0, all = 0;
            for (int j = -4; j <= 4; j += 2)
                for (int i = -4; i <= 4; i += 2)
                    if (x + i >= 0 && y + j >= 0 && x + i < W && y + j < H)
                        n += is[y + j][x + i] != 0, all++;
            if (is[y][x] && 10 * n > 7 * all)
                out[4 * (y * S + x)] = 180;
            cell[y / 16][x / 16] = (uint8_t)(cell[y / 16][x / 16] + (is[y][x] == 2 && 10 * n > 7 * all && !((x | y) & 1)));   /* (of 64) */
        }
    for (int y = 0; y < H / 16; y++)
        for (int x = 0; x < W / 16; x++) {
            if (cell[y][x] < 24 || n_sinks == S3D_MAX_SINKS)
                continue;
            int todo[400], n = 0, got = 0;
            float cx = 0, cy = 0;
            todo[n++] = y * 64 + x, cell[y][x] = 0;
            while (n && got < 380) {
                int a = todo[--n], u = a % 64, v = a / 64;
                cx += 16.0f * (float)u + 8, cy += 16.0f * (float)v + 8, got++;
                for (int j = -2; j <= 2; j++)   /* (past what stands in the middle) */
                    for (int i = -2; i <= 2; i++)
                        if (u + i >= 0 && v + j >= 0 && u + i < W / 16 && v + j < H / 16 && cell[v + j][u + i] >= 12 && n < 399)
                            cell[v + j][u + i] = 0, todo[n++] = (v + j) * 64 + u + i;
            }
            if (got < 3)
                continue;
            sinks[n_sinks][0] = cx / (float)got, sinks[n_sinks][1] = cy / (float)got;
            sinks[n_sinks++][2] = fmaxf(22, fminf(9.5f * sqrtf((float)got), 64));
        }
}
const uint8_t *s3d_below_map(const ct_scene *s, float stone[3])
{
    enum { S = 8 * CT_SCENE_STRIDE, T_ = S / 8 };
    _Alignas(4) static uint8_t out[S * S * 4];
    static uint8_t is[S][S];   /* 0 something, 1 dark, 2 the void */
    static int todo[S * S];
    static float near_[2][T_][T_];
    uint16_t vc;
    if (!s->cells || s->map_w * 16 > S || s->map_h * 16 > S)
        return NULL;
    if (!s3d_void_color(s, &vc)) {
        if (!s->sand)
            return NULL;
        vc = 0x8000;   /* (no such color) */
    }
    int W = 16 * s->map_w, H = 16 * s->map_h, n = 0;
    memset(is, 2, sizeof is);
    /* Of each tile, 1: looked at, 2: it covers all, 4: nothing, 8: some of it is dark. */
    static uint8_t how[2][0x2000];
    memset(how, 0, sizeof how);
    for (int y = 0; y < H / 16; y++)
        for (int x = 0; x < W / 16; x++)
            for (int q = 0; q < 4; q++) {
                int X = 16 * x + 8 * (q & 1), Y = 16 * y + 8 * (q >> 1), dark = 0, plain = 0;
                for (int l = 0; l < 2; l++) {
                    const ct_scene_layer *L = layer_of(s, l);
                    if (!L || L->bpp != 4)
                        continue;
                    uint16_t e = entry_at(L, x, y, q);
                    uint8_t *w = &how[l][e & 0x1FFF];
                    for (int k = 0, some = 0; !*w || k; k = k + 1 & 63) {
                        uint32_t a = tile_addr(L, e) + (uint32_t)(k >> 3);
                        unsigned w0 = s->vram[a & S3D_ADDR_MASK] >> (k & 7), w1 = s->vram[(a + 8) & S3D_ADDR_MASK] >> (k & 7);
                        unsigned c = (w0 & 1) | (w0 >> 8 & 1) << 1 | (w1 & 1) << 2 | (w1 >> 8 & 1) << 3;
                        some += c != 0;
                        *w |= c && s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF] == vc ? 8 : 0;
                        if (k == 63)
                            *w |= (uint8_t)(1 | (some == 64 ? 2 : !some ? 4 : 0));
                        if (k == 63)
                            break;
                    }
                    plain = (*w & 10) == 2;
                    if (!(*w & 4))
                        break;
                }
                if (plain) {   /* (most) */
                    for (int v = 0; v < 8; v++)
                        memset(&is[Y + v][X], 0, 8);
                    continue;
                }
                for (int k = 0; k < 64; k++) {
                    int v_ = 1;
                    for (int l = 0; l < 2; l++) {
                        const ct_scene_layer *L = layer_of(s, l);
                        if (!L || L->bpp != 4)
                            continue;
                        uint16_t e = entry_at(L, x, y, q);
                        int u = e & 0x4000 ? k & 7 : 7 - (k & 7), v = e & 0x8000 ? 7 - (k >> 3) : k >> 3;
                        uint32_t a = tile_addr(L, e) + (uint32_t)v;
                        unsigned w0 = s->vram[a & S3D_ADDR_MASK] >> u, w1 = s->vram[(a + 8) & S3D_ADDR_MASK] >> u;
                        unsigned c = (w0 & 1) | (w0 >> 8 & 1) << 1 | (w1 & 1) << 2 | (w1 >> 8 & 1) << 3;
                        if (!c)
                            continue;
                        v_ = s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF] == vc;
                        break;
                    }
                    is[Y + (k >> 3)][X + (k & 7)] = (uint8_t)v_;
                    dark += v_;
                }
                if (dark == 64)
                    for (int k = 0; k < 64; k++) {
                        is[Y + (k >> 3)][X + (k & 7)] = 2;
                        if ((k & 7) % 7 == 0 || (k >> 3) % 7 == 0)
                            todo[n++] = (Y + (k >> 3)) * S + X + (k & 7);
                    }
            }
    int open = n;
    while (n) {   /* on into the tiles beside it */
        int at = todo[--n], x = at % S, y = at / S;
        for (int k = 0; k < 4; k++) {
            int u = x + (k == 0) - (k == 1), v = y + (k == 2) - (k == 3);
            if (u >= 0 && v >= 0 && u < W && v < H && is[v][u] == 1)
                is[v][u] = 2, todo[n++] = v * S + u;
        }
    }
    n_sinks = 0;
    if (!open && !s->sand)
        return NULL;
    for (int y = 0; y < T_; y++)
        for (int x = 0; x < T_; x++)
            near_[0][y][x] = is[8 * y + 4][8 * x + 4] != 2;
    for (int pass = 0; pass < 6; pass++)
        for (int y = 0; y < T_; y++)
            for (int x = 0; x < T_; x++) {
                float m = 0;
                for (int k = -2; k <= 2; k++) {
                    int u = pass & 1 ? x : x + k, v = pass & 1 ? y + k : y;
                    m += u < 0 || v < 0 || u >= T_ || v >= T_ ? 0 : near_[pass & 1][v][u];
                }
                near_[!(pass & 1)][y][x] = m / 5;
            }
    float sum[3] = {0}, count = 0.01f;
    for (int ty = 0; ty < T_; ty++)
        for (int tx = 0; tx < T_; tx++) {
            int tu = tx + 1 < T_ ? tx + 1 : tx, tv = ty + 1 < T_ ? ty + 1 : ty;
            float n0 = near_[0][ty][tx], n1 = near_[0][ty][tu], n2 = near_[0][tv][tx], n3 = near_[0][tv][tu];
            int same = n0 == n1 && n0 == n2 && n0 == n3, all = (int)(255 * fminf(1.6f * n0, 1));   /* (most are) */
            uint64_t some = 0, both = ~0ull;
            for (int v = 0; v < 8; v++) {
                uint64_t w;
                memcpy(&w, &is[8 * ty + v][8 * tx], 8);
                some |= w, both &= w;
            }
            if (same && (!some || both == 0x0202020202020202ull)) {   /* (nearly all) */
                const uint8_t o[4] = {some ? 0 : 255, some ? 255 : 0, (uint8_t)all, 255};
                uint32_t w, *to = (uint32_t *)(void *)out + 8 * ty * S + 8 * tx;
                memcpy(&w, o, 4);
                for (int k = 0; k < 64; k++)
                    to[(k >> 3) * S + (k & 7)] = w;
                continue;
            }
            for (int k = 0; k < 64; k++) {
                int x = 8 * tx + (k & 7), y = 8 * ty + (k >> 3);
                uint8_t *o = &out[4 * (y * S + x)];
                float fx = (float)(k & 7) / 8, fy = (float)(k >> 3) / 8;
                o[0] = is[y][x] == 2 ? 0 : 255;
                o[1] = is[y][x] == 2 ? 255 : 0;
                o[2] = (uint8_t)(same ? all : (int)(255 * fminf(1.6f * ((n0 * (1 - fx) + n1 * fx) * (1 - fy) + (n2 * (1 - fx) + n3 * fx) * fy), 1)));
                o[3] = 255;
            }
        }
    for (int y = 3; y < S; y += 7)
        for (int x = 3; x < S; x += 7) {
            int c = is[y][x] ? -1 : s3d_color_at(s, x, y);
            if (c < 0)
                continue;
            for (int k = 0; k < 3; k++)
                sum[k] += (float)(c >> (5 * k) & 31) / 31.0f;
            count++;
        }
    for (int k = 0; k < 3; k++)
        stone[k] = sum[k] / count;
    if (s->sand)
        find_sand(s, out, W, H);
    return out;
}
int s3d_sinks(float sink[S3D_MAX_SINKS][3], float color[3])
{
    memcpy(sink, sinks, sizeof sinks);
    memcpy(color, sand_col, sizeof sand_col);
    return n_sinks;
}

int s3d_off_floor(const ct_scene *s, int x, int y)
{
    uint16_t vc;
    x >>= 4;
    y >>= 4;
    if (s->mode != CT_SCENE_FIELD || !s->cells || x < 0 || y < 1 || x >= s->map_w ||
        y + 1 >= s->map_h || !s3d_void_color(s, &vc))
        return 0;
    const ct_scene_cell *c = &s->cells[y * CT_SCENE_MAX_CELLS + x];
    const ct_scene_cell *in = c - CT_SCENE_MAX_CELLS, *out = c + CT_SCENE_MAX_CELLS;
    if (c->cls == CT_CELL_SOLID || (c->flags & CT_CELL_EVENT) || in->cls == CT_CELL_SOLID ||
        out->cls != CT_CELL_SOLID || (out->flags & CT_CELL_EVENT))
        return 0;
    return void_px(s, x, y, vc) >= 208 && void_px(s, x, y - 1, vc) < 208;
}

static uint32_t pack(const ct_scene_layer *L, uint16_t e, int normal, uint32_t flags)
{
    return tile_addr(L, e) | (uint32_t)((e >> 10) & 7) << S3D_PAL_SHIFT |
           (L->bpp == 2 ? S3D_2BPP : 0) | (uint32_t)normal << S3D_NORMAL_SHIFT |
           (e & 0x2000 ? S3D_OVERHEAD : 0) | flags;
}

/* The layers drawn as geometry, back to front: BG2, then BG1. (The third
   layer is mostly color-math effects in map views; it stays out.) */
static const int draw_layers[2] = {1, 0};

/* One quarter (q) of a 16x16 placement: origin O of the cell's top-left,
   U and V its image axes, N its normal for the layer lift. */
typedef struct {
    float o[3], u[3], v[3];
    int normal;
    uint32_t flags;
} place;

static void emit_quarter(build_ctx *c, const ct_scene_layer *L, uint16_t e, const place *p, int q,
                         int layer_rank, uint32_t extra)
{
    static const float nrm[6][3] = {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}, {-1, 0, 0}, {0, 0, -1},
                                    {0, 0, 1}};
    float lift = 0.06f * (float)layer_rank;   /* the front layer a hair in front */
    float tl[3];
    for (int k = 0; k < 3; k++)
        tl[k] = p->o[k] + 8 * (float)(q & 1) * p->u[k] + 8 * (float)(q >> 1) * p->v[k] +
                lift * nrm[p->normal][k];
    s3d_emit(c->m, tl, p->u, p->v, pack(L, e, p->normal, p->flags | extra), e & 0x4000,
             e & 0x8000);
}

static void floor_place(place *p, int x, int y)
{
    *p = (place){{(float)x * 16, 0, (float)y * 16}, {1, 0, 0}, {0, 0, 1}, S3D_N_UP, 0};
}

/* Where cell (x, y), in a run, goes. */
static void raised_place(const build_ctx *c, place *p, int x, int y)
{
    int b = c->run_b[y][x], h = c->run_h[y][x], k = b - y;
    if (k < h)   /* the wall, facing south */
        *p = (place){{(float)x * 16, (float)(k + 1) * 16, (float)(b + 1) * 16},
                     {1, 0, 0}, {0, -1, 0}, S3D_N_SOUTH, S3D_RAISED};
    else         /* on top */
        *p = (place){{(float)x * 16, (float)h * 16, (float)(y + h) * 16},
                     {1, 0, 0}, {0, 0, 1}, S3D_N_UP, S3D_RAISED};
}

static int plain_dark(const ct_scene *s, const ct_scene_layer *L, uint16_t e);

/* A cell that shows one dark color and nothing else: no wall, however
   blocked it is. */
static int blank_cell(const ct_scene *s, int x, int y)
{
    for (int q = 0; q < 4; q++) {
        int dark = 0;
        for (int li = 1; li >= 0 && !dark; li--) {   /* front to back */
            const ct_scene_layer *L = layer_of(s, draw_layers[li]);
            uint16_t e = L ? entry_at(L, x, y, q) : 0;
            if (!L || tile_empty(s, L, e))
                continue;
            if (!plain_dark(s, L, e))
                return 0;
            dark = 1;
        }
    }
    return 1;
}

static int shaped;   /* its tiles say what they show, or are guessed at */

static void find_runs(build_ctx *c)
{
    const ct_scene *s = c->s;
    bounds[0] = bounds[1] = 1 << 20;
    bounds[2] = bounds[3] = 0;
    memset(c->run_a, -1, sizeof c->run_a);
    memset(c->run_b, -1, sizeof c->run_b);
    memset(c->run_h, -1, sizeof c->run_h);
    for (int y = 0; y < s->map_h; y++)
        for (int x = 0; x < s->map_w; x++) {
            const ct_scene_cell *cl = &s->cells[y * CT_SCENE_MAX_CELLS + x];
            int empty = 1;
            for (int li = 0; li < 2 && empty; li++) {
                const ct_scene_layer *L = layer_of(s, draw_layers[li]);
                for (int q = 0; L && q < 4 && empty; q++)
                    empty = tile_empty(s, L, entry_at(L, x, y, q));
            }
            c->empty[y][x] = (uint8_t)empty;
            if (!empty) {
                bounds[0] = x * 16 < bounds[0] ? x * 16 : bounds[0];
                bounds[1] = y * 16 < bounds[1] ? y * 16 : bounds[1];
                bounds[2] = x * 16 + 16 > bounds[2] ? x * 16 + 16 : bounds[2];
                bounds[3] = y * 16 + 16 > bounds[3] ? y * 16 + 16 : bounds[3];
            }
            c->solid[y][x] = s->front != 2 && (cl->cls == CT_CELL_SOLID || cl->cls == CT_CELL_WALLISH);
            c->raised[y][x] = s->front != 2 && !empty && !blank_cell(s, x, y) && (c->solid[y][x] || (cl->flags & CT_CELL_OVERHEAD));
        }
    /* What stands alone beside a way up, or beside its end, is that's own
       (a ladder's rails), and no wall. */
    for (int y = 0; y < s->map_h; y++)
        for (int x = 0; x < s->map_w; x++)
            for (int d = -1; d <= 1; d += 2) {
                int up = y > 0 && s->cells[(y - 1) * CT_SCENE_MAX_CELLS + x].raw == 0x1E, n = x + d;
                if ((up || s->cells[y * CT_SCENE_MAX_CELLS + x].raw == 0x1E) && n >= 0 && n < s->map_w && c->raised[y][n] &&
                    (n + d < 0 || n + d >= s->map_w || !c->raised[y][n + d] ||
                     (up && !c->raised[y - 1][n] && (y + 1 >= s->map_h || !c->raised[y + 1][n]))))
                    c->raised[y][n] = 0;
            }
    /* A way up a wall is part of the wall. */
    for (int y = 0; !shaped && y < s->map_h; y++)
        for (int x = 0; x < s->map_w; x++) {
            int e = x, wall = 0;
            while (e < s->map_w && s->cells[y * CT_SCENE_MAX_CELLS + e].raw == 0x1E)
                e++;
            if (e == x)
                continue;
            wall = (x > 0 && c->raised[y][x - 1] && c->solid[y][x - 1]) || (e < s->map_w && c->raised[y][e] && c->solid[y][e]);
            for (; x < e; x++)
                if (wall && !c->empty[y][x])
                    c->raised[y][x] = c->solid[y][x] = 1;
        }
}

static void mark_runs(build_ctx *c, int hmax)
{
    const ct_scene *s = c->s;
    memset(box_h, 0, sizeof box_h);
    memset(box_b, -1, sizeof box_b);
    for (int x = 0; x < s->map_w; x++)
        for (int y = s->map_h - 1; y >= 0; y--) {
            if (!c->raised[y][x])
                continue;
            /* Overhead tiles over walkable cells belong to a blocked run
               north of them (a canopy over its trunk, a roof's eaves), not
               south: a run that holds blocked cells starts with one. */
            int b = y;
            while (y > 0 && c->raised[y - 1][x] && (c->solid[y][x] || !c->solid[y - 1][x]))
                y--;
            int a = y, len = b - a + 1, h = len < hmax ? len : hmax, nsolid = 0;
            for (int r = a; r <= b; r++)
                nsolid += c->solid[r][x];
            int tall = 0;
            while (tall < len && s->cells[(b - tall) * CT_SCENE_MAX_CELLS + x].flags & CT_CELL_TALL)
                tall++;
            h = tall > h ? tall : h;
            /* Long runs of overhead tiles over walkable ground (railings,
               edges drawn over sprites) stay on the floor: standing them
               up would make walls the original never had. */
            if (!nsolid && len > hmax) {
                for (int r = a; r <= b; r++)
                    c->raised[r][x] = 0;
                continue;
            }
            for (int r = a; r <= b; r++) {
                c->run_a[r][x] = (int8_t)a;
                c->run_b[r][x] = (int8_t)b;
                c->run_h[r][x] = (int8_t)h;
            }
            /* The box under the top, closed by side walls: only where the
               run is solid deeper than its wall (a canopy over a short
               trunk is a cut-out with a lid, not a block). */
            for (int z = a + h; z <= b && nsolid > h; z++) {
                c->boxed[z][x] = 1;
                box_h[z][x] = (int16_t)(h * 16);
                box_b[z][x] = (int8_t)b;
            }
        }
}

/* The cell's own quads: floor, raised, or both (a walkable overhead cell). */
static void emit_cell(build_ctx *c, int x, int y)
{
    const ct_scene *s = c->s;
    if (c->empty[y][x])
        return;
    int in_run = c->run_b[y][x] >= 0, solid = c->solid[y][x];
    place fl, up = {0};
    floor_place(&fl, x, y);
    if (in_run)
        raised_place(c, &up, x, y);
    /* The far edge of a top, before the foot of what stands behind: it is the
       one's below. */
    place cap = up;
    int capped = s->cells[y * CT_SCENE_MAX_CELLS + x].flags & CT_CELL_CAP && y + 1 < s->map_h &&
                 c->run_b[y + 1][x] >= 0 && c->run_b[y + 1][x] != c->run_b[y][x];
    if (capped) {
        int h = c->run_h[y + 1][x];
        cap = (place){{(float)x * 16, (float)h * 16, (float)(y + h) * 16}, {1, 0, 0}, {0, 0, 1}, S3D_N_UP, S3D_RAISED};
    }
    int floor_drawn[4] = {0};
    for (int li = 0; li < 2; li++) {
        int l = draw_layers[li];
        const ct_scene_layer *L = layer_of(s, l);
        for (int q = 0; L && q < 4; q++) {
            uint16_t e = entry_at(L, x, y, q);
            if (tile_empty(s, L, e))
                continue;
            int top = !l && s->cells[y * CT_SCENE_MAX_CELLS + x].flags & CT_CELL_CAP;
            int rise = (top && capped) || (in_run && (solid || (e & 0x2000) || top));
            /* The back layer's floor is opaque: its color 0 is the backdrop. */
            uint32_t base = !rise && li == 0 ? S3D_OPAQUE : 0;
            if (!rise)
                floor_drawn[q] = 1;
            emit_quarter(c, L, e, top && capped ? &cap : rise ? &up : &fl, q, li, base);
        }
    }
    /* Ground under raised tiles that no box covers: the ground north of the
       run, else south of it. */
    if (!in_run || c->boxed[y][x])
        return;
    int src = -1, sx = x;
    for (int k = 0; k < 2 && src < 0; k++) {
        int r = k == 0 ? c->run_a[y][x] - 1 : c->run_b[y][x] + 1;
        if (r >= 0 && r < s->map_h && !c->raised[r][x] && !c->empty[r][x])
            src = r;
    }
    /* Else the cell beside it, west or east (a post between two others). */
    for (int k = 0; k < 2 && src < 0; k++) {
        int nx = k == 0 ? x - 1 : x + 1;
        if (nx >= 0 && nx < s->map_w && !c->raised[y][nx] && !c->empty[y][nx]) {
            src = y;
            sx = nx;
        }
    }
    if (src < 0)
        return;
    for (int li = 0; li < 2; li++) {
        const ct_scene_layer *L = layer_of(s, draw_layers[li]);
        for (int q = 0; L && q < 4; q++) {
            if (floor_drawn[q])
                continue;
            uint16_t e = entry_at(L, sx, src, q);
            if (!tile_empty(s, L, e) && !(e & 0x2000))
                emit_quarter(c, L, e, &fl, q, li, li == 0 ? S3D_OPAQUE : 0);
        }
    }
}

/* Whether nothing is painted along a top's side (cell (x, y); east or west):
   the dark past a wall's outline, not the wall. */
static int map_pixel(const ct_scene *s, const ct_scene_layer *L, int x, int y, float c[3]);
static int bare_edge(const ct_scene *s, int x, int y, int east)
{
    if (x < 0 || y < 0 || x >= s->map_w || y >= s->map_h)
        return 0;
    int lit = 0;
    for (int k = 0; k < 128; k++) {
        float c[3];
        for (int i = 0; i < 2; i++) {
            const ct_scene_layer *L = layer_of(s, draw_layers[1 - i]);
            if (L && L->bpp == 4 && map_pixel(s, L, 16 * x + (east ? 8 : 0) + (k & 7), 16 * y + (k >> 3), c)) {
                lit += c[0] + c[1] + c[2] > 0.25f;
                break;
            }
        }
    }
    return lit < 4;
}

/* Of the 64 px of tile (x, y) of layer l, how many show more than black. */
static int painted_px(const ct_scene *s, int l, int x, int y)
{
    const ct_scene_layer *L = layer_of(s, l);
    uint16_t e = L ? L->tiles[y * CT_SCENE_STRIDE + x] : 0;
    int n = 0;
    for (int k = 0; L && L->bpp == 4 && k < 64; k++) {
        uint32_t a = tile_addr(L, e) + (uint32_t)(k >> 3);
        unsigned w0 = s->vram[a & S3D_ADDR_MASK] >> (k & 7), w1 = s->vram[(a + 8) & S3D_ADDR_MASK] >> (k & 7);
        unsigned i = (w0 & 1) | (w0 >> 8 & 1) << 1 | (w1 & 1) << 2 | (w1 >> 8 & 1) << 3;
        uint16_t v = i ? s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + i) & 0xFF] : 0;
        n += (v & 31) + (v >> 5 & 31) + (v >> 10 & 31) > 6;
    }
    return n;
}

/* The same of cell (x, y), of 256. */
static int painted_cell(const ct_scene *s, int x, int y)
{
    int n = 0;
    for (int q = 0; q < 4; q++) {
        int a = painted_px(s, 0, 2 * x + (q & 1), 2 * y + (q >> 1)), b = painted_px(s, 1, 2 * x + (q & 1), 2 * y + (q >> 1));
        n += a > b ? a : b;
    }
    return n;
}

/* The nearest two columns of wall n cells high that are drawn whole, for the
   side of one that is drawn as a rim only (see wall_run): the first's x, and
   *row of their foot; or -1. */
static int cell_run(build_ctx *c, int x, int y, int n, int *row)
{
    const ct_scene *s = c->s;
    int best = 1 << 30, at = -1;
    for (int z = y - 20 > 0 ? y - 20 : 0; z < s->map_h + HMAX_CAP && z < y + 20; z++)
        for (int cx = x - 14 > 0 ? x - 14 : 0, ok = 0, was = -1; cx < s->map_w && cx < x + 14; cx++) {
            int b = box_b[z][cx], px = 0, k = 0;
            for (; box_h[z][cx] == 16 * n && k < n && b - k >= 0; k++) {
                int p = c->empty[b - k][cx] || c->hooked[b - k][cx] ? 0 : painted_cell(s, cx, b - k);
                if (p < 90)
                    break;
                px += p;
            }
            ok = k == n && px >= 125 * n ? (b == was ? ok + 1 : 1) : 0, was = b;
            if (ok >= 2 && abs(cx - x) + abs(z - y) < best)
                best = abs(cx - x) + abs(z - y), at = cx - 1, *row = b;
        }
    return at;
}

/* Side walls where neighboring columns' boxes differ in height. */
static void emit_sides(build_ctx *c)
{
    const ct_scene *s = c->s;
    for (int z = 0; z < s->map_h + HMAX_CAP; z++)
        for (int x = -1; x < s->map_w; x++) {
            int h1 = x >= 0 ? box_h[z][x] : 0, h2 = x + 1 < s->map_w ? box_h[z][x + 1] : 0;
            if (h1 == h2)
                continue;
            int east = h1 > h2;               /* column x's east face, else x+1's west face */
            int src = east ? x : x + 1, lo = (east ? h2 : h1) / 16, hi = (east ? h1 : h2) / 16;
            int b = box_b[z][src];
            float X = (float)(x + 1) * 16;
            if (bare_edge(s, src, z - hi, east) ||
                (z >= hi && z - hi < s->map_h && s->cells[(z - hi) * CT_SCENE_MAX_CELLS + src].flags & CT_CELL_CAP))
                continue;
            int px = 0, run = -1, run_b = 0;
            for (int k = 0; k < hi && b - k >= 0; k++)
                px += painted_cell(s, src, b - k);
            if (!lo && hi >= 2 && px < 100 * hi)   /* (a rim alone would make a grille of it) */
                run = cell_run(c, src, z, hi, &run_b);
            for (int k = lo; k < hi; k++) {
                int sy = b - k, sx = src;   /* the wall cell at that height */
                if (run >= 0)
                    sy = run_b - k, sx = run + (east ? 1 - (z & 1) : z & 1);
                if (sy < 0 || c->empty[sy][sx] || c->hooked[sy][sx])
                    continue;
                place p = east ? (place){{X, (float)(k + 1) * 16, (float)(z + 1) * 16},
                                         {0, 0, -1}, {0, -1, 0}, S3D_N_EAST, S3D_RAISED}
                               : (place){{X, (float)(k + 1) * 16, (float)z * 16},
                                         {0, 0, 1}, {0, -1, 0}, S3D_N_WEST, S3D_RAISED};
                for (int li = 0; li < 2; li++) {
                    const ct_scene_layer *L = layer_of(s, draw_layers[li]);
                    for (int q = 0; L && q < 4; q++) {
                        uint16_t e = entry_at(L, sx, sy, q);
                        if (!tile_empty(s, L, e))
                            emit_quarter(c, L, e, &p, q, li, li == 0 ? S3D_OPAQUE : 0);
                    }
                }
            }
        }
}

/* ---- the map, when the module says what its tiles show (ct_scene_layer
   .shapes) ----
   Every 8x8 tile is placed on its own, by its column read from the south:
   a front tile stands on what the column has reached so far, a top lies at
   that height. A tile at height h goes as far south as it is high, so its
   screen row stays the original's. */

#define T (2 * MAXC)
typedef struct {
    char kind;       /* 'f' upright, 't', 'b' or 'P' (a post's), 'h' (a hedge's), 'w' (a wall's) flat, 's' or 'r'
                        leaning, '_' floor, 0 nothing */
    uint8_t loose;   /* a decal (1) or a cutout (2): no part of the box */
    int16_t h, z;    /* its height (lower edge); an upright one's plane, a
                        leaning one's lower edge */
    uint16_t one;    /* the free-standing thing it is part of (ones), 0: none */
} spot;
static spot spots[2][T][T];   /* [layer][row][column], 8 px units */
/* The floor's height at each tile's south and north edge (scene3d_levels.h). */
static float lv_lo[T][T], lv_hi[T][T];
static int have_levels, have_terrain;
static uint8_t sky_low[T][T];   /* where the sky was drawn and the ground goes on to it */
static float ground_at(const ct_scene *s, float x, float y);
static uint8_t rails[2][T][T];   /* banisters: 1, or the number of one beside stairs + 1 */
static uint8_t posts[2][T][T];   /* the same: a post's front */
static uint8_t barky[2][T][T];   /* a trunk in the picture, even if it is part of the crown's round */
static uint8_t sunk[T][T];       /* the back layer's tile is far below */
static uint8_t slab[2][T][T], turned[2][T][T];   /* solid out of their picture (scene3d_turned.h) */
static int is_turned(char k);
#define BELOW 72.0f              /* px: how far */
static uint8_t leaves[2][T][T];  /* foliage (1) or the trunks under it (2) */

/* A tile that is one very dark color all over: the void between rooms. */
static int plain_under(const ct_scene *s, const ct_scene_layer *L, uint16_t e, int light)
{
    uint32_t a = tile_addr(L, e);
    unsigned c = 0;
    if (L->bpp != 4 || !s->cgram)
        return 0;
    for (int p = 0; p < 4; p++) {
        unsigned b = s->vram[(a + (p >> 1) * 8u) & S3D_ADDR_MASK] >> (8 * (p & 1)) & 0xFF;
        if (b && b != 0xFF)
            return 0;
        c |= (b & 1) << p;
        for (uint32_t r = 1; r < 8; r++)
            if ((s->vram[(a + (p >> 1) * 8u + r) & S3D_ADDR_MASK] >> (8 * (p & 1)) & 0xFF) != b)
                return 0;
    }
    uint16_t v = s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF];
    return (v & 31) + (v >> 5 & 31) + (v >> 10 & 31) < light;
}

static int plain_dark(const ct_scene *s, const ct_scene_layer *L, uint16_t e)
{
    return plain_under(s, L, e, 14);
}

static int coverage(const ct_scene *s, int l, int x, int y);

static int coverage(const ct_scene *s, int l, int x, int y), goes_over(const ct_scene *s, int x, int y);
static char shape_at(const build_ctx *c, int l, int x, int y, int *empty)
{
    const ct_scene_layer *L = layer_of(c->s, l);
    if (!L || c->hooked[y / 2][x / 2])
        return 0;
    *empty = tile_empty(c->s, L, L->tiles[y * CT_SCENE_STRIDE + x]);
    char k = L->shapes ? L->shapes[y * CT_SCENE_STRIDE + x] : CT_SHAPE_AUTO;
    k = k == CT_SHAPE_SKY ? CT_SHAPE_FRONT : k;
    if (*empty) {
        /* A clear corner of a thing still counts for its height. */
        int any = 0;
        for (int q = 0; q < 4 && !any; q++)
            any = !tile_empty(c->s, L, entry_at(L, x / 2, y / 2, q));
        if (!any || !strchr("fFtbsrPULRITWABCD123456789", k))
            return 0;
    }
    if (k == CT_SHAPE_AUTO)
        k = !c->raised[y / 2][x / 2] ||
                    c->s->cells[(y / 2) * CT_SCENE_MAX_CELLS + x / 2].cls == CT_CELL_STAIRS ? CT_SHAPE_FLOOR
            : plain_dark(c->s, L, L->tiles[y * CT_SCENE_STRIDE + x]) ? CT_SHAPE_DECAL
            : !c->solid[y / 2][x / 2] ? CT_SHAPE_FLOOR
            /* something hung on the back layer's wall */
            : !l && layer_of(c->s, 1) && coverage(c->s, 0, x, y) < 60 && coverage(c->s, 1, x, y) >= 48
                ? CT_SHAPE_DECAL : '6';
    return k;
}

#define SOLID(k) ((k) == CT_SHAPE_THIN || (k) == CT_SHAPE_THICK || (k) == CT_SHAPE_BASE)
/* Each free-standing thing's tiles: over the ground line under all of it
   (z), this high (h: a tile's top). */
static void stand_solids(int W, int H)
{
    static uint16_t from[1024];
    for (int l = 0; l < 2; l++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                if (!SOLID(spots[l][y][x].kind) || spots[l][y][x].z)
                    continue;
                int head = 0, tail = 0, foot = y;
                from[tail++] = (uint16_t)(y * T + x);
                spots[l][y][x].z = 1;
                while (head < tail) {
                    int ty = from[head] / T, tx = from[head] % T;
                    head++;
                    foot = ty > foot ? ty : foot;
                    for (int b = -1; b <= 1; b++)
                        for (int a = -1; a <= 1; a++) {
                            int v = ty + b, u = tx + a;
                            if (v < 0 || u < 0 || v >= H || u >= W || tail >= 1024 || !SOLID(spots[l][v][u].kind) ||
                                spots[l][v][u].z)
                                continue;
                            spots[l][v][u].z = 1;
                            from[tail++] = (uint16_t)(v * T + u);
                        }
                }
                for (int k = 0; k < tail; k++) {
                    spot *p = &spots[l][from[k] / T][from[k] % T];
                    p->z = (int16_t)(8 * foot + 8);
                    p->h = (int16_t)(p->z - 8 * (from[k] / T));
                }
            }
}

/* No two of a kind are quite alike: each free-standing thing is a little
   taller or smaller, leans a little, and is a shade lighter or darker than
   the next one of the same picture. Its foot stays where it is. */
enum { MAX_ONES = 2048 };
static struct { int16_t x0, x1, y0, foot; } ones[MAX_ONES];
static int n_ones;
static int alone(const spot *p) { return SOLID(p->kind) || (p->kind == 'f' && p->loose == 2); }
static void find_ones(int W, int H)
{
    static uint16_t from[1024];
    n_ones = 1;
    for (int l = 0; l < 2; l++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                if (!alone(&spots[l][y][x]) || spots[l][y][x].one || n_ones >= MAX_ONES)
                    continue;
                int head = 0, tail = 0, a = x, b = x, foot = y;
                from[tail++] = (uint16_t)(y * T + x);
                spots[l][y][x].one = (uint16_t)n_ones;
                while (head < tail) {
                    int ty = from[head] / T, tx = from[head] % T;
                    head++;
                    a = tx < a ? tx : a, b = tx > b ? tx : b, foot = ty > foot ? ty : foot;
                    for (int k = 0; k < 9; k++) {
                        int v = ty + k / 3 - 1, u = tx + k % 3 - 1;
                        if (v < 0 || u < 0 || v >= H || u >= W || tail >= 1024 || !alone(&spots[l][v][u]) || spots[l][v][u].one)
                            continue;
                        spots[l][v][u].one = (uint16_t)n_ones;
                        from[tail++] = (uint16_t)(v * T + u);
                    }
                }
                ones[n_ones].x0 = (int16_t)(8 * a), ones[n_ones].x1 = (int16_t)(8 * b + 8);
                ones[n_ones].y0 = (int16_t)(8 * y), ones[n_ones++].foot = (int16_t)(8 * foot + 8);
            }
}
static float one_rand(int k, int n)   /* -1 to 1 */
{
    uint32_t h = (uint32_t)ones[k].x0 * 374761393u + (uint32_t)ones[k].foot * 668265263u + (uint32_t)n * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 32767.5f - 1;
}
/* What was made of it since vertex v0. */
static void unlike(s3d_mesh *m, int v0, const spot *p)
{
    int k = p->one;
    if (!k)
        return;
    float wide = (float)(ones[k].x1 - ones[k].x0), mid = 0.5f * (float)(ones[k].x0 + ones[k].x1), foot = (float)ones[k].foot;
    int free_ = wide <= 48 && ones[k].foot - ones[k].y0 <= 64;   /* (a fence's or a counter's pieces meet others) */
    float size = free_ ? 1 + 0.085f * one_rand(k, 0) : 1, broad = free_ ? size + 0.04f * one_rand(k, 1) : 1;
    float lean = free_ ? 0.055f * one_rand(k, 2) : 0, shade = 0.09f * one_rand(k, 3);
    float base = (float)p->z - foot;   /* (the height of the ground it is on) */
    base = base > 0 ? base : 0;
    for (int i = v0; i < m->nv; i++) {
        s3d_vertex *v = &m->v[i];
        float h = v->y - base;
        h = h > 0 ? h : 0;
        v->x = mid + (v->x - mid) * broad + lean * h;
        v->y += h * (size - 1);
        v->side = shade;
    }
}

/* A room's outline beside a wall stands up with it; else it is on the floor. */
static void stand_edges(const build_ctx *c, int W, int H)
{
    const ct_scene_layer *L = layer_of(c->s, 0);
    for (int y = 0; L && L->shapes && y < H; y++) {
        const char *k = L->shapes + y * CT_SCENE_STRIDE;
        for (int x = 0; x < W; x++)
            for (int d = -1; d <= 1 && k[x] == CT_SHAPE_EDGE && spots[0][y][x].kind == '_'; d += 2)
                if (x + d >= 0 && x + d < W && k[x + d] != CT_SHAPE_EDGE &&
                    spots[0][y][x + d].kind == 'f' && !spots[0][y][x + d].loose)
                    spots[0][y][x] = spots[0][y][x + d];
    }
}

static int is_mass(const ct_scene *s, int x, int y)
{
    const ct_scene_layer *L = layer_of(s, 0);
    char k = L && L->shapes ? L->shapes[y * CT_SCENE_STRIDE + x] : 0;
    return k == CT_SHAPE_MASS || k == CT_SHAPE_RIM;
}
/* Which of the dark is the top of something solid (CT_SHAPE_MASS): what
   neither reaches the map's edge nor has a wall standing at its back. */
static uint8_t solid_dark[T][T];
static void find_masses(const build_ctx *c)
{
    static uint16_t from[T * T];
    static uint8_t seen[T][T];
    const ct_scene_layer *L = layer_of(c->s, 0);
    int W = 2 * c->s->map_w, H = 2 * c->s->map_h;
    memset(solid_dark, 0, sizeof solid_dark);
    memset(seen, 0, sizeof seen);
    for (int i = 0; L && L->shapes && i < W * H; i++) {
        int head = 0, tail = 0, outside = 0;
        if (!is_mass(c->s, i % W, i / W) || seen[i / W][i % W])
            continue;
        from[tail++] = (uint16_t)(i / W * T + i % W);
        seen[i / W][i % W] = 1;
        while (head < tail) {
            int y = from[head] / T, x = from[head] % T;
            head++;
            outside |= !x || !y || x == W - 1 || y == H - 1;
            for (int k = 0; k < 4; k++) {
                int u = x + (k == 0) - (k == 1), v = y + (k == 2) - (k == 3);
                if (u < 0 || v < 0 || u >= W || v >= H)
                    continue;
                char q = L->shapes[v * CT_SCENE_STRIDE + u];
                if (k == 3 && q == CT_SHAPE_FRONT)   /* (a foot is on the floor behind it) */
                    outside = 1;
                if (is_mass(c->s, u, v) && !seen[v][u])
                    seen[v][u] = 1, from[tail++] = (uint16_t)(v * T + u);
            }
        }
        for (int k = 0; k < tail && !outside; k++)
            solid_dark[from[k] / T][from[k] % T] = 1;
    }
    /* What of its rim goes on up from the head of a wall is as high, as long
       as no wall stands on it. */
    for (int x = 0; L && L->shapes && x < W; x++)
        for (int y = H - 2; y >= 0; y--) {
            const char *k = L->shapes + x;
            if (k[(y + 1) * CT_SCENE_STRIDE] != CT_SHAPE_RIM || k[y * CT_SCENE_STRIDE] != CT_SHAPE_MASS)
                continue;
            int top = y;
            while (top >= 0 && k[top * CT_SCENE_STRIDE] == CT_SHAPE_MASS && plain_color(c->s, L, L->tiles[top * CT_SCENE_STRIDE + x]) < 0)
                top--;
            for (int v = y; v > top && top >= 0 && k[top * CT_SCENE_STRIDE] != CT_SHAPE_FRONT; v--)
                solid_dark[v][x] = 1;
        }
}

static uint8_t rooted[2][CT_SCENE_STRIDE][CT_SCENE_STRIDE];   /* CT_SHAPE_ROOTED */
static uint8_t treetop[2][CT_SCENE_STRIDE][CT_SCENE_STRIDE];    /* CT_SHAPE_CROWN */
/* Whether the cut-out at (x, y) goes on in the one at (u, y + 1). */
static int grows(int l, int m, int x, int y, int u)
{
    return !treetop[l][y][x] || rooted[m][y + 1][u];
}
static void place_shapes(build_ctx *c)
{
    find_masses(c);
    memset(spots, 0, sizeof spots);
    memset(posts, 0, sizeof posts);
    memset(leaves, 0, sizeof leaves);
    memset(barky, 0, sizeof barky);
    memset(rooted, 0, sizeof rooted);
    memset(treetop, 0, sizeof treetop);
    memset(rails, 0, sizeof rails);
    for (int x = 0; x < 2 * c->s->map_w; x++) {
        int own[2] = {0, 0}, cap = 0, deck[2] = {0, 0};   /* deck: 1 on a flat top, 2 on what stands at its back */
        char below[2] = {0, 0};
        int bare = 0;   /* rows with nothing drawn on them, from the last thing down */
        const int H_ = 2 * c->s->map_h;
        for (int y = H_ - 1; y >= 0; y--) {
            /* (what is south of the camera's limits is another place: nothing here stands on it) */
            if (c->s->area[2] > 0 && 8 * y + 8 == c->s->area[3])
                own[0] = own[1] = below[0] = below[1] = cap = bare = 0;
            /* A wall stands where its drawing ends, not at the far end of
               the dark below it. */
            int hollow = 0;
            if (blank_cell(c->s, x / 2, y / 2))
                hollow = ++bare >= 8 && own[0] >= 64;
            else {
                if (bare >= 8 && own[0] >= 64 && own[1] >= 0)
                    own[0] = own[1] = below[0] = below[1] = cap = 0;
                bare = 0;
            }
            char k[2];
            int was[2] = {own[0], own[1]}, had[2] = {deck[0], deck[1]};
            for (int l = 0; l < 2; l++) {
                int empty = 0;
                k[l] = shape_at(c, l, x, y, &empty);
                if (k[l] == CT_SHAPE_ROOTED)
                    k[l] = CT_SHAPE_CUTOUT, rooted[l][y][x] = !empty;
                if (k[l] == CT_SHAPE_CROWN)
                    k[l] = CT_SHAPE_CUTOUT, treetop[l][y][x] = !empty;
                if (k[l] == CT_SHAPE_MASS || k[l] == CT_SHAPE_RIM)
                    k[l] = !l && (solid_dark[y][x] || k[l] == CT_SHAPE_RIM) ? CT_SHAPE_TOP : CT_SHAPE_FLOOR;
                /* What ground on the front layer hides whole does not stand up out of it. */
                if (l && k[l] == CT_SHAPE_CUTOUT && k[0] == CT_SHAPE_FLOOR && coverage(c->s, 0, x, y) >= 64 && !goes_over(c->s, x, y))
                    k[l] = CT_SHAPE_FLOOR;
                spot *p = &spots[l][y][x];
                int hedge = 0;
                slab[l][y][x] = k[l] == CT_SHAPE_SLAB && !empty;
                if (l)
                    sunk[y][x] = k[l] == CT_SHAPE_BELOW && !empty;
                if (k[l] == CT_SHAPE_BELOW) {
                    *p = (spot){empty ? 0 : '_', 1, 0, 0};
                    own[l] = 0;
                    continue;
                }
                turned[l][y][x] = is_turned(k[l]);
                if (turned[l][y][x]) {
                    *p = (spot){CT_SHAPE_TURNED, 1, 0, 0};
                    continue;
                }
                if (k[l] == CT_SHAPE_SLAB)
                    k[l] = CT_SHAPE_DECAL;
                if (k[l] == CT_SHAPE_BALL) {
                    *p = (spot){empty ? 0 : CT_SHAPE_BALL, 1, 0, 0};
                    own[l] = 0;
                    continue;
                }
                if (k[l] == CT_SHAPE_RAIL) {
                    k[l] = '2';
                    rails[l][y][x] = !empty;
                }
                if (k[l] == CT_SHAPE_LEAVES || k[l] == CT_SHAPE_TRUNKS) {
                    /* (not on a machine with a deck before them: they are behind it) */
                    if (was[!l] > was[l] && had[!l] < 2)
                        was[l] = was[!l];
                    /* (over the trunks' feet the dark is leaves in the shade: part of
                       the same rounded crown) */
                    char k_ = k[l];
                    int trunk = k_ == CT_SHAPE_TRUNKS && was[l] < 32, most = 32;
                    k[l] = was[l] < most ? CT_SHAPE_FRONT : CT_SHAPE_TOP;
                    hedge = 1;
                    barky[l][y][x] = k_ == CT_SHAPE_TRUNKS;
                    leaves[l][y][x] = trunk ? 2 : 1;
                }
                if (hollow) {   /* (the dark itself: nothing that stands) */
                    *p = (spot){'_', 0, 0, 0};
                    own[l] = was[l] + 8;
                    continue;
                }
                int base = was[l] || (k[l] >= '1' && k[l] <= '9') || (hedge && had[!l] == 2) ? was[l] : was[!l];
                own[l] = 0;
                int wall = k[l] >= '1' && k[l] <= '9';
                if (wall)
                    k[l] = base < 8 * (k[l] - '0') ? CT_SHAPE_FRONT : CT_SHAPE_TOP;
                if (k[l] == CT_SHAPE_FOOT || (k[l] >= 'A' && k[l] <= 'D')) {
                    base = k[l] == CT_SHAPE_FOOT ? 0 : 8 * (k[l] - 'A' + 1);
                    k[l] = CT_SHAPE_FRONT;
                }
                int post = k[l] == CT_SHAPE_POST_UP || k[l] == CT_SHAPE_POST_LOW;
                if (post) {
                    base = k[l] == CT_SHAPE_POST_UP ? 8 : 0;
                    k[l] = CT_SHAPE_FRONT;
                }
                if (k[l] == CT_SHAPE_POST) {
                    *p = (spot){'P', 0, 16, 0};
                    own[l] = 0;
                } else if (k[l] == CT_SHAPE_FRONT) {
                    *p = (spot){'f', 0, (int16_t)base, (int16_t)(8 * y + 8 + base)};
                    posts[l][y][x] = (uint8_t)post;
                    own[l] = base + 8;
                } else if (k[l] == CT_SHAPE_TOP || k[l] == CT_SHAPE_BED) {
                    *p = (spot){!base ? '_' : hedge ? 'h' : wall ? 'w' : k[l], 0, (int16_t)base, 0};
                    own[l] = base;
                } else if (k[l] == CT_SHAPE_SLOPE || k[l] == CT_SHAPE_ROUND) {
                    *p = (spot){k[l], 0, (int16_t)base, (int16_t)(8 * y + 8 + base)};
                    own[l] = base + 4;
                } else if (k[l] == CT_SHAPE_TENT || k[l] == CT_SHAPE_INSIDE)
                    *p = (spot){k[l], 1, 0, 0};
                else if (k[l] == CT_SHAPE_THIN || k[l] == CT_SHAPE_THICK || k[l] == CT_SHAPE_BASE)
                    *p = (spot){k[l], 1, 0, 0};
                else if (k[l] == CT_SHAPE_FLOOR || k[l] == CT_SHAPE_EDGE || k[l] == CT_SHAPE_STAIRS ||
                         k[l] == CT_SHAPE_ROCK || k[l] == CT_SHAPE_FALL || k[l] == CT_SHAPE_WATER)
                    *p = (spot){'_', 0, 0, 0};
                deck[l] = own[l] < 8 ? 0 : p->kind == 't' ? 1 : p->kind == 'f' && deck[l] ? 2 : deck[l];
                if (empty)
                    p->kind = 0, leaves[l][y][x] = 0;
            }
            for (int l = 1; l >= 0; l--) {
                if (turned[l][y][x])
                    own[l] = own[!l];
                if (k[l] != CT_SHAPE_CUTOUT && k[l] != CT_SHAPE_DECAL)
                    continue;
                spot *p = &spots[l][y][x];
                const spot *o = &spots[!l][y][x];
                int on = o->kind && (!o->loose || (!l && slab[0][y][x] && o->kind == 't'));
                own[l] = own[!l];
                /* The outline just above a wall is the wall's top. */
                int top = was[0] > was[1] ? was[0] : was[1];
                /* (a table's top may be longer: its picture goes on up) */
                if (cap >= 2 && top == 16 && k[l] == CT_SHAPE_DECAL && (y & 1) && l && y + 1 < H_ && !plain_dark(c->s, layer_of(c->s, l), layer_of(c->s, l)->tiles[y * CT_SCENE_STRIDE + x]) &&
                    !((layer_of(c->s, l)->tiles[y * CT_SCENE_STRIDE + x] ^ layer_of(c->s, l)->tiles[(y + 1) * CT_SCENE_STRIDE + x]) >> 10 & 7))
                    cap -= 2;
                if (k[l] == CT_SHAPE_DECAL && (!k[!l] || (l && slab[0][y][x])) && top && cap < 2) {
                    *p = (spot){'t', 1, (int16_t)top, 0};
                    own[l] = top;
                    cap++;
                    continue;
                }
                if (k[l] == CT_SHAPE_DECAL)
                    *p = on && !(l == 1 && leaves[0][y][x]) ? *o : (spot){'_', 0, 0, 0};   /* (not up on the leaves before it) */
                else if (below[l] == CT_SHAPE_CUTOUT && grows(l, l, x, y, x))
                    *p = (spot){'f', 1, (int16_t)(spots[l][y + 1][x].h + 8), spots[l][y + 1][x].z};
                else if (below[!l] == CT_SHAPE_CUTOUT && k[!l] != CT_SHAPE_CUTOUT && grows(l, !l, x, y, x))   /* (drawn on both layers) */
                    *p = (spot){'f', 1, (int16_t)(spots[!l][y + 1][x].h + 8), spots[!l][y + 1][x].z};
                else if (on && o->kind == 'f')
                    *p = (spot){'f', 1, o->h, (int16_t)(o->z + 1)};
                else
                    *p = (spot){'f', 1, (int16_t)(on ? o->h : 0),
                                (int16_t)(8 * y + 8 + (on ? o->h : 0))};
                p->loose = k[l] == CT_SHAPE_CUTOUT ? 2 : 1;
            }
            if (k[!0] || k[0] != CT_SHAPE_DECAL)
                cap = 0;
            below[0] = k[0];
            below[1] = k[1];
        }
    }
    stand_solids(2 * c->s->map_w, 2 * c->s->map_h);
    find_ones(2 * c->s->map_w, 2 * c->s->map_h);
    stand_edges(c, 2 * c->s->map_w, 2 * c->s->map_h);
    /* A cutout's columns that end higher (a flag beside its pole) stand
       where the longest one does. */
    int W = 2 * c->s->map_w, H = 2 * c->s->map_h;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < W; i++) {
            int x = pass ? W - 1 - i : i, n = pass ? x + 1 : x - 1;
            if (n < 0 || n >= W)
                continue;
            for (int l = 0; l < 2; l++)
                for (int y = H - 1; y >= 0; y--) {
                    int up = 0, top = y;
                    for (; top >= 0 && spots[l][top][x].loose == 2 && (top == y || grows(l, l, x, top, x)); top--) {
                        const spot *a = &spots[l][top][x];
                        for (int k = -1; k <= 1; k++) {   /* (or corner to corner) */
                            if (top + k < 0 || top + k >= H || spots[l][top + k][n].loose != 2 ||
                                (k > 0 && !grows(l, l, x, top, n)) || (k < 0 && !grows(l, l, n, top - 1, x)))
                                continue;
                            int d = spots[l][top + k][n].h + 8 * k - a->h;
                            up = d > up ? d : up;
                        }
                    }
                    for (int r = y; up && r > top; r--) {
                        spots[l][r][x].h = (int16_t)(spots[l][r][x].h + up);
                        spots[l][r][x].z = (int16_t)(spots[l][r][x].z + up);
                    }
                    if (top < y)   /* (the next one may begin right above) */
                        y = top >= 0 && spots[l][top][x].loose == 2 ? top + 1 : top;
                }
        }
}

/* Pixels the tile at (x, y) of layer l draws, of 64. */
static int8_t covers[2][0x400];   /* while a map is built: 1 + that of each tile, 0: not known yet */
static int covers_on;
static int coverage(const ct_scene *s, int l, int x, int y)
{
    const ct_scene_layer *L = layer_of(s, l);
    if (!L)   /* (some places have one only) */
        return 0;
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    if (covers_on && covers[l][e & 0x3FF])
        return covers[l][e & 0x3FF] - 1;
    uint32_t a = tile_addr(L, e);
    int n = 0;
    for (uint32_t r = 0; r < 8; r++) {
        unsigned w = s->vram[(a + r) & S3D_ADDR_MASK];
        if (L->bpp == 4)
            w |= s->vram[(a + 8 + r) & S3D_ADDR_MASK];
        for (w = (w | w >> 8) & 0xFF; w; w &= w - 1)
            n++;
    }
    if (covers_on)
        covers[l][e & 0x3FF] = (int8_t)(n + 1);
    return n;
}

/* Whether the back layer's tile at (x, y) is drawn over the front one's. */
static int goes_over(const ct_scene *s, int x, int y)
{
    const ct_scene_layer *f = layer_of(s, 0), *b = layer_of(s, 1);
    int at = y * CT_SCENE_STRIDE + x;
    return f && b && b->tiles[at] & 0x2000 && !(f->tiles[at] & 0x2000);
}

static void emit_tile(build_ctx *c, int l, int x, int y, const float o[3], const float u[3],
                      const float v[3], int normal, uint32_t flags)
{
    static const float nrm[4][3] = {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}, {-1, 0, 0}};
    const ct_scene_layer *L = layer_of(c->s, l);
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    float tl[3], lift = l ? 0.0f : 0.06f;
    /* As the console has it: a back tile with priority is over a front one without. */
    if (l && goes_over(c->s, x, y))
        lift = 0.12f;
    if (!l && !goes_over(c->s, x, y))
        flags |= S3D_MIXED;
    flags |= l ? S3D_BACK : 0;
    if (L->shapes && L->shapes[y * CT_SCENE_STRIDE + x] == CT_SHAPE_SKY)
        flags |= S3D_ALONE | S3D_SHINE;
    if (c->s->lava && l && normal == S3D_N_SOUTH && (e >> 10 & 7) == 4)   /* the sky: no shadow falls on it */
        flags |= S3D_ALONE;
    for (int k = 0; k < 3; k++)
        tl[k] = o[k] + lift * nrm[normal][k];
    s3d_emit(c->m, tl, u, v, pack(L, e, normal, flags), e & 0x4000, e & 0x8000);
}

/* The front tile of the thing whose top is at (x, y) of layer l, at height
   h: down its column. Returns its layer, *row its row; -1: none. */
static int front_of(const ct_scene *s, int x, int y, int h, int *row)
{
    for (int r = y + 1; r < 2 * s->map_h && r <= y + 24; r++)
        for (int l = 0; l < 2; l++)
            if (spots[l][r][x].kind == 'f' && !spots[l][r][x].loose && spots[l][r][x].h == h) {
                *row = r;
                return l;
            }
    return -1;
}

/* A front tile of a post at height h, for one whose own is hidden: from the
   nearest post that shows it. */
static int post_face(const ct_scene *s, int x, int y, int h, int *fx, int *row)
{
    for (int d = 0; d <= 12; d++)
        for (int r = y - 12 > 0 ? y - 12 : 0; r < 2 * s->map_h && r <= y + 12; r++)
            for (int k = 0; k < 4; k++) {
                int c = k & 1 ? x + d : x - d;
                const spot *p = c >= 0 && c < 2 * s->map_w ? &spots[k >> 1][r][c] : NULL;
                if (p && p->kind == 'f' && posts[k >> 1][r][c] && p->h == h) {
                    *fx = c;
                    *row = r;
                    return k >> 1;
                }
            }
    return -1;
}

static int is_top(char k) { return k == 't' || k == 'b' || k == 's' || k == 'r' || k == 'P' || k == 'h' || k == 'w'; }

/* The height of the top at floor position (x, z), 8 px units; 0: none. */
static int16_t top_h[T + 32][T];

/* Nothing is painted there on either layer, the dark between rooms: the
   layer that shows it, + 1. */
static int dark_top(const ct_scene *s, int x, int y)
{
    int any = 0;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        uint16_t e = L ? L->tiles[y * CT_SCENE_STRIDE + x] : 0;
        if (!L || tile_empty(s, L, e))
            continue;
        if (!plain_dark(s, L, e))
            return 0;
        any = l + 1;
    }
    return any;
}

/* A wall at the room's edge is drawn as its rim only. The nearest stretch of
   wall that is drawn whole, RUN columns of it and n tiles high, stands in for
   its side: the column it begins at, *l and *row (of its foot), or -1. */
enum { RUN = 4 };
static int wall_run(const ct_scene *s, int x, int y, int n, int *l, int *row)
{
    int W = 2 * s->map_w, H = 2 * s->map_h, best = 1 << 30, at = -1;
    for (int r = y - 40 > n ? y - 40 : n; r < H && r < y + 40; r++)
        for (int q = 0; q < 2; q++)
            for (int cx = x - 28 > 0 ? x - 28 : 0, ok = 0; cx < W && cx <= x + 28; cx++) {
                int px = 0, k = 0, low = spots[q][r][cx].h;   /* (on a terrace: from there) */
                for (; k < n; k++) {
                    const spot *p = &spots[q][r - k][cx];
                    if (p->kind != 'f' || p->loose || p->h != low + 8 * k || coverage(s, q, cx, r - k) < 62 || (low & 7) || (!k && low && lv_lo[r][cx] != low))
                        break;
                    px += painted_px(s, q, cx, r - k);
                }
                ok = k == n && px >= 30 * n ? ok + 1 : 0;
                if (ok < RUN)
                    continue;
                int from = cx - RUN + 1, far_ = abs(from + RUN / 2 - x) + abs(r - y);
                if (far_ < best)
                    best = far_, at = from, *l = q, *row = r;
            }
    return at;
}

static int ways_shown, ways_closed;   /* (CT_HD2D_WALLS: how many sides were put in) */
static void emit_shape_sides(build_ctx *c)
{
    ways_shown = getenv("CT_HD2D_WALLS") != NULL, ways_closed = 0;
    const ct_scene *s = c->s;
    int W = 2 * s->map_w, H = 2 * s->map_h;
    static const float V[3] = {0, -1, 0};
    /* The boxes under the tops. */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int l = 0; l < 2; l++) {
                const spot *p = &spots[l][y][x];
                int z = p->kind == 's' ? (p->z - 4) / 8 : y + p->h / 8, H1 = (p->h + 7) / 8 * 8;
                if (!is_top(p->kind) || p->kind == 'r' || p->kind == 'h' || p->loose)
                    continue;
                /* A post's front where the art shows the next post instead. */
                int g = have_levels ? (int)lv_lo[y][x] : 0;
                for (int h = g; p->kind == 'P' && h < g + 16; h += 8) {
                    int row = 0, fx = x, fl = post_face(s, x, y, h, &fx, &row), at = y + 2 - (h - g) / 8;
                    if (fl < 0 || top_h[z + 1][x] >= g + 16 ||
                        (at < H && (posts[0][at][x] || posts[1][at][x])))
                        continue;
                    static const float E[3] = {1, 0, 0};
                    float o[3] = {(float)(8 * x), (float)(h + 8), (float)(8 * z + 8)};
                    emit_tile(c, fl, fx, row, o, E, V, S3D_N_SOUTH, S3D_RAISED);
                }
                for (int d = -1; d <= 1; d += 2) {
                    int nh = x + d >= 0 && x + d < W ? top_h[z][x + d] : 0;
                    /* A wall's rim, to the dark between rooms: as dark as that
                       (it hides the back of the wall's other side). */
                    int dark = 0, dx = x, dy = y;
                    for (int k = 0; !nh && !l && !dark && k < 9 && x + d >= 0 && x + d < W; k++) {   /* (as the rows next to it) */
                        dy = k & 1 ? y + (k + 1) / 2 : y - k / 2, dx = x + d;
                        if (dy >= 0 && dy < H && is_mass(s, x, y) && is_mass(s, x, dy) && (!k || is_mass(s, dx, y)))
                            dark = dark_top(s, dx, dy);
                    }
                    int end = !top_h[z + 1][x] || !z || !top_h[z - 1][x];
                    /* (A rim alone would make a grille of it: see wall_run.) */
                    int from = g > nh ? g : nh / 8 * 8, run = -1, run_l = 0, run_row = 0;
                    if (p->kind == 'w' && from == g && !(g & 7) && H1 - g >= 32 && !dark) {
                        int px = 0, n = 0;
                        for (int h = g; h < H1; h += 8) {
                            int row = 0, fl = front_of(s, x, y, h, &row);
                            n += fl >= 0, px += fl >= 0 ? painted_px(s, fl, x, row) : 0;
                        }
                        if (n && px < 26 * n)
                            run = wall_run(s, x, y, (H1 - g) / 8, &run_l, &run_row);
                    }
                    int low_one = p->kind == 't' && H1 - g <= 32;   /* furniture, no pipe or wall */
                    for (int h = g > nh ? g : nh / 8 * 8; h < H1; h += 8) {
                        /* Its front at the corners (a table's legs), what is
                           next to them between. */
                        /* A whole tile near the edge, if it has one (cloth). */
                        int row = 0, fx = x, fl = -1, bare = 0;
                        if (p->kind == 'P')
                            fl = post_face(s, x, y, h, &fx, &row);
                        for (int k = 0; p->kind != 'P' && k < 4 && fl < 0; k++) {
                            fx = x - k * d;
                            fl = fx >= 0 && fx < W ? front_of(s, fx, y, h, &row) : -1;
                            /* (Not a wall's further south.) */
                            if (fl >= 0 && low_one && row + h / 8 > z + 2)
                                fl = -1;
                            if (!k && low_one && (fl < 0 || coverage(s, fl, fx, row) < 6))
                                bare = 1;   /* (the chair before a desk is not its side) */
                            if (fl >= 0 && coverage(s, fl, fx, row) < 52)
                                fl = -1;
                        }
                        if ((fl < 0 && p->kind == 'P') || (bare && !dark))
                            continue;
                        if (fl < 0) {
                            fx = !end && x - d >= 0 && x - d < W &&
                                 front_of(s, x - d, y, h, &row) >= 0 ? x - d : x;
                            fl = front_of(s, fx, y, h, &row);
                        }
                        if (run >= 0)
                            fl = run_l, fx = run + (d > 0 ? RUN - 1 - z % RUN : z % RUN), row = run_row - (h - g) / 8;
                        /* (Only a stray line there, past a table's leg: nothing.) */
                        if (!dark && (fl < 0 || (low_one && coverage(s, fl, fx, row) < 44)))
                            continue;
                        float o[3] = {(float)(8 * (x + (d > 0))), (float)(h + 8),
                                      (float)(8 * (z + (d > 0)))};
                        float u[3] = {0, 0, (float)-d};
                        if (dark) {
                            emit_tile(c, dark - 1, dx, dy, o, u, V, S3D_N_UP, S3D_OPAQUE);
                            continue;
                        }
                        emit_tile(c, fl, fx, row, o, u, V, d > 0 ? S3D_N_EAST : S3D_N_WEST,
                                  S3D_RAISED);
                    }
                    if (l == 0 && is_top(spots[1][y][x].kind))
                        break;   /* both layers show this top: once is enough */
                }
            }
    /* Fronts that stand further south than the wall beside them (a
       cupboard, a chimney): closed back to it. */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int l = 0; l < 2; l++) {
                const spot *p = &spots[l][y][x];
                if (p->kind != 'f' || p->loose || leaves[l][y][x])
                    continue;
                /* (What the front layer has is a wall where it fills its
                   tiles; a railing, an arch or a chain stays open.) */
                int tall = 1, solid;
                for (int k = y - 1; k >= 0 && k > y - 6 && spots[l][k][x].kind == 'f'; k--)
                    tall++;
                for (int k = y + 1; k < H && k < y + 6 && spots[l][k][x].kind == 'f'; k++)
                    tall++;
                solid = tall >= 4 && coverage(s, l, x, y) >= 62;
                if (l == 0 && (!solid || (spots[1][y][x].kind == 'f' && spots[1][y][x].z == p->z)))
                    continue;
                int up = y;
                while (up > 0 && spots[l][up][x].kind == 'f' && !spots[l][up][x].loose)
                    up--;
                /* (Under its top the sides are there already: the boxes.) */
                int deep = 0;
                while (up - deep >= 0 && (is_top(spots[l][up - deep][x].kind) || is_top(spots[!l][up - deep][x].kind)))
                    deep++;
                if (deep && (!solid || deep > 11))
                    continue;
                for (int d = -1; d <= 1; d += 2) {
                    if (x + d < 0 || x + d >= W)
                        continue;
                    int back = -1, far_ = solid ? 12 : 6;
                    for (int r = y + far_ < H ? y + far_ : H - 1; r >= 0 && r >= y - far_; r--)
                        for (int n = 0; n < 2; n++) {
                            const spot *q = &spots[n][r][x + d];
                            if (q->kind == 'f' && !q->loose && q->h == p->h && q->z <= p->z &&
                                q->z > back)
                                back = q->z;
                        }
                    if (back < 0 || p->z - back > (l && !deep && (!solid || tall < 8) ? 48 : tall < 8 ? 8 * tall - 8 : 64))   /* (deeper than it is high, one would see floor between) */
                        continue;
                    if (ways_shown && (l == 0 || deep || p->z - back > 48) && p->z - 8 * deep > back)
                        ways_closed++;
                    for (int z = back; z < p->z - 8 * deep; z += 8) {
                        float o[3] = {(float)(8 * (x + (d > 0))), (float)(p->h + 8),
                                      (float)(z + (d > 0 ? 8 : 0))};
                        float u[3] = {0, 0, (float)-d};
                        emit_tile(c, l, x, y, o, u, V, d > 0 ? S3D_N_EAST : S3D_N_WEST,
                                  S3D_RAISED);
                    }
                }
            }
}

/* A piece of the tile at (x, y) of layer l, from (px, py) in it, size d. */
static void emit_patch(build_ctx *c, int l, int x, int y, float c4[4][3], float px, float py,
                       float d)
{
    const ct_scene_layer *L = layer_of(c->s, l);
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    if (s3d_emit_corners(c->m, c4, pack(L, e, S3D_N_TERRAIN, S3D_RAISED), 0, 0))
        return;
    s3d_vertex *q = &c->m->v[c->m->nv - 4];
    for (int k = 0; k < 4; k++) {
        float u = px + (float)(k & 1) * d, v = py + (float)(k >> 1) * d;
        q[k].u = e & 0x4000 ? 8 - u : u;
        q[k].v = e & 0x8000 ? 8 - v : v;
    }
}

/* A trunk and the snow it stands in, one picture: the snow on the ground, and
   the brown of it upright, some px thick. */
static void emit_rooted(build_ctx *c, int l, int x, int y, const spot *p)
{
    static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1};
    const ct_scene *s = c->s;
    const ct_scene_layer *L = layer_of(s, l);
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    uint32_t a = tile_addr(L, e);
    float o[3] = {8.0f * (float)x, 0, 8.0f * (float)y};
    emit_tile(c, l, x, y, o, X, Z, S3D_N_UP, 0);
    for (int v = 0; v < 8; v++) {
        int from = -1;
        uint32_t r = (uint32_t)(e & 0x8000 ? 7 - v : v);
        unsigned lo = s->vram[(a + r) & S3D_ADDR_MASK], hi = s->vram[(a + 8 + r) & S3D_ADDR_MASK];
        for (int u = 0; u <= 8; u++) {
            int bark = 0;
            if (u < 8) {
                int b = e & 0x4000 ? u : 7 - u, i = (lo >> b & 1) | (lo >> (b + 8) & 1) << 1 | (hi >> b & 1) << 2 | (hi >> (b + 8) & 1) << 3;
                uint16_t k = s->cgram[(e >> 10 & 7) * 16 + i];
                bark = i && ((k & 31) >= (k >> 10 & 31) + 3 || (k & 31) < 9);
            }
            if (bark && from < 0)
                from = u;
            if (bark || from < 0)
                continue;
            for (int d = 0; d < 5; d++) {
                float c4[4][3];
                for (int q = 0; q < 4; q++) {
                    c4[q][0] = o[0] + (float)(q & 1 ? u : from);
                    c4[q][1] = (float)(p->h + 8 - v - (q >> 1));
                    c4[q][2] = (float)p->z - (float)d;
                }
                if (!s3d_emit_corners(c->m, c4, pack(L, e, S3D_N_SOUTH, S3D_RAISED | (l ? S3D_BACK : 0)), 0, 0)) {
                    s3d_vertex *w = &c->m->v[c->m->nv - 4];
                    for (int q = 0; q < 4; q++) {
                        float uu = (float)(q & 1 ? u : from), vv = (float)(v + (q >> 1));
                        w[q].u = e & 0x4000 ? 8 - uu : uu;
                        w[q].v = e & 0x8000 ? 8 - vv : vv;
                    }
                }
            }
            from = -1;
        }
    }
}

/* A ball, or a bowl as round, as large as the cell it is drawn in: each px of
   its picture is where the original's line of sight meets it. */
static void emit_ball(build_ctx *c, int l, int x, int y)
{
    enum { N = 16 };
    const float r = 7.4f, lift = 5.5f, X = 8.0f * (float)x + 8, Y = 8.0f * (float)y + 8, g = ground_at(c->s, X, Y + 4);
    static float at[N + 1][N + 1][3], n[N + 1][N + 1][2];
    for (int j = 0; j <= N; j++)
        for (int i = 0; i <= N; i++) {
            float u = ((float)i - 8) / 8 * r, t = ((float)j - 8) / 8 * r * 1.414f, in = r * r - u * u;
            float q = sqrtf(fmaxf(2 * in - t * t, 0)), h = 0.5f * (q - t), z = 0.5f * (q + t);
            at[j][i][0] = X + u, at[j][i][1] = g + fmaxf(lift + h, 0.1f), at[j][i][2] = Y + lift + g + z;
            n[j][i][0] = u / r, n[j][i][1] = z / r;
        }
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            float p[4][3];
            for (int k = 0; k < 4; k++)
                memcpy(p[k], at[j + (k >> 1)][i + (k & 1)], sizeof p[k]);
            int was = c->m->nv;
            emit_patch(c, l, x + (i >> 3), y + (j >> 3), p, (float)(i & 7), (float)(j & 7), 1);
            for (int k = 0; was < c->m->nv && k < 4; k++) {
                c->m->v[was + k].side = n[j + (k >> 1)][i + (k & 1)][0];
                c->m->v[was + k].up = n[j + (k >> 1)][i + (k & 1)][1] + 4;
            }
        }
}

#include "scene3d_turned.h"
#include "scene3d_relief.h"

/* ---- trees ----
   Foliage is one rounded surface over the ground it covers: a height per 4
   px, made of a dome per tree, each of its own height, falling off at the
   edges. The picture is laid on it along the original's line of sight. */
#define TG 4
#define TN (T * 8 / TG)
static float tree_h[TN + 40][TN + 1], tree_c[TN + 40][TN + 1];
static int have_trees;
static int wood_top;   /* trees stand behind the map's top edge (emit_border) */

static float tree_rand(int x, int z, int k)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)z * 668265263u + (uint32_t)k * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
}

/* 0.6 to 1.35: how high the trees stand at (x, z), of their usual height. */
enum { DOMES = (TN + 40) * TG / 30 + 4 };   /* (from -1 on) */
static float dome_[DOMES][DOMES][3];
static int domes_known;
static float tree_dome(float x, float z)
{
    const float S = 30;
    for (int k = 0; k < DOMES * DOMES * 3 && !domes_known; k++)
        dome_[k / 3 / DOMES][k / 3 % DOMES][k % 3] = tree_rand(k / 3 % DOMES - 1, k / 3 / DOMES - 1, k % 3);
    domes_known = 1;
    int cx = (int)floorf(x / S), cz = (int)floorf(z / S);
    float best = 0.6f;
    for (int j = cz - 1; j <= cz + 1; j++)
        for (int i = cx - 1; i <= cx + 1; i++) {
            const float *r = dome_[j + 1][i + 1];
            float dx = x - S * ((float)i + 0.25f + 0.5f * r[0]);
            float dz = z - S * ((float)j + 0.25f + 0.5f * r[1]);
            float d2 = (dx * dx + dz * dz) / (S * S), top = 0.85f + 0.5f * r[2];
            float h = d2 < 1 ? 0.45f + (top - 0.45f) * sqrtf(1 - d2) : 0;
            best = h > best ? h : best;
        }
    return best;
}

static float tree_at(float g[][TN + 1], float x, float z)
{
    float fx = x / TG, fz = z / TG;
    fx = fx < 0 ? 0 : fx > TN - 1 ? TN - 1 : fx;
    fz = fz < 0 ? 0 : fz > TN + 38 ? TN + 38 : fz;
    int i = (int)fx, j = (int)fz;
    fx -= (float)i;
    fz -= (float)j;
    return (g[j][i] * (1 - fx) + g[j][i + 1] * fx) * (1 - fz) +
           (g[j + 1][i] * (1 - fx) + g[j + 1][i + 1] * fx) * fz;
}

static void grow_trees(const ct_scene *s)
{
    /* The box each tile was given: how much ground, how high, over what. */
    static struct { float n, lo, hi; } box[T + 40][T];
    int W = 2 * s->map_w, H = 2 * s->map_h;
    have_trees = 0;
    memset(box, 0, sizeof box);
    for (int l = 0; l < 2; l++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const spot *p = &spots[l][y][x];
                if (leaves[l][y][x] != 1 || !p->kind)
                    continue;
                int up = p->kind == 'f', z = up ? p->z / 8 - 1 : y + p->h / 8;
                float hi = (float)(p->h + 8 * up), lo = up ? (float)p->h : hi;
                have_trees = 1;
                if (z < 0)
                    continue;
                if (!box[z][x].n || lo < box[z][x].lo)
                    box[z][x].lo = lo;
                if (hi > box[z][x].hi)
                    box[z][x].hi = hi;
                box[z][x].n = 1;
            }
    if (!have_trees)
        return;
    /* (a top's own lower edge: its column's front's) */
    for (int x = 0; x < W; x++)
        for (int z = H + 38; z >= 0; z--)
            if (box[z][x].n && box[z][x].lo >= box[z][x].hi)
                box[z][x].lo = box[z + 1][x].n ? box[z + 1][x].lo : 0;
    float weigh[2][2][5][5];   /* of the boxes about a point, by where in its own it is */
    for (int k = 0; k < 100; k++) {
        float dx = fabsf((float)(k % 5 - 2) * 8 + 4 - (float)(k / 25 % 2 * TG)) / 4, dz = fabsf((float)(k / 5 % 5 - 2) * 8 + 4 - (float)(k / 50 * TG)) / 4;
        weigh[k / 50][k / 25 % 2][k / 5 % 5][k % 5] = dx < 4 && dz < 4 ? expf(-0.18f * (dx * dx + dz * dz)) : 0;
    }
    for (int j = 0; j < H * 8 / TG + 39; j++)
        for (int i = 0; i <= W * 8 / TG; i++) {
            float x = (float)(i * TG), z = (float)(j * TG);
            int cx = i * TG / 8, cz = j * TG / 8;
            float n = 0, all = 0, lo = 0, hi = 0;
            for (int b = -2; b <= 2; b++)
                for (int a = -2; a <= 2; a++) {
                    float w = weigh[j & 1][i & 1][b + 2][a + 2];
                    /* the map's edge cuts a wood, it doesn't end it */
                    int bx = cx + a < 0 ? 0 : cx + a >= W ? W - 1 : cx + a;
                    int bz = cz + b < 0 ? 0 : cz + b >= T + 39 ? T + 39 : cz + b;
                    all += w;
                    if (box[bz][bx].n) {
                        n += w;
                        lo += w * box[bz][bx].lo;
                        hi += w * box[bz][bx].hi;
                    }
                }
            float cov = all > 0 ? n / all : 0, h = 0;
            if (n > 0) {
                float e = (cov - 0.3f) / 0.6f;
                e = e < 0 ? 0 : e > 1 ? 1 : e;
                e = sqrtf(1 - (1 - e) * (1 - e));   /* a round shoulder */
                lo /= n;
                hi /= n;
                h = lo + (hi - lo) * e * tree_dome(x, z) +
                    e * 1.2f * (sinf(x * 0.8f) * sinf(z * 0.7f));   /* clumps of leaves */
            }
            tree_h[j][i] = h;
            tree_c[j][i] = cov;
        }
}

/* Where the line of sight through picture point (x, y) meets the trees. */
static void tree_point(float x, float y, float o[3])
{
    float bz = y, best = -1e9f, z = y;
    int hit = 0;
    for (float h = 66; h >= 0 && !hit; h -= 2) {
        z = y + h;
        if (tree_at(tree_c, x, z) < 0.25f)
            continue;
        float d = tree_at(tree_h, x, z) - h;
        if (d > best) {
            best = d;
            bz = z;
        }
        hit = d >= 0;
    }
    if (hit) {
        float a = z, b = z + 2;
        for (int k = 0; k < 4; k++) {
            float m = 0.5f * (a + b);
            if (tree_at(tree_h, x, m) >= m - y)
                a = m;
            else
                b = m;
        }
        bz = a;
    }
    o[0] = x;
    o[1] = bz - y;
    o[2] = bz;
}

/* How far south leaves may come: what the picture has in front of them, a
   stall's roof say, stays in front. */
static int16_t leaf_z[T][T];
static void limit_leaves(int W, int H)
{
    for (int x = 0; x < W; x++)
        for (int y = H - 1, z = 32000; y >= 0; y--) {
            int leaf = leaves[0][y][x] || leaves[1][y][x], thing = 0;
            for (int l = 0; l < 2; l++) {
                const spot *p = &spots[l][y][x];
                if (!p->kind || p->kind == '_' || p->loose || leaves[l][y][x] || p->kind == 'R' || p->kind == 'I')
                    continue;
                int back = p->kind == 'f' ? p->z : is_top(p->kind) && p->kind != 's' && p->kind != 'r' ? 8 * y + p->h : p->z - 8;
                z = !thing || back < z ? back : z;
                thing = 1;
            }
            if (!thing && !leaf)
                z = 32000;
            leaf_z[y][x] = (int16_t)(leaf ? z : 32000);
        }
}

static void hold_leaves(int W, int H, float X, float Y, float q[3])
{
    int lim = 32000;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 3; i++) {
            int x = ((int)X + 8 * i - 8) >> 3, y = ((int)Y - j) >> 3;
            if (x >= 0 && y >= 0 && x < W && y < H && leaf_z[y][x] < lim)
                lim = leaf_z[y][x];
        }
    float z = (float)lim - 1.5f;
    if (q[2] > z) {   /* back along the line of sight */
        z = z < Y ? Y : z;
        q[2] = z;
        q[1] = z - Y;
    }
}

#include "scene3d_leaves.h"

/* Is the trunk here in sight, no leaves before it? */
static int bare(const ct_scene *s, int l, int x, int y)
{
    return barky[l][y][x] && !(l && leaves[0][y][x] && coverage(s, 0, x, y) == 64);
}

/* The row whose wall a trunk drawn at the height of the crown belongs to, or -1:
   it goes on up from its foot as far as no leaves are before it. (One taller than
   that has its crown far behind it: it stays part of the crown's round.) */
static int trunk_row(const ct_scene *s, int l, int x, int y)
{
    if (x < 0 || x >= 2 * s->map_w || !bare(s, l, x, y))
        return -1;
    int top = y, v = y;
    while (v < T - 1 && barky[l][v][x] && leaves[l][v][x] != 2)
        v++;
    while (top > 0 && bare(s, l, x, top - 1))
        top--;
    return leaves[l][v][x] == 2 && spots[l][v][x].z - 8 * top <= 72 ? v : -1;
}

/* A point of the trunks' wavy dark wall, back under the leaves: one wall with
   its neighbor's. */
static void trunk_point(const ct_scene *s, int l, int x, int y, int wall, float X, float Y, float q[3])
{
    float z = (float)spots[l][wall][x].z;
    int side = X <= 8.0f * (float)x ? x - 1 : X >= 8.0f * (float)x + 8 ? x + 1 : -1;
    int w = trunk_row(s, l, side, y);
    if (w >= 0 && abs(spots[l][w][side].z - spots[l][wall][x].z) <= 16)
        z = 0.5f * (z + (float)spots[l][w][side].z);
    q[0] = X;
    q[1] = z > Y ? z - Y : 0;
    float back = q[1] < 16 ? q[1] / 16 : 1;   /* (at its foot it meets its roots) */
    q[2] = z - back * (5 - 3 * fabsf(sinf(X * 0.2f)));
}

static int map_color(const ct_scene *s, const ct_scene_layer *L, int x, int y);
static int grass_blue;   /* a wood by night, without any green */
/* Where a row of trunks ends, the picture goes on beside the last one's bark
   with the grass behind it: that is no wall. Whether pixel (X, Y) of the map,
   on tile (x, y) of the wall, is such, outside of all the bark there. */
static int is_bark(const ct_scene *s, const ct_scene_layer *L, int X, int Y)
{
    int k = X < 0 || X >= 16 * s->map_w ? -1 : map_color(s, L, X, Y);
    return k >= 0 && 10 * (k & 31) >= 9 * (k >> 5 & 31) && 2 * (k >> 10 & 31) >= (k & 31) && (k & 31) >= 6 && (k & 31) + (k >> 5 & 31) + (k >> 10 & 31) >= 18;
}
static int wall_at(const ct_scene *s, int l, int x, int y)
{
    return x < 0 || x >= 2 * s->map_w || barky[l][y][x] || leaves[l][y][x];
}
static int past_bark(const ct_scene *s, int l, int x, int y, int X, int Y)
{
    const ct_scene_layer *L = layer_of(s, l);
    if (!L || grass_blue || is_bark(s, L, X, Y))
        return 0;
    for (int e = -1; e <= 1; e += 2) {
        int end = x, far_ = 14 + (int)(6 * tree_rand(Y / 2, x, 41));
        while (abs(end - x) < 2 && wall_at(s, l, end + e, y))
            end += e;
        int next = is_bark(s, L, X - e, Y);   /* (the line round the bark is its own) */
        for (int i = 1; i <= 7 && !next; i++)   /* (nor between two of them: the dark there is the wood's) */
            for (int v = y > 8 ? y - 8 : 0; v <= y + 1 && v < 2 * s->map_h && !next; v++)   /* (one may end higher up than the other) */
                next = end + e * i >= 0 && end + e * i < 2 * s->map_w && barky[l][v][end + e * i];
        if (next)
            continue;
        int edge = e > 0 ? 8 * end + 8 : 8 * end - 1, out = abs(edge - X) <= far_;
        for (int i = X; out && i != edge; i += e)
            out = !is_bark(s, L, i, Y);
        if (out)
            return 1;
    }
    return 0;
}

static void emit_trees(build_ctx *c)
{
    n_sprigs = 0;
    const float d = 4;
    static float at[TN + 1][TN + 1][3];   /* a corner of theirs, and whether it is known */
    static uint8_t known[TN + 1][TN + 1];
    memset(known, 0, sizeof known);
    if (have_trees)
        limit_leaves(2 * c->s->map_w, 2 * c->s->map_h);
    for (int l = 1; have_trees && l >= 0; l--)
        for (int y = 0; y < 2 * c->s->map_h; y++)
            for (int x = 0; x < 2 * c->s->map_w; x++) {
                if (!leaves[l][y][x] || !spots[l][y][x].kind)
                    continue;
                int wall = leaves[l][y][x] == 2 ? y : trunk_row(c->s, l, x, y), cut = 0;
                for (int k = 0; barky[l][y][x] && k < 64 && !cut; k++)
                    cut = past_bark(c->s, l, x, y, 8 * x + (k & 7), 8 * y + (k >> 3));
                for (int k = 0; k < 4; k++) {
                    float px = (float)(k & 1) * d, py = (float)(k >> 1) * d, q[4][3];
                    for (int j = 0; j < 4; j++) {
                        float X = 8.0f * (float)x + px + (float)(j & 1) * d;
                        float Y = 8.0f * (float)y + py + (float)(j >> 1) * d;
                        if (wall < 0) {
                            int i = 2 * x + (k & 1) + (j & 1), v = 2 * y + (k >> 1) + (j >> 1);
                            if (!known[v][i]) {
                                known[v][i] = 1;
                                tree_point(X, Y, at[v][i]);
                                hold_leaves(2 * c->s->map_w, 2 * c->s->map_h, X, Y, at[v][i]);
                            }
                            memcpy(q[j], at[v][i], sizeof q[j]);
                            q[j][1] += l ? 0.0f : 0.15f;
                            if (have_terrain) {   /* on the ground it stands on */
                                float up = ground_at(c->s, X, q[j][2]);
                                q[j][1] += up;
                                q[j][2] += up;
                            }
                        } else {
                            trunk_point(c->s, l, x, y, wall, X, Y, q[j]);
                        }
                    }
                    for (int i = 0; cut && i < 16; i++) {   /* what is left of it, px by px */
                        float one[4][3];
                        int u = (int)px + (i & 3), v = (int)py + (i >> 2);
                        if (past_bark(c->s, l, x, y, 8 * x + u, 8 * y + v))
                            continue;
                        for (int j = 0; j < 4; j++) {
                            float a = (float)((i & 3) + (j & 1)) / 4, b = (float)((i >> 2) + (j >> 1)) / 4;
                            for (int n = 0; n < 3; n++)
                                one[j][n] = (q[0][n] * (1 - a) + q[1][n] * a) * (1 - b) + (q[2][n] * (1 - a) + q[3][n] * a) * b;
                        }
                        emit_patch(c, l, x, y, one, (float)u, (float)v, 1);
                    }
                    if (!cut)
                        emit_patch(c, l, x, y, q, px, py, d);
                    if (leaves[l][y][x] == 1 && !barky[l][y][x] && coverage(c->s, l, x, y) >= 24 && (tree_rand(4 * x + k, y, 31 + l) < 0.80f || q[2][1] < q[0][1] - 9 || fabsf(q[1][1] - q[0][1]) > 7))
                        sprigs(c, l, x, y, q, px, py, d, 3.9f, 0);
                }
            }
}

/* ---- models ----
   Things whose art shows a known body: each of its pixels is put where the
   sight line of the original's oblique view (screen row = z - height) meets
   that body. */

/* The fair's tent, px from its picture's top left corner (64 x 88): an oval
   dome over a round floor, two curtains, and the dark back wall. */
enum { TENT_W = 8, TENT_H = 11, MAX_TENTS = 16 };
static struct { int x, y; } tents[MAX_TENTS];   /* 8 px units */
static int n_tents;

/* A little taller than drawn, for people as tall as the view makes them. */
#define TENT_TALL 1.12f

static float tent_z(float x, float y, int curtain)
{
    const float zc = 72, D = 17, y0 = 38, H = 23.5f;
    float n = (x - 32) / (curtain ? 31.0f : 28.0f), k = 1 - n * n * n * n, z;
    k = k > 0 ? sqrtf(k) : 0;
    if (curtain)
        z = zc + D * sqrtf(k);
    else {
        float a = 1 / (H * H) + 1 / (D * D), t = y0 - y, b = t / (H * H);
        float q = b * b - a * (t * t / (H * H) - k);
        z = zc + (-b + (q > 0 ? sqrtf(q) : 0)) / a;
    }
    return z > y ? z : y;   /* never under the ground */
}

/* The foot of the wall inside, behind the curtains to their edge. */
static float tent_back(float x)
{
    float n = fabsf(x - 32) / 16;
    return n < 1 ? 66 + 6 * n * n * n * n : 72 + 16 * (n - 1);
}

static void find_tents(const ct_scene *s)
{
    n_tents = 0;
    int W = 2 * s->map_w, H = 2 * s->map_h;
#define CLOTH(x, y) (spots[0][y][x].kind == 'R' || spots[1][y][x].kind == 'R')
    for (int y = 0; y + TENT_H <= H; y++)
        for (int x = 0; x + TENT_W <= W && n_tents < MAX_TENTS; x++) {
            /* both curtains, their full height, and the dome above */
            int ok = CLOTH(x + 3, y + 2) && CLOTH(x + 4, y + 2) && !CLOTH(x + 3, y + 8);
            for (int r = 6; ok && r < TENT_H - 1; r++)
                ok = CLOTH(x + 1, y + r) && CLOTH(x + 6, y + r);
            if (ok && CLOTH(x, y + 9) && CLOTH(x + 7, y + 9) && CLOTH(x + 1, y + 10)) {
                tents[n_tents].x = x;
                tents[n_tents++].y = y;
            }
        }
#undef CLOTH
}

static void emit_tents(build_ctx *c)
{
    const float d = 2;
    for (int i = 0; i < n_tents; i++) {
        int tx = tents[i].x, ty = tents[i].y, dl = -1, dx = 0, dy = 0;
        float X = 8.0f * (float)tx, Z = 8.0f * (float)ty;
        for (int l = 1; l >= 0; l--)
            for (int r = 0; r < TENT_H; r++)
                for (int k = 0; k < TENT_W; k++) {
                    char kind = spots[l][ty + r][tx + k].kind;
                    if (kind == 'I' && r == 6 && k == 3)
                        dl = l, dx = tx + k, dy = ty + r;
                    if (kind != 'R')
                        continue;
                    int curtain = r >= 6 && (k < 2 || k > 5);
                    for (float py = 0; py < 8; py += d)
                        for (float px = 0; px < 8; px += d) {
                            float q[4][3];
                            for (int j = 0; j < 4; j++) {
                                float x = 8.0f * (float)k + px + (float)(j & 1) * d;
                                float y = 8.0f * (float)r + py + (float)(j >> 1) * d;
                                float z = tent_z(x, y, curtain);
                                q[j][0] = X + x;
                                q[j][1] = (z - y) * TENT_TALL;
                                q[j][2] = Z + z + (l ? 0.0f : 0.3f);   /* the sign on it */
                            }
                            emit_patch(c, l, tx + k, ty + r, q, px, py, d);
                        }
                }
        /* The wall inside: the art's own dark, up to under the dome. */
        for (float x = 8; dl >= 0 && x < 56; x += 4)
            for (float h = 0; h < (x < 16 || x >= 48 ? 32 : 40); h += 8) {
                float q[4][3];
                for (int j = 0; j < 4; j++) {
                    float bx = x + (float)(j & 1) * 4;
                    q[j][0] = X + bx;
                    q[j][1] = h + (j < 2 ? 8.0f : 0.0f);
                    q[j][2] = Z + tent_back(bx);
                }
                emit_patch(c, dl, dx, dy, q, 0, 0, 4);
            }
    }
}

/* The tent on whose floor map pixel (x, y) is; -1: none. */
static int tent_at(int x, int y)
{
    for (int i = 0; i < n_tents; i++)
        if (x >= 8 * tents[i].x + 12 && x < 8 * tents[i].x + 52 && y >= 8 * tents[i].y + 60 &&
            y <= 8 * tents[i].y + 88)
            return i;
    return -1;
}

/* Whether the front at (x, y) ends with the ground seen over it: nothing
   behind it, nothing on it (a low wall, a railing). */
static int free_front(const ct_scene *s, int x, int y)
{
    (void)s;
    for (; y >= 0; y--) {
        const spot *a = &spots[0][y][x], *b = &spots[1][y][x];
        if ((a->kind == 'f' && !a->loose) || (b->kind == 'f' && !b->loose))
            continue;
        return (!a->kind || a->kind == '_' || a->loose) && (b->kind == '_' && !b->loose);
    }
    return 0;
}

/* Mean color (0-1) of the tile layer l has at (x, y), and how much of it is
   blue; returns the pixels it has. */
static struct { float rgb[3], blue; uint8_t n; } means[2][0x2000];   /* as covers; n: 1 + how many px */
static int tile_mean(const ct_scene *s, int l, int x, int y, float *rgb, float *blue)
{
    const ct_scene_layer *L = layer_of(s, l);
    int n = 0, b = 0, sum[3] = {0};
    *blue = 0;
    if (!L || L->bpp != 4)
        return 0;
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    typeof(means[0][0]) *was = &means[l][e & 0x1FFF];
    if (covers_on && was->n) {
        memcpy(rgb, was->rgb, sizeof was->rgb);
        *blue = was->blue;
        return was->n - 1;
    }
    for (int k = 0; k < 64; k++) {
        uint32_t a = tile_addr(L, e) + (uint32_t)(k >> 3);
        unsigned w0 = s->vram[a & S3D_ADDR_MASK] >> (k & 7), w1 = s->vram[(a + 8) & S3D_ADDR_MASK] >> (k & 7);
        unsigned c = (w0 & 1) | (w0 >> 8 & 1) << 1 | (w1 & 1) << 2 | (w1 >> 8 & 1) << 3;
        if (!c)
            continue;
        uint16_t p = s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF];
        int r = p & 31, g = p >> 5 & 31, u = p >> 10 & 31;
        sum[0] += r;
        sum[1] += g;
        sum[2] += u;
        b += u > r + 2 && u >= g;
        n++;
    }
    for (int k = 0; k < 3; k++)
        rgb[k] = n ? (float)sum[k] / (31.0f * (float)n) : 0;
    *blue = n ? (float)b / (float)n : 0;
    if (covers_on) {
        memcpy(was->rgb, rgb, sizeof was->rgb);
        was->blue = *blue;
        was->n = (uint8_t)(n + 1);
    }
    return n;
}

/* The last built map's quads by where they are across it, 8 px each, for
   s3d_find_point: a big one is in all it reaches into, in their order. */
#define FIND_COLS 130
static const s3d_mesh *found_in, *find_new;   /* (made when first asked for) */
static int *find_q, find_cap, find_at[FIND_COLS + 1];
static int find_col(float x) { return x < 0 ? 0 : x >= 8 * (FIND_COLS - 2) ? FIND_COLS - 1 : 1 + (int)(x / 8); }

static void find_index(const s3d_mesh *m)
{
    int n[FIND_COLS] = {0}, all = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int q = 0; q < m->nv; q += 4) {
            const s3d_vertex *v = &m->v[q];
            float lo = fminf(fminf(v[0].x, v[1].x), fminf(v[2].x, v[3].x)), hi = fmaxf(fmaxf(v[0].x, v[1].x), fmaxf(v[2].x, v[3].x));
            for (int k = find_col(lo), end = find_col(hi); k <= end; k++)
                if (pass)
                    find_q[n[k]++] = q;
                else
                    n[k]++, all++;
        }
        if (pass)
            break;
        if (all > find_cap) {
            int *to = realloc(find_q, sizeof *to * (size_t)all);
            if (!to)
                return;
            find_q = to, find_cap = all;
        }
        find_at[0] = 0;
        for (int k = 0; k < FIND_COLS; k++) {
            find_at[k + 1] = find_at[k] + n[k];
            n[k] = find_at[k];
        }
    }
    found_in = m;
}

void s3d_find_forget(void) { found_in = find_new = NULL; }

int s3d_find_point(const s3d_mesh *m, float x, float y, float *pos)
{
    if (m == find_new) {
        find_new = NULL;
        find_index(m);
    }
    int found = 0, by = m == found_in, col = find_col(x);
    for (int i = by ? find_at[col] : 0, end = by ? find_at[col + 1] : m->nv / 4; i < end; i++) {
        const s3d_vertex *c[4];
        int west = 0, east = 0;
        for (int k = 0; k < 4; k++) {
            c[k] = &m->v[(by ? find_q[i] : 4 * i) + k];
            west += c[k]->x < x;
            east += c[k]->x > x;
        }
        if (west == 4 || east == 4)   /* (nearly all of them) */
            continue;
        float lo[3] = {c[0]->x, c[0]->y, c[0]->z}, hi[3] = {lo[0], lo[1], lo[2]}, r0 = lo[2] - lo[1], r1 = r0;
#define WIDEN(a, b, v) ((a) = (v) < (a) ? (v) : (a), (b) = (v) > (b) ? (v) : (b))
        for (int k = 1; k < 4; k++) {
            float r = c[k]->z - c[k]->y;
            WIDEN(lo[0], hi[0], c[k]->x);
            WIDEN(lo[1], hi[1], c[k]->y);
            WIDEN(lo[2], hi[2], c[k]->z);
            WIDEN(r0, r1, r);
        }
#undef WIDEN
        if (x < lo[0] || x > hi[0] || y < r0 || y > r1 || r1 - r0 < 0.5f)
            continue;
        float t = (y - r0) / (r1 - r0);   /* down the picture: south, and lower */
        float P[3] = {x, hi[1] + (lo[1] - hi[1]) * t, lo[2] + (hi[2] - lo[2]) * t};
        if (!found || P[2] + P[1] > pos[2] + pos[1]) {
            memcpy(pos, P, sizeof P);
            found = 1;
        }
    }
    return found;
}

/* The color of pixel (x, y) of layer l, 0-1; 0 where it has none. */
static int map_color(const ct_scene *s, const ct_scene_layer *L, int x, int y)   /* BGR555, -1: none */
{
    if (!L || x < 0 || y < 0 || x >= 16 * s->map_w || y >= 16 * s->map_h)
        return -1;
    uint16_t e = L->tiles[(y >> 3) * CT_SCENE_STRIDE + (x >> 3)];
    int cx = x & 7, cy = y & 7;
    cx = e & 0x4000 ? 7 - cx : cx;
    cy = e & 0x8000 ? 7 - cy : cy;
    uint32_t a = (uint32_t)(L->chr_base + (e & 0x3FF) * 16 + cy);
    unsigned w0 = s->vram[a & S3D_ADDR_MASK] >> (7 - cx), w1 = s->vram[(a + 8) & S3D_ADDR_MASK] >> (7 - cx);
    unsigned c = (w0 & 1) | (w0 >> 8 & 1) << 1 | (w1 & 1) << 2 | (w1 >> 8 & 1) << 3;
    return c ? s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF] & 0x7FFF : -1;
}
static int map_pixel(const ct_scene *s, const ct_scene_layer *L, int x, int y, float *rgb)
{
    int p = map_color(s, L, x, y);
    for (int k = 0; p >= 0 && k < 3; k++)
        rgb[k] = (float)(p >> (5 * k) & 31) / 31.0f;
    return p >= 0;
}

static uint8_t lit[CT_SCENE_STRIDE][CT_SCENE_STRIDE];   /* 1: painted, 2: and part of this place */
int s3d_content(const ct_scene *s, int box[4], int side[2])
{
    enum { N = CT_SCENE_STRIDE };
    static int todo[N * N];
    int W = 2 * s->map_w, H = 2 * s->map_h, x0 = 0, y0 = 0, x1 = W, y1 = H, n = 0;
    uint16_t vc = 0;
    if (!s->vram || !s->cgram)
        return 0;
    if (!s3d_void_color(s, &vc))
        vc = 0;
    if (s->area[2] > 0) {
        x0 = s->area[0] / 8, y0 = s->area[1] / 8;
        x1 = s->area[2] / 8 < W ? s->area[2] / 8 : W, y1 = s->area[3] / 8 < H ? s->area[3] / 8 : H;
    }
    memset(lit, 0, sizeof lit);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            int m = 0;
            for (int k = 0; k < 5; k++)
                for (int l = 0; l < 2; l++) {
                    static const int8_t at[5][2] = {{1, 1}, {6, 2}, {3, 4}, {1, 6}, {6, 6}};
                    const ct_scene_layer *L = layer_of(s, l);
                    float q[3], off = 0;
                    if (!L || L->bpp != 4 || !map_pixel(s, L, 8 * x + at[k][0], 8 * y + at[k][1], q))
                        continue;
                    for (int c = 0; c < 3; c++)
                        off += fabsf(q[c] - (float)(vc >> (5 * c) & 31) / 31.0f);
                    m += off > 0.07f && q[0] + q[1] + q[2] > 0.2f;
                    break;
                }
            m += 5 * (s3d_is_water(8 * x + 4, 8 * y + 4) != 0);   /* (a sea at night is there, however dark) */
            lit[y][x] = m > 1;
            if (m > 1 && 8 * x + 8 > s->camera_x && 8 * x < s->camera_x + 256 && 8 * y + 8 > s->camera_y && 8 * y < s->camera_y + 224) {
                lit[y][x] = 2;
                todo[n++] = y * N + x;
            }
        }
    for (int i = 0; i < n; i++)   /* (across a dark line two tiles wide too) */
        for (int dy = -3; dy < 4; dy++)
            for (int dx = -3; dx < 4; dx++) {
                int x = todo[i] % N + dx, y = todo[i] / N + dy;
                if (x >= x0 && y >= y0 && x < x1 && y < y1 && lit[y][x] == 1) {
                    lit[y][x] = 2;
                    todo[n++] = y * N + x;
                }
            }
    int a = W, b = H, c = -1, d = -1;
    for (int i = 0; i < n; i++) {
        int x = todo[i] % N, y = todo[i] / N;
        a = x < a ? x : a, c = x > c ? x : c;
        b = y < b ? y : b, d = y > d ? y : d;
    }
    if (c < a || d < b)
        return 0;
    box[0] = 8 * a, box[1] = 8 * b, box[2] = 8 * c + 8, box[3] = 8 * d + 8;
    for (int k = 0; k < 2; k++) {
        side[k] = -1;
        int x = k ? c : a, m = 0, sea = 0;
        if (x != (k ? x1 - 1 : x0))
            continue;
        int from = b;   /* (over a shore is only what hangs behind it) */
        while (s->shore && from < b + (d - b) / 2 && lit[from][x] != 2)
            from++;
        for (int y = from; y <= d; y++) {
            m += lit[y][x] == 2;
            sea += s3d_is_water(8 * x + 4, 8 * y + 4) != 0;
        }
        /* (a sea goes on, whatever dark there is in the sky over it) */
        if (m * 100 >= (5 * sea > 2 * (d - b) ? 70 : s->shore ? 80 : 90) * (d - from + 1))
            side[k] = k ? 8 * x + 8 : 8 * x;
    }
    return 1;
}

static void mean_color(const ct_scene *s, int tx, int ty, float out[3])
{
    out[0] = out[1] = out[2] = 0;
    for (int k = 0; k < 8; k++)
        for (int l = 0; l < 2; l++) {
            const ct_scene_layer *L = layer_of(s, l);
            float q[3];
            if (!L || L->bpp != 4 || !map_pixel(s, L, 8 * tx + (k * 3 & 7), 8 * ty + k, q))
                continue;
            for (int c = 0; c < 3; c++)
                out[c] += q[c] / 8;
            break;
        }
}
int s3d_again(const ct_scene *s, const int box[4], const int side[2], int low)
{
    enum { LEAST = 12, MOST = 40 };
    int H = 2 * s->map_h, y0 = s->area[2] > 0 ? s->area[1] / 8 : 0, y1 = s->area[2] > 0 && s->area[3] / 8 < H ? s->area[3] / 8 : H;
    int a = box[0] / 8, c = box[2] / 8, b = box[1] / 8, d = box[3] / 8, n = c - a, best = 0;
    int edge = low ? d - 1 : b, to = low ? -1 : 1;   /* the row at the edge; into the place */
    if (s->mode != CT_SCENE_FIELD || s->vista || s->front || (s->back_tiles && !(s->shore && low)) || n < 24 || (side[0] < 0 && side[1] < 0))
        return 0;
    /* (the console shows two rows less than the map it looks at) */
    if (low ? (d < y1 - 4 && !s->shore) || have_terrain : b != y0 || (wood_top && !have_terrain) || s->ends_here)
        return 0;
    static float first[CT_SCENE_STRIDE][4];
    int there = 0;
    for (int x = a; x < c; x++) {
        there += lit[edge][x] == 2;
        mean_color(s, x, edge, first[x]);
        first[x][3] = ground_at(s, 8.0f * (float)x + 4, 8.0f * (float)edge + 4);
    }
    if (there * 100 < 88 * n)
        return 0;
    /* (how unlike the edge each row is: what stands out is there once) */
    static float odd[CT_SCENE_STRIDE];
    for (int k = 0; k < MOST && k < d - b; k++) {
        odd[k] = 0;
        for (int x = a; x < c; x++) {
            float q[3];
            mean_color(s, x, edge + to * k, q);
            for (int i = 0; i < 3; i++)
                odd[k] += fabsf(q[i] - first[x][i]) / (float)n;
        }
    }
    float least = 9;
    for (int N = LEAST; N <= MOST && N < d - b; N++) {
        float off = 0;
        int whole = 0;
        for (int x = a; x < c; x++) {
            whole += lit[edge + to * N][x] == 2;
            off += fabsf(ground_at(s, 8.0f * (float)x + 4, 8.0f * (float)(edge + to * N) + 4) - first[x][3]) / 24;
        }
        if (whole * 100 < 80 * n)
            break;   /* (a hole in it) */
        off = off / (float)n + (N < MOST ? odd[N] : 1);
        if (off > 0.42f)
            continue;
        for (int k = 1; k <= LEAST; k++)
            off += 1.5f * odd[N - k] / LEAST;
        if (off < least)
            least = off, best = N;
    }
    return 8 * best;
}

float s3d_glow_at(const ct_scene *s, int l, int x, int y, float *rgb)
{
    const ct_scene_layer *L = layer_of(s, l);
    float sum[3] = {0}, top = 0, n = 0;
    rgb[0] = rgb[1] = rgb[2] = 0;
    if (!L || L->bpp != 4 || !s->vram || !s->cgram)
        return 0;
    for (int dy = -7; dy < 8; dy++)
        for (int dx = -7; dx < 8; dx++) {
            float c[3];
            if (!map_pixel(s, L, x + dx, y + dy, c))
                continue;
            float m = fmaxf(c[0], fmaxf(c[1], c[2])), w = m * m * m * m;
            w *= w;
            for (int k = 0; k < 3; k++)
                sum[k] += w * c[k];
            n += w;
            top = m > top ? m : top;
        }
    float m = fmaxf(sum[0], fmaxf(sum[1], sum[2]));
    if (n <= 0 || m <= 0)
        return 0;
    for (int k = 0; k < 3; k++)
        rgb[k] = sum[k] / m;
    return top;
}

#include "scene3d_panels.h"

float s3d_art_level(const ct_scene *s)
{
    float sum = 0;
    int n = 0, all = 0;
    if (!s->vram || !s->cgram)
        return -1.0f;
    for (int y = 4; y < 224; y += 9)
        for (int x = 3; x < 256; x += 9)
            for (int l = 0; l < 2; l++) {
                const ct_scene_layer *L = layer_of(s, l);
                float c[3];
                if (!L || L->bpp != 4 || !map_pixel(s, L, s->camera_x + x, s->camera_y + y, c))
                    continue;
                float m = 0.3f * c[0] + 0.55f * c[1] + 0.15f * c[2];
                all++;
                if (m > 0.035f) {
                    sum += m;
                    n++;
                }
                break;
            }
    return n < 40 || n * 12 < all ? -1.0f : sum / (float)n;
}

static float windows[S3D_MAX_WINDOWS][5];
static int n_windows;

int s3d_windows(float (*out)[5])
{
    memcpy(out, windows, sizeof windows);
    return n_windows;
}

static void find_windows(const ct_scene *s)
{
    static uint8_t lit[T][T];
    static int16_t q[T * T][2];
    memset(lit, 0, sizeof lit);
    n_windows = 0;
    if (s->front == 2)   /* (a painted picture: what is bright there is no window, it may be the moon) */
        return;
    if (s->sky || (s->water && s->mood == CT_MOOD_NIGHT))   /* (a shore: what shines there is the sky) */
        return;
    int W = 2 * s->map_w, H = 2 * s->map_h;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int l = 0; l < 2 && !lit[y][x]; l++) {
                float c[3], b;
                if (spots[l][y][x].kind == 'f' && spots[l][y][x].h >= 8 &&
                    tile_mean(s, l, x, y, c, &b) >= 48 && c[0] > 0.6f && c[1] > 0.6f && c[2] > 0.45f)
                    lit[y][x] = (uint8_t)(l + 1);
            }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (!lit[y][x])
                continue;
            int n = 0, top = 1, x0 = x, x1 = x, y0 = y, y1 = y, z = spots[lit[y][x] - 1][y][x].z;
            q[0][0] = (int16_t)x;
            q[0][1] = (int16_t)y;
            lit[y][x] = 0;
            while (n < top) {
                int cx = q[n][0], cy = q[n][1];
                n++;
                x0 = cx < x0 ? cx : x0;
                x1 = cx > x1 ? cx : x1;
                y0 = cy < y0 ? cy : y0;
                y1 = cy > y1 ? cy : y1;
                for (int k = 0; k < 9; k++) {
                    int nx = cx + k % 3 - 1, ny = cy + k / 3 - 1;
                    if (nx < 0 || ny < 0 || nx >= W || ny >= H || !lit[ny][nx] ||
                        spots[lit[ny][nx] - 1][ny][nx].z != z)
                        continue;
                    lit[ny][nx] = 0;
                    q[top][0] = (int16_t)nx;
                    q[top++][1] = (int16_t)ny;
                }
            }
            int w = x1 - x0 + 1, h = y1 - y0 + 1;
            if (w < 2 || h < 2 || w > 8 || h > 8 || 2 * top < w * h || n_windows >= S3D_MAX_WINDOWS)
                continue;
            float *o = windows[n_windows++];
            o[0] = 8.0f * (float)x0;
            o[1] = 8.0f * (float)(x1 + 1);
            o[2] = (float)(z - 8 * (y1 + 1));
            o[3] = (float)(z - 8 * y0);
            o[4] = (float)z;
        }
}

/* The map's grass: the cell (its tile) it repeats most that is all green
   floor; -1: none. */
static int grass_x, grass_y;
static int grassy(const float m[3])
{
    return grass_blue ? m[2] > 1.5f * m[0] && m[2] > 1.2f * m[1] && m[2] > 0.14f : m[1] > 1.12f * m[0] && m[1] > 1.3f * m[2];
}
static void find_grass(const ct_scene *s, int blue_)
{
    grass_blue = blue_;
    int W = 2 * s->map_w, H = 2 * s->map_h, best = 3;
    static uint16_t seen[256][5];   /* its four tiles, how often */
    float dim = 1e9f;
    int n = 0;
    grass_x = grass_y = -1;
    for (int y = 0; y + 1 < H; y += 2)
        for (int x = 0; x + 1 < W; x += 2) {
            const ct_scene_layer *L = layer_of(s, 1);
            if (!L || spots[0][y][x].kind == '_')   /* (the ground is the back layer, or the front alone) */
                L = layer_of(s, 0);
            int l = L == layer_of(s, 0) ? 0 : 1, green = 0;
            float light = 0;
            uint16_t e[4];
            for (int k = 0; k < 4; k++) {
                const spot *p = &spots[l][y + (k >> 1)][x + (k & 1)];
                float m[3] = {0, 0, 0}, blue;
                e[k] = L->tiles[(y + (k >> 1)) * CT_SCENE_STRIDE + x + (k & 1)];
                green += p->kind == '_' && !p->loose && tile_mean(s, l, x + (k & 1), y + (k >> 1), m, &blue) == 64 &&
                         grassy(m) && (blue_ || m[1] > 0.22f);
                light += blue_ ? m[0] + m[1] + m[2] : 0;
            }
            if (green < 4)
                continue;
            int k = 0;
            while (k < n && memcmp(seen[k], e, sizeof e))
                k++;
            if (k == n) {
                if (n == 256)
                    continue;
                memcpy(seen[n], e, sizeof e);
                seen[n++][4] = 0;
            }
            /* (by night the dimmest of those it repeats: it lies in the trees' shade) */
            if (++seen[k][4] > best && (!blue_ || light < dim)) {
                best = blue_ ? best : seen[k][4];
                dim = light;
                grass_x = x;
                grass_y = y;
            }
        }
}

/* The grass laid under trees ends in blades over the ground beside it, each a
   pixel wide, and not along the tiles' edges. */
static uint8_t grass_laid[T][T];
static int is_green(const ct_scene *s, int x, int y, float like)   /* and about as light as that */
{
    for (int l = 0; l < 2; l++) {
        float m[3], blue;
        if (spots[l][y][x].kind == '_' && tile_mean(s, l, x, y, m, &blue) >= 40)
            return grassy(m) && m[0] + m[1] + m[2] > 0.72f * like && m[0] + m[1] + m[2] < 1.4f * like;
    }
    return 0;
}

static void emit_fringe(build_ctx *c)
{
    int W = 2 * c->s->map_w, H = 2 * c->s->map_h;
    static const int8_t dir[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    if (grass_x < 0)
        return;
    int l = spots[0][grass_y][grass_x].kind == '_' ? 0 : 1;
    const ct_scene_layer *L = layer_of(c->s, l);
    float own[3] = {0, 0, 0}, blue;
    if (L)
        tile_mean(c->s, l, grass_x, grass_y, own, &blue);
    for (int y = 0; L && y < H; y++)
        for (int x = 0; x < W; x++)
            for (int k = 0; grass_laid[y][x] && k < 4; k++) {
                int nx = x + dir[k][0], ny = y + dir[k][1];
                if (nx < 0 || ny < 0 || nx >= W || ny >= H || grass_laid[ny][nx] ||
                    (spots[0][ny][nx].kind != '_' && spots[1][ny][nx].kind != '_') ||
                    spots[0][ny][nx].loose || is_green(c->s, nx, ny, own[0] + own[1] + own[2]) ||
                    (dir[k][1] > 0 && (leaves[0][y][x] == 2 || leaves[1][y][x] == 2)))   /* (behind trunks: their roots are before it) */
                    continue;
                uint16_t e = L->tiles[(grass_y + (ny & 1)) * CT_SCENE_STRIDE + grass_x + (nx & 1)];
                for (int i = 0; i < 8; i++) {
                    int along = dir[k][0] ? 8 * ny + i : 8 * nx + i, line = dir[k][0] ? 8 * x + k : 8 * y + k;
                    int n = 1 + (int)(3.6f * tree_rand(along / 3, line, 3) + 2.4f * tree_rand(along, line, 4));
                    int x0 = dir[k][0] > 0 ? 0 : dir[k][0] < 0 ? 8 - n : i;
                    int y0 = dir[k][1] > 0 ? 0 : dir[k][1] < 0 ? 8 - n : i;
                    int w = dir[k][0] ? n : 1, h = dir[k][0] ? 1 : n;
                    float c4[4][3];
                    for (int j = 0; j < 4; j++) {
                        c4[j][0] = (float)(8 * nx + x0 + (j & 1) * w);
                        float up = ground_at(c->s, 8.0f * (float)nx + 4, 8.0f * (float)ny + 4);
                        c4[j][1] = up + 0.15f;
                        c4[j][2] = up + (float)(8 * ny + y0 + (j >> 1) * h);
                    }
                    if (s3d_emit_corners(c->m, c4, pack(L, e, S3D_N_UP, 0), 0, 0))
                        return;
                    s3d_vertex *q = &c->m->v[c->m->nv - 4];
                    for (int j = 0; j < 4; j++) {
                        int u = x0 + (j & 1) * w, v = y0 + (j >> 1) * h;
                        q[j].u = (float)(e & 0x4000 ? 8 - u : u);
                        q[j].v = (float)(e & 0x8000 ? 8 - v : v);
                    }
                }
            }
}

#include "scene3d_levels.h"
#include "scene3d_flight.h"

#include "scene3d_water.h"
#include "scene3d_vista.h"
#include "scene3d_blades.h"

int s3d_color_at(const ct_scene *s, int x, int y)
{
    return x < 0 || y < 0 || x >= 16 * s->map_w || y >= 16 * s->map_h ? -1 : ground_color(s, x, y);
}

int s3d_leafy(const ct_scene *s, int x, int y)
{
    for (int b = -5; b <= 5 && have_trees; b++)
        for (int a = -5; a <= 5; a++) {
            int u = x / 8 + a, v = y / 8 + b;
            if (u >= 0 && v >= 0 && u < 2 * s->map_w && v < 2 * s->map_h && (leaves[0][v][u] == 1 || leaves[1][v][u] == 1))
                return 1;
        }
    return 0;
}

int s3d_leaf_color(const ct_scene *s, float *rgb)
{
    float sum[3] = {0}, n = 0;
    int tiles = 0;
    if (s->mode != CT_SCENE_FIELD || !s->vram || !s->cgram)
        return 0;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        for (int y = 0; L && L->shapes && L->bpp == 4 && y < 2 * s->map_h; y++)
            for (int x = y & 1; x < 2 * s->map_w; x += 2) {
                char k = L->shapes[y * CT_SCENE_STRIDE + x];
                if (k != CT_SHAPE_LEAVES && k != CT_SHAPE_TRUNKS && k != CT_SHAPE_SLOPE)
                    continue;
                for (int j = 0; j < 4; j++) {
                    float c[3], m;
                    if (!map_pixel(s, L, 8 * x + 1 + 2 * j, 8 * y + 2 + (3 * j & 3), c))
                        continue;
                    m = fmaxf(c[0], fmaxf(c[1], c[2]));
                    if (m < 0.35f || c[2] > 0.9f * m)   /* (its lit parts; no snow) */
                        continue;
                    for (int i = 0; i < 3; i++)
                        sum[i] += m * c[i];
                    n += m;
                }
                tiles++;
            }
    }
    if (tiles < 20 || n < 12)
        return 0;
    for (int i = 0; i < 3; i++)
        rgb[i] = sum[i] / n;
    return 1;
}

int s3d_wall_corner(const ct_scene *s, int k, float at[3])
{
    if (!shaped || have_terrain || s->mode != CT_SCENE_FIELD)
        return 0;
    for (int l = 0; l < 2; l++)
        for (int y = 2; y < 2 * s->map_h - 2; y++)
            for (int x = 1; x < 2 * s->map_w - 1; x++) {
                const spot *p = &spots[l][y][x];
                if (p->kind != 'f' || p->loose || p->h < 16 || p->h > 72 || (spots[l][y - 1][x].kind == 'f' && spots[l][y - 1][x].z == p->z))
                    continue;
                for (int side = -1; side <= 1; side += 2) {
                    const spot *q = &spots[l][y][x - side];
                    int wall = !(q->kind == 'f' && q->z == p->z);   /* (it ends here) */
                    for (int j = 1; j < 4 && wall; j++)
                        wall = x + j * side > 0 && x + j * side < 2 * s->map_w && spots[l][y][x + j * side].kind == 'f' &&
                               spots[l][y][x + j * side].z == p->z;
                    for (int j = 1; j < 3 && wall; j++)
                        wall = spots[l][y + j][x].kind == 'f' && spots[l][y + j][x].z == p->z;
                    int cx = (x + side) >> 1, cy = (p->z + 6) >> 4;
                    if (!wall || cy < 0 || cy >= s->map_h || s->cells[cy * CT_SCENE_MAX_CELLS + cx].cls != CT_CELL_FLOOR || k--)
                        continue;
                    at[0] = 8.0f * (float)(side > 0 ? x : x + 1);
                    at[1] = (float)(p->h + 8);
                    at[2] = (float)p->z;
                    return side;
                }
            }
    return 0;
}
#include "scene3d_flames.h"

int s3d_wear(const ct_scene *s, int bloody, float out[][5], int max)
{
    int n = 0;
    for (int k = 0; k < s->n_wear && n < max; k++, n++) {
        const ct_scene_wear *w = &s->wear[k];
        float a[5] = {w->x, w->y, w->reach, w->kind, 0.37f * (float)k};
        memcpy(out[n], a, sizeof a);
    }
    uint32_t r = s->map_id * 2654435761u + 77u;
    for (int go = 0; go < 400 && n < max && s->cells && s->map_w > 4 && s->map_h > 4; go++) {
        r = r * 1664525u + 1013904223u;
        int x = 2 + (int)((r >> 9) % (uint32_t)(s->map_w - 4)), y = 2 + (int)((r >> 20) % (uint32_t)(s->map_h - 4)), room = 1;
        for (int i = -1; i <= 1 && room; i++) {
            int sum = 0;
            for (int q = 0; q < 8; q++) {
                int c = s3d_color_at(s, 16 * (x + i) + (q * 5 + 1) % 16, 16 * y + 2 * q);
                sum += c < 0 ? 0 : (c & 31) + (c >> 5 & 31) + (c >> 10 & 31);
            }
            room = s->cells[y * CT_SCENE_MAX_CELLS + x + i].cls == CT_CELL_FLOOR && sum > 8 * 9;
        }
        float X = 16.0f * (float)x + 8, Y = 16.0f * (float)y + 8;
        for (int k = 0; k < n && room; k++)
            room = hypotf(out[k][0] - X, out[k][1] - Y) > 88 + (out[k][3] == CT_WEAR_FLOOD ? out[k][2] : 0);
        if (!room)
            continue;
        int blood = bloody && n % 4 == 1;
        int pool = s->mood == CT_MOOD_CAVE && !(n & 1) && !s->sand;
        float a[5] = {X, Y, blood ? 11.0f + (float)(r >> 28) * 0.6f : 15.0f + (float)(r >> 28), blood ? CT_WEAR_BLOOD : CT_WEAR_BROKEN, (float)(r >> 24) / 256.0f};
        if (pool)   /* (water finds the low places of a cave) */
            a[2] = 30 + 1.6f * (float)(r >> 28), a[3] = CT_WEAR_FLOOD;
        memcpy(out[n++], a, sizeof a);
    }
    return n;
}

static float torches[24][3];
static int n_torches;
void s3d_no_torches(void) { n_torches = 0; }
int s3d_torch(int k, float at[3])
{
    if (k < 0 || k >= n_torches)
        return 0;
    memcpy(at, torches[k], sizeof torches[k]);
    return 1;
}
static int torch_wall(const ct_scene *s, int l, int x, int y)   /* tile (x, y), the flame's: bare wall about it */
{
    const spot *p = &spots[l][y][x];
    for (int j = -2; j <= 2; j++)
        for (int i = -1; i <= 1; i++) {
            const spot *q = &spots[l][y + j][x + i];
            if (q->kind != 'f' || q->z != p->z || q->loose)
                return 0;
        }
    int dark = 0, n = 0, bright = 0;
    float sum = 0, sq = 0, by_row = 0;
    for (int v = -14; v < 20; v += 3) {
        float row = 0;
        for (int u = -9; u <= 9; u += 3) {
            float c[3], m = 0;
            for (int q = 0; q < 2; q++) {
                const ct_scene_layer *L = layer_of(s, q);
                if (L && L->bpp == 4 && map_pixel(s, L, 8 * x + 4 + u, 8 * y + v, c)) {
                    m = 0.3f * c[0] + 0.55f * c[1] + 0.15f * c[2];
                    break;
                }
            }
            dark += m < 0.035f;
            sum += m, sq += m * m, row += m;
            n++;
            bright += m > 0.80f;   /* (a window, a lamp, a picture) */
        }
        by_row += row * row / 7;
    }
    sum /= (float)n;
    if (by_row / (float)n - sum * sum > 0.42f * (sq / (float)n - sum * sum))   /* (bands right across: steps) */
        return 0;
    return bright < 2 && dark * 2 < n && sq / (float)n - sum * sum < 0.05f;
}
int s3d_find_crystals(const ct_scene *s)
{
    n_torches = 0;
    if (!shaped || s->mode != CT_SCENE_FIELD || !s->cells)
        return 0;
#define FLOOR(x, y) (s->cells[(y) * CT_SCENE_MAX_CELLS + (x)].cls == CT_CELL_FLOOR)
    for (int y = 2; y < s->map_h - 1; y++)
        for (int x = 1; x < s->map_w - 1 && n_torches < 24; x++) {
            uint32_t r = ((uint32_t)x * 73856093u) ^ ((uint32_t)y * 19349663u) ^ (s->map_id * 83492791u);
            r = (r ^ r >> 13) * 1274126177u;
            if (r >> 31 || !FLOOR(x, y) || FLOOR(x, y - 1) || FLOOR(x, y - 2))
                continue;
            float X = 16.0f * (float)x + 8, Y = 16.0f * (float)y + 5, near_ = 1e9f;
            for (int k = 0; k < n_torches; k++)
                near_ = fminf(near_, hypotf(torches[k][0] - X, torches[k][2] - torches[k][1] - Y));
            for (int k = 0; k < s->n_lamps; k++)
                near_ = fminf(near_, hypotf((float)s->lamp[k].x - X, (float)(s->lamp[k].y + 20) - Y) + 20);
            for (int k = 0; k < s->n_chests; k++)
                near_ = fminf(near_, 4 * hypotf((float)s->chest[k].x + 8 - X, (float)s->chest[k].y + 8 - Y));
            if (near_ < 112)
                continue;
            float *t = torches[n_torches++];
            t[0] = X, t[1] = s3d_floor_at(s, X, Y), t[2] = Y + t[1];
        }
#undef FLOOR
    return n_torches;
}
int s3d_find_torches(const ct_scene *s)
{
    n_torches = 0;
    if (!shaped || have_terrain || s->mode != CT_SCENE_FIELD)
        return 0;
    for (int y = 3; y < 2 * s->map_h - 4; y++)
        for (int x = 2; x < 2 * s->map_w - 2 && n_torches < 24; x++)
            for (int l = 0; l < 2; l++) {
                const spot *p = &spots[l][y][x];
                if (p->kind != 'f' || p->loose || p->h < 22 || p->h > 34)
                    continue;
                int cy = (p->z + 6) >> 4;
                if (cy < 1 || cy >= s->map_h || s->cells[cy * CT_SCENE_MAX_CELLS + (x >> 1)].cls != CT_CELL_FLOOR || !torch_wall(s, l, x, y))
                    continue;
                float X = 8.0f * (float)x + 4, near_ = 1e9f;
                for (int k = 0; k < n_torches; k++)
                    near_ = fminf(near_, hypotf(torches[k][0] - X, torches[k][2] - (float)p->z));
                for (int k = 0; k < s->n_lamps; k++)
                    near_ = fminf(near_, hypotf((float)s->lamp[k].x - X, (float)(s->lamp[k].y + p->h - p->z)));
                for (int k = 0; k < s->n_lights; k++)
                    near_ = fminf(near_, hypotf((float)s->light[k].x - X, (float)(s->light[k].y - p->z)));
                if (near_ < 92)
                    continue;
                float *t = torches[n_torches++];
                t[0] = X, t[1] = (float)p->h + 4, t[2] = (float)p->z + 3.5f;
                break;
            }
    return n_torches;
}

/* Over the molten sea the sky stands at the sea's end, as it does at the
   place's side: also where a tower before it made it stand nearer. */
static int sky_astray(const ct_scene *s, int x, int y)
{
    const spot *end = &spots[1][y][0], *p = &spots[1][y][x];
    const ct_scene_layer *L = layer_of(s, 1);   /* (its own palette: a wall stays) */
    return s->lava && end->kind == 'f' && p->kind && (p->kind != 'f' || p->z != end->z) && (L->tiles[y * CT_SCENE_STRIDE + x] >> 10 & 7) == 4;
}
/* The sky of the next place below on the map is no floor of this one: the
   row whose tile lies there instead. */
static int under_sky(const ct_scene *s, int x, int y)
{
    const ct_scene_layer *L = layer_of(s, 1);
    int r = y;
    while (s->lava && r >= 0 && ((L->tiles[r * CT_SCENE_STRIDE + x] >> 10 & 7) == 4 || spots[1][r][x].kind != '_'))
        r--;
    if (!s->lava || r == y || r < 4)
        return y;
    for (int k = (y - r - 1) % 4; k > 0; k--)   /* (the last rows, to and fro) */
        r -= spots[1][r - 1][x].kind == '_' && (L->tiles[(r - 1) * CT_SCENE_STRIDE + x] >> 10 & 7) != 4;
    return r;
}
/* The molten sea and the sky over it go on past the map's sides, and under
   its lower edge: as they are there, mirrored to and fro. */
static void emit_beyond(build_ctx *c)
{
    enum { OUT = 60, BACK = 4 };   /* tiles */
    static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1}, DOWN[3] = {0, -1, 0};
    const ct_scene *s = c->s;
    int W = 2 * s->map_w, H = 2 * s->map_h, y0 = s->area[1] / 8, y1 = s->area[3] / 8;
    if (!s->lava || s->area[2] <= 0 || !layer_of(s, 1))
        return;
    for (int y = y0; y < y1 + OUT; y++)
        for (int x = -OUT; x < W + OUT; x++) {
            int out = x < 0 ? -1 - x : x >= W ? x - W : -1, fx = x, fy = y;
            int sky = out < 0 && y < H && sky_astray(s, x, y);
            if (out < 0 && y < y1 && y < H && (spots[1][y][x].kind == 'f' || spots[1][y][0].kind == 'f')) {   /* (no hole at the foot of that sky) */
                int r = under_sky(s, x, y);
                if (r < y) {
                    float o[3] = {8.0f * (float)x, -0.3f, 8.0f * (float)y};
                    emit_tile(c, 1, x, r, o, X, Z, S3D_N_UP, S3D_OPAQUE);
                }
            }
            if (out < 0 && !sky && (y < y1 || (y < H && (spots[0][y][x].kind || spots[1][y][x].kind))))
                continue;
            if (sky) {
                out = x % (2 * BACK);
                fx = out < BACK ? out : 2 * BACK - 1 - out;
            }
            if (out >= 0 && !sky) {
                out %= 2 * BACK;
                out = out < BACK ? out : 2 * BACK - 1 - out;
                fx = x < 0 ? out : W - 1 - out;
            }
            if (y >= y1) {
                out = (y - y1) % (2 * BACK);
                fy = y1 - 1 - (out < BACK ? out : 2 * BACK - 1 - out);
            }
            const spot *p = &spots[1][fy][fx];
            int r = fy;   /* (the sea goes on under the sky of the next place down the map) */
            while (p->kind == 'f' && !sky && r >= y0 && spots[1][r][fx].kind != '_')
                r--;
            if (r < fy && r >= y0 + 4) {
                float o[3] = {8.0f * (float)x, 0, 8.0f * (float)y};
                emit_tile(c, 1, fx, under_sky(s, fx, fy), o, X, Z, S3D_N_UP, S3D_OPAQUE);
            }
            if (p->kind == 'f' && y < y1) {
                float o[3] = {8.0f * (float)x, (float)(p->h + 8), (float)p->z};
                emit_tile(c, 1, fx, fy, o, X, DOWN, S3D_N_SOUTH, S3D_RAISED);
            } else if (p->kind == '_') {
                float o[3] = {8.0f * (float)x, 0, 8.0f * (float)y};
                emit_tile(c, 1, fx, under_sky(s, fx, fy), o, X, Z, S3D_N_UP, S3D_OPAQUE);
            }
        }
}

#include "scene3d_border.h"
int s3d_in_wood(void)
{
    return n_leafy && has_bark;
}
float s3d_wood_light(void)
{
    return n_leafy ? wood_light : 3;
}

static void build_shaped(build_ctx *c)
{
    const ct_scene *s = c->s;
    int W = 2 * s->map_w, H = 2 * s->map_h;
    static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1}, DOWN[3] = {0, -1, 0};
    place_shapes(c);
    for (int l = 0; l < 2; l++)
        if (!layer_of(s, l)) {   /* (a place may have one layer only) */
            memset(spots[l], 0, sizeof spots[l]);
            memset(posts[l], 0, sizeof posts[l]);
            memset(leaves[l], 0, sizeof leaves[l]);
            memset(rails[l], 0, sizeof rails[l]);
        }
    /* What the void covers isn't there: no piece of it stands up from that. */
    int dark_layer = -1;
    uint16_t dark_ink;
    int dark_tile = s->sky ? -1 : void_at(s, &dark_layer, &dark_ink);
    for (int i = 0; dark_tile >= 0 && !dark_layer && layer_of(s, 1) && i < W * H; i++) {
        int x = i % W, y = i / W;
        if (spots[1][y][x].kind && spots[1][y][x].kind != '_' && spots[0][y][x].kind == '_' && !goes_over(s, x, y) &&
            s->layer[0].tiles[y * CT_SCENE_STRIDE + x] == s->layer[0].tiles[dark_tile])
            spots[1][y][x].kind = 0;
    }
    find_levels(c);
    find_tents(c->s);
    find_windows(c->s);
    grow_trees(c->s);
    find_grass(c->s, 0);
    find_relief(c->s);
    if (grass_x < 0 && c->s->mood == CT_MOOD_NIGHT && !c->s->water && !have_terrain)
        find_grass(c->s, 1);
    memset(top_h, 0, sizeof top_h);
    memset(grass_laid, 0, sizeof grass_laid);
    memset(water_kind, 0, sizeof water_kind);
    float void_low = 0;
    for (int v = 0; v <= H && have_terrain; v++)
        for (int u = 0; u <= W; u++)
            void_low = ter_h[v][u] < void_low ? ter_h[v][u] : void_low;
    void_low -= 1;
    int void_l = -1;
    uint16_t void_ink;
    int void_i = have_terrain || s->sky ? -1 : void_at(s, &void_l, &void_ink);
    void_l = void_i < 0 ? -1 : void_l;
    int dark_l = -1, dark_at = 0;   /* a tile of the dark itself */
    for (int i = 0; have_terrain && dark_l < 0 && i < W * H; i++)
        for (int l = 0; ter_void[i / W][i % W] && dark_l < 0 && l < 2; l++)
            if (layer_of(s, l) && !tile_empty(s, layer_of(s, l), layer_of(s, l)->tiles[i / W * CT_SCENE_STRIDE + i % W]))
                dark_l = l, dark_at = i / W * CT_SCENE_STRIDE + i % W;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int ground = 0;
            for (int l = 1; l >= 0; l--) {   /* back to front */
                const spot *p = &spots[l][y][x];
                if (!p->kind || p->kind == 'R' || p->kind == 'I' || leaves[l][y][x] || (l && sky_astray(s, x, y)))
                    continue;
                if (have_levels && !have_terrain && in_shaft[y][x] && (shaft[in_shaft[y][x] - 1].open || !(p->loose == 2 && y >= shaft[in_shaft[y][x] - 1].y0 + 2))) {
                    ground = 1;   /* (built as a whole; but the rail before it) */
                    continue;
                }
                if (have_levels && !have_terrain && lv_kind[y][x] >= L_EAST && flight[lv_reg[y][x] - 1].on == 1 &&
                    (p->kind == '_' || (p->loose && p->kind != 'f' && plain_dark(s, layer_of(s, l), layer_of(s, l)->tiles[y * CT_SCENE_STRIDE + x])))) {
                    ground = 1;   /* (built as a whole) */
                    continue;
                }
                if (p->kind == CT_SHAPE_BALL) {
                    if (!(x & 1) && !(y & 1))
                        emit_ball(c, l, x, y);
                    continue;
                }
                if (have_relief && p->kind == '_' && emit_relief(c, l, x, y)) {
                    ground = 1;
                    continue;
                }
                if (l && sunk[y][x]) {
                    /* (wider, as it is farther from the eye: else dark shows beside it) */
                    static const float WIDE[3] = {1.28f, 0, 0};
                    float mid = s->area[2] > 0 ? 0.5f * (float)(s->area[0] + s->area[2]) : 8.0f * (float)s->map_w;
                    float o[3] = {mid + WIDE[0] * (8.0f * (float)x - mid), -BELOW, 8.0f * (float)y - BELOW};
                    emit_tile(c, l, x, y, o, WIDE, Z, S3D_N_UP, S3D_OPAQUE);
                    for (int k = 1; (y == 0 || !sunk[y - 1][x]) && k <= 12 && k <= y; k++) {   /* (and on, behind what stands there) */
                        if (tile_empty(s, layer_of(s, 1), layer_of(s, 1)->tiles[(y - k) * CT_SCENE_STRIDE + x]))
                            break;
                        o[2] -= 8;
                        emit_tile(c, l, x, y - k, o, WIDE, Z, S3D_N_UP, S3D_OPAQUE);
                    }
                    ground = 1;
                    continue;
                }
                if (p->kind == CT_SHAPE_TURNED) {
                    emit_round(c, l, x, y);
                    continue;
                }
                if (slab[l][y][x] && p->kind != 'f' && p->kind != 's' && p->kind != 'r') {
                    emit_slab(c, l, x, y, p->kind == '_' ? ground_at(s, 8 * (float)x + 4, 8 * (float)y + 4) : (float)p->h);
                    continue;
                }
                if (rails[l][y][x] > 1) {
                    emit_rail(c, l, x, y);
                    continue;
                }
                int v0 = c->m->nv;
                if (SOLID(p->kind)) {   /* slices of its picture, front to back */
                    int thick = p->kind == CT_SHAPE_THIN ? 7 : p->kind == CT_SHAPE_THICK ? 10 : 15;
                    for (int k = 0; k <= thick; k++) {
                        float o[3] = {8.0f * (float)x, (float)p->h, (float)p->z - 8.5f + 0.5f * (float)thick - (float)k};
                        emit_tile(c, l, x, y, o, X, DOWN, !k ? S3D_N_SOUTH : k < thick ? S3D_N_UP : S3D_N_NORTH, S3D_RAISED | S3D_ALONE);
                    }
                    unlike(c->m, v0, p);
                    continue;
                }
                if (p->kind == 'f' && rooted[l][y][x]) {
                    emit_rooted(c, l, x, y, p);
                    continue;
                }
                if (p->kind == 'f') {
                    float o[3] = {8.0f * (float)x, (float)(p->h + 8), (float)p->z};
                    emit_tile(c, l, x, y, o, X, DOWN, S3D_N_SOUTH, S3D_RAISED);
                    /* What stands free is solid: its outline goes back a way. */
                    int thick = p->loose == 2 ? 3 : !p->loose && !posts[l][y][x] && free_front(s, x, y) ? 7 : 0;
                    for (int k = 1; k <= thick; k++) {
                        float b[3] = {o[0], o[1], o[2] - (float)k};
                        emit_tile(c, l, x, y, b, X, DOWN, k < thick ? S3D_N_UP : S3D_N_NORTH, S3D_RAISED);
                    }
                    unlike(c->m, v0, p);
                } else if (p->kind == 's' || p->kind == 'r') {
                    static const float LEAN[3] = {0, -0.5f, 0.5f};
                    float o[3] = {8.0f * (float)x, (float)(p->h + 4), (float)(p->z - 4)};
                    emit_tile(c, l, x, y, o, X, LEAN, S3D_N_UP, S3D_RAISED);
                    int z = (p->z - 4) / 8;
                    /* (its ragged edge is no place for a side wall) */
                    if (p->kind == 's' && coverage(s, l, x, y) >= 40 && p->h + 4 > top_h[z][x])
                        top_h[z][x] = (int16_t)(p->h + 4);
                } else {
                    float o[3] = {8.0f * (float)x, (float)p->h, (float)(8 * y + p->h)};
                    int flat = p->kind == '_';
                    int over = flat && l && spots[0][y][x].kind == '_' && goes_over(s, x, y);   /* (its gaps show that) */
                    /* bare ground the original always has under leaves: grass, below
                       (not a trunk's roots, at its foot, nor grass, in the sun or the shade) */
                    float mean[3], blue;
                    int roots = (y > 0 && leaves[l][y - 1][x] == 2) || (y > 1 && leaves[l][y - 2][x] == 2);
                    if (flat && l == 1 && !roots && !ground && grass_x >= 0 && !grass_blue && leaves[0][y][x] && coverage(s, 0, x, y) >= 36 &&
                        !(tile_mean(s, l, x, y, mean, &blue) == 64 && mean[1] > 1.12f * mean[0]))
                        continue;
                    int wet = flat && s->water && tile_mean(s, l, x, y, mean, &blue) >= 40 && blue > 0.8f;
                    if (wet && !ground)
                        water_kind[y][x] = W_WATER;
                    else if (flat && !wet && coverage(s, l, x, y) >= 32)
                        water_kind[y][x] = W_DRY;   /* (something on it) */
                    if (flat && have_terrain)
                        emit_skin(c, l, x, y, x, y, ground || over || s->back_tiles ? 0 : S3D_OPAQUE);
                    else if (flat && have_levels && lv_kind[y][x] == L_STAIR)
                        emit_steps(c, l, x, y, ground || over || s->back_tiles ? 0 : S3D_OPAQUE);
                    else
                        emit_tile(c, l, x, flat && l ? under_sky(s, x, y) : y, o, X, Z, wet ? S3D_N_WATER : S3D_N_UP,
                              flat ? (ground || over || s->back_tiles ? 0 : S3D_OPAQUE) : S3D_RAISED);
                    ground |= flat && !over;
                    /* Behind a railing's head, over the molten sea: what it stands on goes on
                       (as it is behind it, else beside it). */
                    for (int k = 0; s->lava && !l && p->kind == 'w' && k < 5; k++) {
                        static const signed char by[5][2] = {{0, -1}, {-1, 0}, {1, 0}, {-2, 0}, {2, 0}};
                        int u = x + by[k][0], v = y + by[k][1];
                        if (u < 0 || v < 0 || u >= W)
                            continue;
                        const spot *q = &spots[0][v][u];
                        /* (only by its head: further on the sea is right) */
                        if (q->kind == '_' && !q->loose && coverage(s, 0, u, v) >= 40 && (k ? y >= 2 && spots[0][y - 2][x].kind == 'f' : 1)) {
                            emit_tile(c, 0, u, v, (const float[3]){8.0f * (float)x, 0, 8.0f * (float)y}, X, Z, S3D_N_UP, 0);
                            break;
                        }
                    }
                    if (!flat && !p->loose && p->h > top_h[y + p->h / 8][x])
                        top_h[y + p->h / 8][x] = p->h;
                }
            }
            if (have_levels && !have_terrain && in_shaft[y][x])   /* (an opening stays open) */
                continue;
            /* (and by them: what is on the line between belongs to the room) */
            int by_room = 0;
            for (int k = 0; void_l >= 0 && k < 9 && !by_room; k++) {
                int u = x + k % 3 - 1, v = y + k / 3 - 1;
                by_room = u >= 0 && v >= 0 && u < W && v < H &&
                          layer_of(s, void_l)->tiles[v * CT_SCENE_STRIDE + u] != layer_of(s, void_l)->tiles[void_i];
            }
            if (by_room) {
                /* The void goes on under rooms: seen where one isn't shown. */
                const ct_scene_layer *D = layer_of(s, void_l);
                float c4[4][3];
                for (int j = 0; j < 4; j++)
                    c4[j][0] = 8.0f * (float)(x + (j & 1)), c4[j][1] = -1, c4[j][2] = 8.0f * (float)(y + (j >> 1)) - 1;
                s3d_emit_corners(c->m, c4, pack(D, D->tiles[void_i], S3D_N_UP, S3D_OPAQUE), 0, 0);
            }
            if (have_terrain && s->rocky && !s->sky && dark_l >= 0) {
                /* The dark between caves: a ground far enough down to hide
                   nothing, for what the shader shows in it. */
                const ct_scene_layer *D = layer_of(s, dark_l);
                float c4[4][3];
                for (int j = 0; j < 4; j++) {
                    c4[j][0] = 8.0f * (float)(x + (j & 1));
                    c4[j][1] = void_low;
                    c4[j][2] = 8.0f * (float)(y + (j >> 1)) + void_low;
                }
                s3d_emit_corners(c->m, c4, pack(D, D->tiles[dark_at], S3D_N_UP, S3D_OPAQUE), 0, 0);
                if (ter_void[y][x])
                    continue;
            }
            if (ground || (!spots[0][y][x].kind && !spots[1][y][x].kind && !(have_terrain && sky_low[y][x])))
                continue;
            /* Under trees grass, where the map has any. */
            if (grass_x >= 0 && (leaves[0][y][x] || leaves[1][y][x])) {
                float up = ground_at(s, 8.0f * (float)x + 4, 8.0f * (float)y + 4), o[3] = {8.0f * (float)x, up, 8.0f * (float)y + up};
                int gx = grass_x + (x & 1), gy = grass_y + (y & 1);
                for (int l = 1; l >= 0; l--)
                    if (spots[l][gy][gx].kind == '_') {
                        if (have_terrain)
                            emit_skin(c, l, gx, gy, x, y, ground ? 0 : S3D_OPAQUE);
                        else
                            emit_tile(c, l, gx, gy, o, X, Z, S3D_N_UP, ground ? 0 : S3D_OPAQUE);
                        ground = 1;
                        grass_laid[y][x] = 1;
                    }
            }
            /* The sea goes on to the sky: as it is before it, mirrored. */
            for (int k = 0; have_terrain && sky_low[y][x] && !ground && k < 2 * W; k++) {
                int f = k & 1 ? x + (k + 1) / 2 : x - k / 2, r = y + 1;
                if (f < 0 || f >= W)
                    continue;
                while (r < H && sky_low[r][f])
                    r++;
                r += r - y - 1;
                if (r >= H || ter_art[r][f] != A_WATER)
                    continue;
                ter_art[y][x] = A_WATER;
                for (int l = 1; l >= 0; l--)
                    if (spots[l][r][f].kind == '_') {
                        emit_skin(c, l, f, r, x, y, ground ? 0 : S3D_OPAQUE);
                        ground = 1;
                    }
            }
            /* The floor under it: the nearest to the north, else to the south. */
            int bare = void_l >= 0 && !have_terrain && all_void(s, x, y, void_ink);   /* (none: that is seen to be the void) */
            for (int k = 1, dark = 0; k < (dark ? 25 : 48) && !ground && !bare; k++) {
                int r = k <= 24 ? y - k : y + k - 24;
                if (r < 0 || r >= H)
                    continue;
                /* Not the edge of the void, which would repeat its outline. */
                dark |= spots[0][r][x].kind && spots[0][r][x].loose && !spots[1][r][x].kind;
                int black = 0;
                for (int q = 0; q < 5 && s->mood == CT_MOOD_HOME && k <= 24; q++) {   /* (or painted so) */
                    int c5 = s3d_color_at(s, 8 * x + (q * 3 & 7), 8 * r + (q * 5 & 7));
                    black += c5 < 0 || (c5 & 31) + (c5 >> 5 & 31) + (c5 >> 10 & 31) < 9;
                }
                if (black > 2) {   /* (the next room's, past the dark: not its) */
                    k = 24;
                    continue;
                }
                if (spots[0][r][x].kind == '_' && spots[0][r][x].loose &&
                    !(r >= 4 && spots[0][r - 4][x].kind == '_' && spots[0][r - 4][x].loose))
                    continue;
                if (spots[0][r][x].loose && k <= 24)
                    r -= 4;
                if (spots[0][r][x].kind == '_' && is_mass(s, x, r)) {
                    /* The outside: no floor from there. What lies beside it goes on behind a wall. */
                    for (int j = 2; j < 10 && !ground; j++) {
                        int f = j & 1 ? x + j / 2 : x - j / 2;
                        for (int l = 1; f >= 0 && f < W && l >= 0 && !is_mass(s, f, y); l--)
                            if (spots[l][y][f].kind == '_' && !spots[l][y][f].loose && !all_void(s, f, y, void_ink)) {
                                float up = have_levels ? lv_lo[y][x] : 0, o[3] = {8.0f * (float)x, up, 8.0f * (float)y + up};
                                emit_tile(c, l, f, y, o, X, Z, S3D_N_UP, ground ? 0 : S3D_OPAQUE);
                                ground = 1;
                            }
                    }
                    break;
                }
                for (int l = 1; l >= 0; l--)
                    if (spots[l][r][x].kind == '_') {
                        float up = have_levels ? lv_lo[y][x] : 0, o[3] = {8.0f * (float)x, up, 8.0f * (float)y + up};
                        if (have_terrain)
                            emit_skin(c, l, x, r, x, y, ground ? 0 : S3D_OPAQUE);
                        else
                            emit_tile(c, l, x, r, o, X, Z, S3D_N_UP, ground ? 0 : S3D_OPAQUE);
                        ground = 1;
                    }
            }
            /* Under trees elsewhere, the ground beside them. */
            for (int k = 1; have_trees && !ground && k < 64; k++) {
                int f = k & 1 ? x + (k + 1) / 2 : x - k / 2;
                for (int l = 1; f >= 0 && f < W && l >= 0; l--)
                    if (spots[l][y][f].kind == '_' && !spots[l][y][f].loose) {
                        float up = have_levels ? lv_lo[y][x] : 0, o[3] = {8.0f * (float)x, up, 8.0f * (float)y + up};
                        if (have_terrain)
                            emit_skin(c, l, f, y, x, y, ground ? 0 : S3D_OPAQUE);
                        else
                            emit_tile(c, l, f, y, o, X, Z, S3D_N_UP, ground ? 0 : S3D_OPAQUE);
                        ground = 1;
                    }
            }
        }
    /* (to look at how a place was understood: kind, height, plane of each tile) */
    const char *dump = getenv("CT_HD2D_SPOTS");
    FILE *df = dump ? fopen(dump, "w") : NULL;
    if (df) {
        fprintf(df, "view %d %d area %d %d %d %d over %d %d blend %d vapor %d back %d present %d\n", s->camera_x, s->camera_y, s->area[0], s->area[1], s->area[2], s->area[3],
                s->overlay_w, s->overlay_h, s->overlay_blend, s->vapor, s->back_tiles != NULL, s->layer[2].present);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                fprintf(df, "%d %d %c %d %d %d %c %d %d %d %.0f %.0f %d\n", x, y, spots[0][y][x].kind ? spots[0][y][x].kind : '.', spots[0][y][x].loose, spots[0][y][x].h, spots[0][y][x].z,
                        spots[1][y][x].kind ? spots[1][y][x].kind : '.', spots[1][y][x].loose, spots[1][y][x].h, spots[1][y][x].z,
                        have_levels ? lv_lo[y][x] : 0, have_levels ? lv_hi[y][x] : 0, have_terrain);
        fclose(df);
    }
    emit_fringe(c);
    emit_blades(c);
    emit_shape_sides(c);
    emit_level_sides(c);
    for (int k = 0; k < MAX_STAIRS && have_levels && !have_terrain; k++)
        if (flight[k].on)
            emit_flight(c, k);
    emit_tents(c);
    emit_trees(c);
    emit_beyond(c);
    emit_border(c);
    emit_foot(c);
}

/* What is under map pixel (x, y): the raised tile drawn there, or NULL. */
static const spot *spot_under(const ct_scene *s, int x, int y)
{
    x >>= 3;
    y >>= 3;
    if (x < 0 || y < 0 || x >= 2 * s->map_w || y >= 2 * s->map_h)
        return NULL;
    for (int l = 0; l < 2; l++)
        if (spots[l][y][x].kind && spots[l][y][x].kind != '_' && !spots[l][y][x].loose)
            return &spots[l][y][x];
    return NULL;
}
#undef T

#include "scene3d_chest.h"
#include "scene3d_seams.h"

/* What stands in the way: every upright face of the map as it is built, per
   4 x 4 px of the floor, a bit for each 8 px of height. Whatever lives in a
   place keeps off it (s3d_in_way). */
enum { WAY = 512 };
static uint32_t way_bits[WAY][WAY];
static int way_ready;

static void find_ways(const s3d_mesh *m)
{
    memset(way_bits, 0, sizeof way_bits);
    for (int k = 0; k + 3 < m->nv; k += 4) {
        const s3d_vertex *v = &m->v[k];
        float lo[3] = {v->x, v->y, v->z}, hi[3] = {v->x, v->y, v->z};
        for (int j = 1; j < 4; j++) {
            const float p[3] = {v[j].x, v[j].y, v[j].z};
            for (int i = 0; i < 3; i++)
                lo[i] = fminf(lo[i], p[i]), hi[i] = fmaxf(hi[i], p[i]);
        }
        /* (not the floor, nor a step or a rug's edge, nor what slopes gently) */
        if (hi[1] - lo[1] < 6 || (hi[1] - lo[1] < 0.8f * (hi[2] - lo[2]) && hi[0] - lo[0] > 1) || hi[1] < 4)
            continue;
        int b0 = (int)floorf((lo[1] + 2) / 8), b1 = (int)floorf((hi[1] - 2) / 8);
        b0 = b0 < 0 ? 0 : b0, b1 = b1 > 31 ? 31 : b1;
        uint32_t bits = 0;
        for (int b = b0; b <= b1; b++)
            bits |= 1u << b;
        int x0 = (int)floorf((lo[0] + 0.5f) / 4), x1 = (int)floorf((hi[0] - 0.5f) / 4), z0 = (int)floorf((lo[2] - 0.5f) / 4), z1 = (int)floorf((hi[2] - 0.5f) / 4);
        for (int z = z0 < 0 ? 0 : z0; z <= (z1 > z0 ? z1 : z0) && z < WAY; z++)
            for (int x = x0 < 0 ? 0 : x0; x <= (x1 > x0 ? x1 : x0) && x < WAY; x++)
                way_bits[z][x] |= bits;
    }
    way_ready = 1;
}

/* Whether something of the map stands within r px of floor position (x, y)
   (the game's px), at the height of a small animal there. */
int s3d_in_way(const ct_scene *s, float x, float y, float r)
{
    if (!way_ready || !ctx_ok || s->mode != CT_SCENE_FIELD || s->vista)
        return 0;
    float h = s3d_floor_at(s, x, y), z = y + h;
    int b = (int)floorf((h + 4) / 8);
    if (b < 0 || b > 31)
        return 0;
    int n = (int)ceilf(r / 4), cx = (int)floorf(x / 4), cz = (int)floorf(z / 4);
    for (int v = cz - n; v <= cz + n; v++)
        for (int u = cx - n; u <= cx + n; u++) {
            if (u < 0 || v < 0 || u >= WAY || v >= WAY || !(way_bits[v][u] >> b & 1))
                continue;
            float dx = fmaxf(fmaxf(4.0f * (float)u - x, x - 4.0f * (float)u - 4), 0), dz = fmaxf(fmaxf(4.0f * (float)v - z, z - 4.0f * (float)v - 4), 0);
            if (dx * dx + dz * dz < r * r)
                return 1;
        }
    return 0;
}

int s3d_build_map(const ct_scene *s, const s3d_params *p, s3d_mesh *m)
{
    way_ready = 0;
    s = s->mode == CT_SCENE_FIELD ? without_chests(s) : s;
    n_windows = 0;
    build_ctx *c = &ctx;
    memset(c, 0, sizeof *c);
    c->s = s;
    ctx_ok = 0;
    n_tents = 0;
    m->nv = m->ni = m->ni_floor = 0;
    oom = 0;
    s3d_find_forget();
    memset(covers, 0, sizeof covers);
    memset(means, 0, sizeof means);
    if (s->mode != CT_SCENE_FIELD || !s->cells || !s->vram || s->map_w > MAXC ||
        s->map_h > MAXC)
        return 0;
    int hmax = p->hmax < 1 ? 1 : p->hmax > HMAX_CAP ? HMAX_CAP : p->hmax;
    covers_on = 1;
    shaped = p->guess || (layer_of(s, 0) && s->layer[0].shapes) ||
             (layer_of(s, 1) && s->layer[1].shapes);
    if (s->vista) {
        shaped = have_levels = have_terrain = 0;
        memset(c->run_b, -1, sizeof c->run_b);
    } else {
        find_runs(c);
        mark_runs(c, hmax);
    }

    /* Two passes over the cells: floor quads first, then raised ones, so
       the shadow pass can draw only the second range. */
    tmp.nv = tmp.ni = 0;
    c->m = &tmp;
    if (s->vista)
        build_vista(c);
    for (int y = 0; y < s->map_h && !s->vista; y++)
        for (int x = 0; x < s->map_w; x++)
            if (cell_hook && cell_hook(cell_hook_user, s, x, y, &tmp))
                c->hooked[y][x] = 1;
            else if (!shaped)
                emit_cell(c, x, y);
    if (shaped)
        build_shaped(c);
    for (int k = 0; k < s->n_chests && s->layer[0].tiles; k++)
        emit_chest(c, &s->chest[k]);
    if (s->vista || !shaped)
        memset(water_kind, 0, sizeof water_kind);
    find_water(s);
    /* tmp holds every quad in cell order: copy the floor ones, then the
       raised ones (a hook's quads sort by their S3D_RAISED flag too). */
    for (int pass = 0; pass < 2; pass++) {
        for (int k = 0; k < tmp.nv; k += 4) {
            int raised = (tmp.v[k].tile & S3D_RAISED) != 0;
            if (raised != pass)
                continue;
            if (m->nv / 4 >= m->cap && grow(m)) {
                oom = 1;
                break;
            }
            memcpy(&m->v[m->nv], &tmp.v[k], sizeof *m->v * 4);
            m->nv += 4;
            m->ni += 6;
        }
        if (pass == 0)
            m->ni_floor = m->ni;
    }
    c->m = m;
    if (!shaped && !s->vista)
        emit_sides(c);
    ctx_ok = 1;
    covers_on = 0;
    find_new = m;
    if (!s->vista && !oom)
        find_ways(m);
    if (ways_shown)
        fprintf(stderr, "walls: map %03X: %d sides put in\n", s->map_id, ways_closed);
    return oom ? -1 : m->ni / 6;
}

/* ---- sprites ---- */

static int oam_visible(const ct_scene *s, int e, int *x, int *y, int *size)
{
    uint16_t w0 = s->oam[2 * e];
    unsigned hi = s->oam[0x100 + e / 8] >> (2 * (e % 8));
    *size = s->obj_size[(hi >> 1) & 1];
    *x = (w0 & 0xFF) | (hi & 1) << 8;
    if (*x >= 256)
        *x -= 512;
    *y = w0 >> 8;
    if (*y >= 224 && *y + *size <= 256)
        return 0;
    if (*y + *size > 256)
        *y -= 256;   /* wraps to the top */
    return *x > -*size && *x < 256;
}

/* Whether the map covers map pixel (mx, my): BG1 or BG2 draws there. */
static int map_covers(const ct_scene *s, int mx, int my)
{
    if (mx < 0 || my < 0 || mx >= s->map_w * 16 || my >= s->map_h * 16)
        return 0;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        if (!L)
            continue;
        uint16_t t = L->tiles[(my >> 3) * CT_SCENE_STRIDE + (mx >> 3)];
        int r = t & 0x8000 ? 7 - (my & 7) : my & 7, sh = t & 0x4000 ? mx & 7 : 7 - (mx & 7);
        uint32_t a = tile_addr(L, t) + (uint32_t)r;
        unsigned w = s->vram[a & S3D_ADDR_MASK] | s->vram[(a + 8) & S3D_ADDR_MASK];
        if ((w | w >> 8) >> sh & 1)
            return 1;
    }
    return 0;
}

/* Whether entry e's 8x8 tile at screen (x, y) is out of sight on the
   console: priorities 0 and 1 draw under BG1 and BG2, so where the map
   covers the whole tile nothing of it shows (a mask behind the hero's bed). */
int s3d_hole;
static int under_map_at(const ct_scene *s, int prio, int x, int y)
{
    if (prio > 1 || (s3d_hole && s->battle))
        return 0;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++)
            if (!map_covers(s, s->camera_x + x + u, s->camera_y + y + v))
                return 0;
    return 1;
}

static int under_map(const ct_scene *s, int e, int x, int y)
{
    return under_map_at(s, s->oam[2 * e + 1] >> 12 & 3, x, y);
}

/* The screen row below OAM entry e's lowest drawn pixel, or -100000 when it
   draws none. Its tiles' empty rows don't count: poses of one walk cycle
   are cut into different tiles, and by those the sprite would jump. */
static int drawn_bottom(const ct_scene *s, int e)
{
    int x, y, size;
    if (!oam_visible(s, e, &x, &y, &size))
        return -100000;
    uint16_t w1 = s->oam[2 * e + 1];
    int vf = (w1 >> 15) & 1, n = size / 8;
    uint32_t base = s->obj_chr[(w1 >> 8) & 1];
    for (int r = size - 1; r >= 0; r--) {
        int row = vf ? size - 1 - r : r;
        for (int tx = 0; tx < n; tx++) {
            int used = ((((w1 & 0xFF) >> 4) + (row >> 3)) << 4) | (((w1 & 0xF) + tx) & 0xF);
            uint32_t a = base + (uint32_t)used * 16 + (uint32_t)(row & 7);
            if (s->vram[a & 0x7FFF] | s->vram[(a + 8) & 0x7FFF])
                return y + r + 1;
        }
    }
    return -100000;
}

/* Not 0: the object lies on a bed, this high. Its quads go flat there. */
static int lying;
#define UNDER_HULL (-2)   /* (ct_scene.cabin) */

/* A sprite's quad whose top-left the console draws at screen (x, y): at tl,
   standing, or on the bed under it. */
static void emit_sprite_quad(const ct_scene *s, s3d_mesh *m, const float tl[3], float stretch,
                             int x, int y, float over, uint32_t tile, int hf, int vf)
{
    const float U[3] = {1, 0, 0}, V[3] = {0, -stretch, 0}, Z[3] = {0, 0, 1};
    if (lying) {
        float o[3] = {(float)(s->camera_x + x), (float)lying + over,
                      (float)(s->camera_y + y + lying)};
        s3d_emit(m, o, U, Z, tile, hf, vf);
    } else
        s3d_emit(m, tl, U, V, tile, hf, vf);
}

static int has_effect(const ct_scene *s, uint32_t addr)
{
    for (int r = 0; r < 8; r++) {
        unsigned p = s->vram[(addr + (uint32_t)r) & S3D_ADDR_MASK], q = s->vram[(addr + 8 + (uint32_t)r) & S3D_ADDR_MASK];
        if (q & q >> 8 & (p | p >> 8) & 0xFF)   /* 13, 14, 15 */
            return 1;
    }
    return 0;
}

/* One OAM entry as 8x8 quads standing upright at world z = foot_z: a
   screen row r is at height base_y + (foot_sy - r + lift) * stretch,
   foot_sy being the foot's screen row. */
static int figure_on;   /* the pieces being drawn are a figure's */

/* Object o's pixels, for its edge: with those of its other half, where a
   fight has a giant as two fighters, one on the other (no line between). */
static void figure_add(const ct_scene *s, const ct_scene_object *o);
static unsigned enemy_set(const ct_scene *s, const ct_scene_object *o)   /* 1-3: an enemy's colors */
{
    unsigned set = o->n_pieces ? s->oam[2 * (o->piece[0] & 127) + 1] >> 9 & 7 : 0;
    return set <= 3 ? set : 0;
}
/* Whether b is another part of what o is: in a fight, a foe's pictures; else,
   what stands on the very same spot in the same colors (the dragon tank's
   head and wheel). */
static int same_thing(const ct_scene *s, const ct_scene_object *o, const ct_scene_object *b)
{
    if (b == o)
        return 1;
    if (b->fx || b->lights || b->top)
        return 0;
    if (s->battle)
        return (b->y == o->y || (enemy_set(s, o) && enemy_set(s, b) == enemy_set(s, o))) && abs(b->x - o->x) <= 12 && abs(b->y - o->y) <= 80;
    return !o->party && !b->party && o->n_pieces && b->n_pieces && b->x == o->x && b->y == o->y &&
           !((s->oam[2 * (o->piece[0] & 127) + 1] ^ s->oam[2 * (b->piece[0] & 127) + 1]) & 0x0E00);
}
/* Who it is, 1-63: the number of its first part. */
static int who_is(const ct_scene *s, const ct_scene_object *o)
{
    int k = 0;
    while (k < s->n_objects && !same_thing(s, o, &s->object[k]))
        k++;
    return k < 63 ? k + 1 : 0;
}
static void figure_of(const ct_scene *s, const ct_scene_object *o)
{
    s3d_figure_begin();
    fig_who = who_is(s, o);
    for (int k = 0; k < s->n_objects; k++)
        if (same_thing(s, o, &s->object[k]))
            figure_add(s, &s->object[k]);
}

static void figure_add(const ct_scene *s, const ct_scene_object *o)
{
    for (int j = 0; j < o->n_pieces; j++) {
        int e = o->piece[j] & 127, x, y, size;
        if (!oam_visible(s, e, &x, &y, &size))
            continue;
        uint16_t w1 = s->oam[2 * e + 1];
        int hf = (w1 >> 14) & 1, vf = (w1 >> 15) & 1, n = size / 8, pal = w1 >> 9 & 7;
        if (s->cgram)
            s3d_figure_look(&s->cgram[128 + 16 * pal], o->matter);
        for (int ty = 0; ty < n; ty++)
            for (int tx = 0; tx < n; tx++) {
                int col = hf ? n - 1 - tx : tx, row = vf ? n - 1 - ty : ty;
                int used = ((((w1 & 0xFF) >> 4) + row) << 4) | (((w1 & 0xF) + col) & 0xF);
                s3d_figure_add(s->vram, S3D_ADDR_MASK, s->obj_chr[(w1 >> 8) & 1] + (uint32_t)used * 16,
                               x + tx * 8, y + ty * 8, hf, vf,
                               s->battle && pal >= 1 && pal <= 3 ? S3D_FX_COLOR : 16);
            }
    }
}

static unsigned hit_set;   /* the figure being built is struck: its own colors, + 1 */

static void emit_piece(const ct_scene *s, s3d_mesh *m, int e, float foot_z, float base_y,
                       int foot_sy, float lift, float stretch)
{
    int x, y, size;
    if (!oam_visible(s, e, &x, &y, &size))
        return;
    uint16_t w1 = s->oam[2 * e + 1];
    int hf = (w1 >> 14) & 1, vf = (w1 >> 15) & 1, n = size / 8;
    uint32_t base = s->obj_chr[(w1 >> 8) & 1], pal = (w1 >> 9) & 7;
    int hit = hit_set && pal == 4;
    /* (Someone made of several figures: each piece knows its own colors.) */
    int own = s->battle && pal == 4 && s->own_set ? s->own_set[w1 & 0x1FF] : 0;
    pal = own ? (uint32_t)own - 1 : hit ? hit_set - 1 : pal;
    hit |= own > 0;
    /* Lower OAM entries draw in front: a hair toward the camera. */
    float push = (float)(127 - e) * 0.004f;
    for (int ty = 0; ty < n; ty++)
        for (int tx = 0; tx < n; tx++) {
            if (under_map(s, e, x + tx * 8, y + ty * 8))
                continue;
            int col = (hf ? n - 1 - tx : tx) * 8, row = (vf ? n - 1 - ty : ty) * 8;
            int used = ((((w1 & 0xFF) >> 4) + (row >> 3)) << 4) | (((w1 & 0xF) + (col >> 3)) & 0xF);
            uint32_t addr = (base + (uint32_t)used * 16) & S3D_ADDR_MASK;
            float h = (float)(foot_sy - (y + ty * 8)) + lift;   /* the tile's top, screen px */
            float tl[3] = {(float)(s->camera_x + x + tx * 8), base_y + h * stretch,
                           foot_z + push};
            /* An enemy's swings, flashes and bursts are part of its picture, in the
               three colors its body leaves free: they come off it, on a layer of
               their own a little before it, that gives light. */
            uint32_t t = addr | pal << S3D_PAL_SHIFT | S3D_OBJ |
                         (uint32_t)S3D_N_SPRITE << S3D_NORMAL_SHIFT | S3D_RAISED | (hit ? S3D_HIT : 0) |
                         (s3d_hole && s->battle && (w1 >> 12 & 3) < 2 ? S3D_SUNK : 0);
            int fx = s->battle && !hit && pal >= 1 && pal <= 3 && has_effect(s, addr);
            emit_sprite_quad(s, m, tl, stretch, x + tx * 8, y + ty * 8, 0.3f + push,
                             fx ? t | S3D_BODY : t, hf, vf);
            if (figure_on)
                set_cell(m, s3d_figure_cell(x + tx * 8, y + ty * 8, hf, vf));
            if (fx) {
                tl[2] += 1.5f;
                emit_sprite_quad(s, m, tl, stretch, x + tx * 8, y + ty * 8, 1.8f + push,
                                 t | S3D_EFFECT | S3D_SHINE, hf, vf);
            }
        }
}

/* The light object k's pictures give: how much of what colors, and from where. */
static void shine_of(const ct_scene *s, const ct_scene_object *o, float foot_z, float base_y, int foot_sy,
                     float lift, float stretch, unsigned from)
{
    double c[3] = {0}, px = 0, sx = 0, sy = 0, n = 0;
    for (int j = 0; j < o->n_pieces; j++) {
        int e = o->piece[j] & 127, x, y, size;
        if (!oam_visible(s, e, &x, &y, &size))
            continue;
        uint16_t w1 = s->oam[2 * e + 1];
        uint32_t base = s->obj_chr[(w1 >> 8) & 1];
        for (int v = 0; v < size; v += 2)
            for (int u = 0; u < size; u += 2) {
                int row = w1 & 0x8000 ? size - 1 - v : v, col = w1 & 0x4000 ? size - 1 - u : u;
                int used = ((((w1 & 0xFF) >> 4) + (row >> 3)) << 4) | (((w1 & 0xF) + (col >> 3)) & 0xF);
                uint32_t a = (base + (uint32_t)used * 16 + (uint32_t)(row & 7)) & S3D_ADDR_MASK;
                unsigned p = s->vram[a], q = s->vram[(a + 8) & S3D_ADDR_MASK], b = 7u - (unsigned)(col & 7);
                unsigned i = (p >> b & 1) | (p >> (8 + b) & 1) << 1 | (q >> b & 1) << 2 | (q >> (8 + b) & 1) << 3;
                if (i < from)
                    continue;
                uint16_t k = s->cgram[128 + (w1 >> 9 & 7) * 16 + i];
                double r = (k & 31) / 31.0, g = (k >> 5 & 31) / 31.0, d = (k >> 10 & 31) / 31.0;
                double m = r > g ? r : g, w;
                m = d > m ? d : m;
                w = m * m;   /* the bright ones give it */
                c[0] += w * r;
                c[1] += w * g;
                c[2] += w * d;
                sx += w * (x + u);
                sy += w * (y + v);
                n += w;
                px += 4;
            }
    }
    if (n < 0.5 || (from > 1 && px < 40))
        return;
    float col[3];
    for (int i = 0; i < 3; i++)
        col[i] = (float)(c[i] / n);
    float top = fmaxf(col[0], fmaxf(col[1], col[2]));   /* its hue; how much, by its size */
    for (int i = 0; i < 3; i++)
        col[i] /= top;
    float amt = (float)px / 260.0f;
    s3d_fx_shine((float)(s->camera_x + sx / n), base_y + ((float)foot_sy - (float)(sy / n) + lift) * stretch,
                 foot_z + 5.0f, col, 0.25f + 0.85f * (amt > 1 ? 1 : amt), 56.0f + 60.0f * (amt > 1.5f ? 1.5f : amt));
}

/* A machine's eyes and lamps: where its picture has their colors just now. */
static void light_eyes(const ct_scene *s, const ct_scene_object *o, int who, float foot_z, float base_y, int foot_sy,
                       float lift, float stretch)
{
    struct { float x, y, n, c[3]; } at[5];
    int n = 0, all = 0;
    for (int j = 0; j < o->n_pieces; j++) {
        int e = o->piece[j] & 127, x, y, size;
        if (!oam_visible(s, e, &x, &y, &size) || (s->oam[2 * e + 1] >> 9 & 7) == 4)
            continue;
        uint16_t w1 = s->oam[2 * e + 1];
        uint32_t base = s->obj_chr[(w1 >> 8) & 1];
        for (int v = 0; v < size; v++)
            for (int u = 0; u < size; u++) {
                int row = w1 & 0x8000 ? size - 1 - v : v, col = w1 & 0x4000 ? size - 1 - u : u;
                int used = ((((w1 & 0xFF) >> 4) + (row >> 3)) << 4) | (((w1 & 0xF) + (col >> 3)) & 0xF);
                uint32_t a = (base + (uint32_t)used * 16 + (uint32_t)(row & 7)) & S3D_ADDR_MASK;
                unsigned p = s->vram[a], q = s->vram[(a + 8) & S3D_ADDR_MASK], b = 7u - (unsigned)(col & 7);
                unsigned i = (p >> b & 1) | (p >> (8 + b) & 1) << 1 | (q >> b & 1) << 2 | (q >> (8 + b) & 1) << 3;
                if (!i || !(o->eyes >> i & 1))
                    continue;
                int k = 0;
                while (k < n && (fabsf(at[k].x / at[k].n - (float)(x + u)) > 3.5f || fabsf(at[k].y / at[k].n - (float)(y + v)) > 3.5f))
                    k++;
                if (k == 5)
                    continue;
                if (k == n)
                    memset(&at[n++], 0, sizeof at[0]);
                uint16_t c = s->cgram[128 + (w1 >> 9 & 7) * 16 + i];
                at[k].x += (float)(x + u), at[k].y += (float)(y + v), at[k].n += 1;
                for (int m = 0; m < 3; m++)
                    at[k].c[m] += (float)(c >> (5 * m) & 31) / 31.0f;
                all++;
            }
    }
    /* They shine in the picture itself (the shader); from between them one
       light goes out the way it faces, in a fight at those it fights. */
    float x = 0, y = 0, sum = 0, c[3] = {0, 0, 0}, to[2] = {0, 0};
    for (int k = 0; k < n && all < 60; k++) {
        x += at[k].x, y += at[k].y, sum += at[k].n;
        for (int m = 0; m < 3; m++)
            c[m] += at[k].c[m];
    }
    float top = fmaxf(c[0], fmaxf(c[1], c[2]));
    if (sum < 1 || top < 0.35f * sum)   /* (a dark lens) */
        return;
    for (int m = 0; m < 3; m++)
        c[m] = powf(c[m] / top, 1.6f);
    if (s->battle) {
        for (int k = 0; k < s->n_objects; k++)
            if ((k < 3) != (who < 3) && s->object[k].n_pieces)
                to[0] += (float)(s->object[k].x - o->x), to[1] += (float)(s->object[k].y - o->y);
    } else if (o->facing <= 3) {
        static const float way[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
        to[0] = way[o->facing][0], to[1] = way[o->facing][1];
    }
    s3d_fx_gaze(who, (float)s->camera_x + x / sum + 0.5f, base_y + ((float)foot_sy - y / sum - 0.5f + lift) * stretch, foot_z, to[0], to[1], c, 0.5f);
}

/* The row below the lowest pixel object k's parts draw, from its foot
   point; -100000: none. */
static int parts_bottom(const ct_scene *s, int k)
{
    const ct_scene_object *o = &s->object[k];
    int bottom = -100000;
    for (int j = 0; j < o->n_parts; j++)
        for (int r = 15; r >= 0; r--) {
            const uint16_t *t = &s->part_chr[k * CT_SCENE_PART_WORDS +
                                             (4 * j + (r >> 3) * 2) * 16 + (r & 7)];
            if (t[0] | t[8] | t[16] | t[24]) {
                if (o->part[j].dy + r + 1 > bottom)
                    bottom = o->part[j].dy + r + 1;
                break;
            }
        }
    return bottom;
}

/* Object k is all of one color and lies on a bed: the console's cover trick
   (emit_cover), outside its picture. It hides who is in the bed, and is not
   seen itself. */
static int bed_mask(const ct_scene *s, int k)
{
    const ct_scene_object *o = &s->object[k];
    const spot *on = o->n_parts ? spot_under(s, o->x, o->y - 1) : NULL;
    if (!on || on->kind != 'b')
        return 0;
    int whole = 0;
    unsigned in = 0;   /* (the planes its color has, + 16) */
    for (int j = 0; j < o->n_parts * 32; j++) {
        const uint16_t *t = &s->part_chr[k * CT_SCENE_PART_WORDS + (j >> 3) * 16 + (j & 7)];
        unsigned p[4] = {t[0] & 0xFF, t[0] >> 8, t[8] & 0xFF, t[8] >> 8}, any = p[0] | p[1] | p[2] | p[3], now = 16;
        if (!any)
            continue;
        for (int b = 0; b < 4; b++) {
            if (p[b] && p[b] != any)
                return 0;
            now |= (p[b] != 0) << b;
        }
        if (in && in != now)
            return 0;
        in = now;
        whole += any == 0xFF;
    }
    return whole >= 16;
}
/* The map's row the blanket over object k begins at, one in a bed there. */
static int blanket_at(const ct_scene *s, int k)
{
    const ct_scene_object *o = &s->object[k];
    int top = 1 << 20;
    for (int i = 0; i < s->n_objects; i++) {
        const ct_scene_object *b = &s->object[i];
        if (i == k || !b->n_parts || abs(b->x - o->x) > 12 || abs(b->y - o->y) > 20 || !bed_mask(s, i))
            continue;
        for (int j = 0; j < b->n_parts * 32; j++) {   /* (its first whole row) */
            const uint16_t *t = &s->part_chr[i * CT_SCENE_PART_WORDS + (j >> 3) * 16 + (j & 7)];
            int y = b->y + b->part[j >> 5].dy + (j >> 4 & 1) * 8 + (j & 7);
            if ((((unsigned)t[0] | t[8]) & 0xFF | ((unsigned)t[0] | t[8]) >> 8) == 0xFF && y < top)
                top = y;
        }
    }
    return top;
}

/* Object k from its parts (ct_scene_object.part), as emit_piece does its
   OAM entries. */
static void emit_parts(const ct_scene *s, s3d_mesh *m, int k, float foot_z, float base_y,
                       float lift, float stretch)
{
    const ct_scene_object *o = &s->object[k];
    const float U[3] = {1, 0, 0}, V[3] = {0, -stretch, 0};
    if (bed_mask(s, k))
        return;
    int hidden = blanket_at(s, k), down = 0;
    if (lying > 0) {   /* (its head before the bed's headboard, not in it) */
        int head = 1 << 20, row = (o->y - 1) >> 3, x = o->x >> 3;
        for (int j = 0; j < o->n_parts * 32; j++) {
            const uint16_t *t = &s->part_chr[k * CT_SCENE_PART_WORDS + (j >> 3) * 16 + (j & 7)];
            int y = o->y + o->part[j >> 5].dy + (j >> 4 & 1) * 8 + (j & 7);
            head = (t[0] | t[8]) && y < head ? y : head;
        }
        while (row > 0 && x >= 0 && x < 2 * s->map_w && row < 2 * s->map_h && (spots[0][row][x].kind == 'b' || spots[1][row][x].kind == 'b'))
            row--;
        down = 8 * (row + 1) - head;
        down = down < 0 ? 0 : down > 16 ? 16 : down;
    }
    if (figure_on) {
        s3d_figure_begin();
        if (s->part_pal)
            s3d_figure_look(&s->part_pal[16 * k], o->matter);
        for (int j = 0; j < o->n_parts * 4; j++)
            s3d_figure_add(&s->part_chr[k * CT_SCENE_PART_WORDS + j * 16], 15, 0,
                           100 + o->part[j >> 2].dx + (j & 1) * 8, 150 + o->part[j >> 2].dy + (j >> 1 & 1) * 8,
                           0, 0, 16);
    }
    for (int j = 0; j < o->n_parts; j++)
        for (int t = 0; t < 4; t++) {
            int dx = o->part[j].dx + (t & 1) * 8, dy = o->part[j].dy + (t >> 1) * 8;
            if (o->y + dy >= hidden - 2)
                continue;
            if (under_map_at(s, o->part[j].prio, o->x + dx - s->camera_x,
                             o->y + dy - s->camera_y))
                continue;
            float tl[3] = {(float)(o->x + dx), base_y + (lift - (float)dy) * stretch,
                           foot_z + (float)(63 - j) * 0.004f};
            static const float FLAT[3] = {0, 0, 1};
            if (lying > 0)   /* (in a bed: as emit_sprite_quad) */
                tl[1] = (float)lying + 0.3f + (float)(63 - j) * 0.004f, tl[2] = (float)(o->y + dy + lying + down);
            s3d_emit(m, tl, U, lying > 0 ? FLAT : V,
                     (uint32_t)((k * CT_SCENE_MAX_PARTS + j) * 4 + t) | S3D_PART | S3D_OBJ |
                         (uint32_t)S3D_N_SPRITE << S3D_NORMAL_SHIFT | S3D_RAISED,
                     0, 0);
            if (figure_on)
                set_cell(m, s3d_figure_cell(100 + dx, 150 + dy, 0, 0));
        }
}

/* How many of the 64 pixels at screen (x, y) entry e draws. */
static int drawn_in(const ct_scene *s, int e, int x, int y)
{
    int ex, ey, size, n = 0;
    if (!oam_visible(s, e, &ex, &ey, &size))
        return 0;
    uint16_t w1 = s->oam[2 * e + 1];
    uint32_t base = s->obj_chr[(w1 >> 8) & 1];
    for (int v = y - ey; v < y - ey + 8; v++)
        for (int u = x - ex; u < x - ex + 8; u++) {
            if (u < 0 || v < 0 || u >= size || v >= size)
                continue;
            int row = w1 & 0x8000 ? size - 1 - v : v, col = w1 & 0x4000 ? size - 1 - u : u;
            int used = ((((w1 & 0xFF) >> 4) + (row >> 3)) << 4) | (((w1 & 0xF) + (col >> 3)) & 0xF);
            uint32_t a = base + (uint32_t)used * 16 + (uint32_t)(row & 7);
            unsigned w = s->vram[a & S3D_ADDR_MASK] | s->vram[(a + 8) & S3D_ADDR_MASK];
            n += (w | w >> 8) >> (7 - (col & 7)) & 1;
        }
    return n;
}

/* The console's cover trick (the hero in bed): a sprite of priority 0 or 1
   wins over sprites of later OAM entries, then draws under the map, so the
   map shows where the later sprite would be. Here the map's tiles there
   (the blanket) go in front of object o, in its plane. */
static void emit_cover(const ct_scene *s, s3d_mesh *m, const ct_scene_object *o, float foot_z,
                       float base_y, int foot_sy, float lift, float stretch)
{
    static uint8_t done[32][36];
    int any = 0;
    for (int e = 0; e < 128; e++) {
        int x, y, size;
        if ((s->oam[2 * e + 1] >> 12 & 3) > 1 || !oam_visible(s, e, &x, &y, &size))
            continue;
        int over = 0;
        for (int j = 0; j < o->n_pieces && !over; j++) {
            int p = o->piece[j] & 127, px, py, ps;
            over = p > e && (s->oam[2 * p + 1] >> 12 & 3) > 1 && oam_visible(s, p, &px, &py, &ps) &&
                   x < px + ps && px < x + size && y < py + ps && py < y + size;
        }
        if (!over)
            continue;
        if (!any)
            memset(done, 0, sizeof done);
        any = 1;
        int tx0 = (s->camera_x + x) >> 3, ty0 = (s->camera_y + y) >> 3;
        for (int ty = ty0; ty <= ty0 + size / 8; ty++)
            for (int tx = tx0; tx <= tx0 + size / 8; tx++) {
                int sx = tx * 8 - s->camera_x, sy = ty * 8 - s->camera_y, n = 0;
                int r = (sy >> 3) + 2, c = (sx >> 3) + 2;
                if (tx < 0 || ty < 0 || tx >= s->map_w * 2 || ty >= s->map_h * 2 || r < 0 ||
                    c < 0 || r >= 32 || c >= 36 || done[r][c])
                    continue;
                for (int k = 0; k < 128; k++)
                    if ((s->oam[2 * k + 1] >> 12 & 3) <= 1)
                        n += drawn_in(s, k, sx, sy);
                if (n < 32 || !under_map(s, e, sx, sy))
                    continue;
                done[r][c] = 1;
                for (int li = 0; li < 2; li++) {
                    const ct_scene_layer *L = layer_of(s, draw_layers[li]);
                    uint16_t t = L ? L->tiles[ty * CT_SCENE_STRIDE + tx] : 0;
                    if (!L || tile_empty(s, L, t))
                        continue;
                    float tl[3] = {(float)(s->camera_x + sx),
                                   base_y + ((float)(foot_sy - sy) + lift) * stretch,
                                   foot_z + 0.52f + 0.02f * (float)li};
                    emit_sprite_quad(s, m, tl, stretch, sx, sy, 0.9f + 0.02f * (float)li,
                                     pack(L, t, S3D_N_SPRITE, S3D_RAISED), t & 0x4000,
                                     t & 0x8000);
                }
            }
    }
}

/* The objects in the last sprite mesh, for s3d_snap_sprites. */
static struct { int v0, v1, solid, who; float x, y, z, stretch; } stood[CT_SCENE_MAX_OBJECTS];
static int n_stood, standing;   /* standing: who_is being built */

static void stand(int v0, const s3d_mesh *m, float x, float y, float z, float stretch)
{
    if (lying || m->nv <= v0)
        return;
    /* As light sees it: round, as wide as a person or, if wider, as it is. */
    float half = 9.0f, tall = 24.0f;
    for (int i = v0; i < m->nv; i++) {
        float d = fabsf(m->v[i].x - x), h = (m->v[i].y - y) / stretch;
        half = d > 20.0f && d > half ? d : half;
        tall = h > tall ? h : tall;
    }
    for (int i = v0; i < m->nv; i++) {
        float d = (m->v[i].x - x) / half, h = (m->v[i].y - y) / stretch / tall;
        m->v[i].side = d < -1 ? -1 : d > 1 ? 1 : d;
        m->v[i].up = h < 0 ? 0 : h > 1 ? 1 : h;
    }
    if (n_stood >= CT_SCENE_MAX_OBJECTS)
        return;
    stood[n_stood].v0 = v0;
    stood[n_stood].v1 = m->nv;
    stood[n_stood].solid = figure_on;
    stood[n_stood].who = figure_on ? standing : 0;
    stood[n_stood].x = x;
    stood[n_stood].y = y;
    stood[n_stood].z = z;
    stood[n_stood++].stretch = stretch;
}

int s3d_stands_who(int k) { return k < n_stood ? stood[k].who : 0; }
int s3d_stands(const s3d_mesh *m, int k, float at[3], float size[2], int *first, int *count)
{
    if (k >= n_stood)
        return -1;
    at[0] = stood[k].x, at[1] = stood[k].y, at[2] = stood[k].z;
    size[0] = 6, size[1] = 12;
    for (int i = stood[k].v0; i < stood[k].v1 && i < m->nv; i++) {
        size[0] = fmaxf(size[0], fabsf(m->v[i].x - at[0]) + 1);
        size[1] = fmaxf(size[1], m->v[i].y - at[1] + 1);
    }
    *first = stood[k].v0 / 4 * 6;
    *count = (stood[k].v1 - stood[k].v0) / 4 * 6;
    return stood[k].solid && *first + *count <= m->ni;
}

/* How many target pixels a sprite pixel is, across and up, at a scale of
   `scale`. Once chosen it holds while the camera moves a little (no one grows
   fatter by a pixel's width in the shake of a blow), and both are the same
   where the pixels are as good as equal-sided. */
static void sprite_px(const s3d_view *v, float scale, float stretch, float *kx, float *ky)
{
    static struct { int w, h; float k; } was[4];
    static int next;
    int i = 0;
    while (i < 4 && (was[i].w != v->w || was[i].h != v->h))
        i++;
    if (i == 4) {
        i = next++ & 3;
        was[i].w = v->w, was[i].h = v->h, was[i].k = 0;
    }
    if (was[i].k < 1 || fabsf(scale - was[i].k) > 0.68f)
        was[i].k = fmaxf(1, floorf(scale + 0.5f));
    (void)stretch;
    *kx = *ky = was[i].k;   /* (square however steep the view: as it turned they would squat and stand up) */
}

void s3d_snap_sprites(const s3d_view *v, s3d_mesh *m)
{
    float to[3] = {v->at[0] - v->eye[0], v->at[1] - v->eye[1], v->at[2] - v->eye[2]};
    float focus = to[0] * v->fwd[0] + to[1] * v->fwd[1] + to[2] * v->fwd[2];
    if (v->focal <= 0 || focus <= 1)
        return;
    for (int k = 0; k < n_stood; k++) {
        float F[3] = {stood[k].x - v->eye[0], stood[k].y - v->eye[1], stood[k].z - v->eye[2]}, c[3];
        for (int j = 0; j < 3; j++) {
            const float *a = j == 0 ? v->right : j == 1 ? v->up : v->fwd;
            c[j] = F[0] * a[0] + F[1] * a[1] + F[2] * a[2];
        }
        if (c[2] <= 1)
            continue;
        float kx, ky;
        sprite_px(v, v->focal / focus, stood[k].stretch, &kx, &ky);
        float hw = 0.5f * (float)v->w, hh = 0.5f * (float)v->h;
        float sx = floorf(hw + v->focal * c[0] / c[2] + 0.5f) - hw;
        float sy = hh - floorf(hh - v->focal * c[1] / c[2] + 0.5f);
        for (int i = stood[k].v0; i < stood[k].v1 && i < m->nv; i++) {
            s3d_vertex *q = &m->v[i];
            float a = (sx + (q->x - stood[k].x) * kx) / v->focal;
            float b = (sy + (q->y - stood[k].y) / stood[k].stretch * ky) / v->focal;
            float d[3];
            for (int j = 0; j < 3; j++)
                d[j] = v->fwd[j] + a * v->right[j] + b * v->up[j];
            if (d[2] > -1e-3f)
                continue;
            float t = (q->z - v->eye[2]) / d[2];   /* where that pixel's ray meets its plane */
            q->x = v->eye[0] + t * d[0];
            q->y = v->eye[1] + t * d[1];
        }
    }
}

float s3d_sprite_place(const s3d_view *v, float stretch, const float foot[3], float x, float y, float near_, float out[3])
{
    float focus = 0, c[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++) {
        focus += (v->at[i] - v->eye[i]) * v->fwd[i];
        c[0] += (foot[i] - v->eye[i]) * v->right[i], c[1] += (foot[i] - v->eye[i]) * v->up[i], c[2] += (foot[i] - v->eye[i]) * v->fwd[i];
    }
    focus = focus < 1 ? 1 : focus, c[2] = c[2] < 1 ? 1 : c[2];
    float kx, ky;
    sprite_px(v, v->focal / focus, stretch, &kx, &ky);
    float d = c[2] - near_, a = c[0] / c[2] + x * kx / v->focal, b = c[1] / c[2] + y * ky / v->focal;
    for (int i = 0; i < 3; i++)
        out[i] = v->eye[i] + d * (v->fwd[i] + a * v->right[i] + b * v->up[i]);
    return kx * c[2] / v->focal;
}

/* How far object k's picture reaches below its foot point, the same all
   through a walk: a step that reaches a pixel or two less doesn't let it
   down (its body would bob). */
static float steady_lift(const ct_scene *s, int k, float lift)
{
    static struct { float lift; int hold; uint32_t map; } was[CT_SCENE_MAX_OBJECTS];
    if (was[k].map != s->map_generation || lift >= was[k].lift || lift < was[k].lift - 2 ||
        was[k].hold <= 0) {
        was[k].map = s->map_generation;
        was[k].lift = lift;
        was[k].hold = 90;
    } else {
        was[k].hold--;
    }
    return was[k].lift;
}

/* The plane of the free-standing thing right over object o's picture, in
   whose opening it is; 0: none. */
static float hangs_at(const ct_scene *s, const ct_scene_object *o)
{
    int top = 999, x, y, size;
    for (int j = 0; j < o->n_pieces; j++)
        if (oam_visible(s, o->piece[j] & 127, &x, &y, &size) && y < top)
            top = y;
    for (int j = 0; !o->n_pieces && j < o->n_parts; j++)
        if (o->y - s->camera_y + o->part[j].dy < top)
            top = o->y - s->camera_y + o->part[j].dy;
    if (top == 999)
        return 0;
    x = o->x >> 3;
    y = (top + s->camera_y) >> 3;
    for (int r = y - 2; r <= y + 1; r++)
        for (int l = 0; l < 2; l++)
            if (r >= 0 && r < 2 * s->map_h && x >= 0 && x < 2 * s->map_w && SOLID(spots[l][r][x].kind) &&
                spots[l][r][x].h > 40 && spots[l][r][x].z > o->y + 12)
                return (float)spots[l][r][x].z - 8.0f;
    return 0;
}

/* Where the top of each object's picture came to be, as last drawn. */
static float tops[CT_SCENE_MAX_OBJECTS][2];
static void note_top(int k, int v0, const s3d_mesh *m)
{
    tops[k][0] = -1000;
    for (int j = v0; j < m->nv; j++)
        if (m->v[j].y > tops[k][0])
            tops[k][0] = m->v[j].y, tops[k][1] = m->v[j].z;
}
const float *s3d_top(int k)
{
    return tops[k];
}

/* How high the floor under object k lies; eased, as it steps from one floor
   straight to another where the game has no stairs. */
float s3d_ground(const ct_scene *s, int k)
{
    static struct { float h; uint32_t map; int x, y; } was[CT_SCENE_MAX_OBJECTS];
    if (!ctx_ok || !shaped || k < 0 || k >= s->n_objects || k >= CT_SCENE_MAX_OBJECTS)
        return 0;
    const ct_scene_object *o = &s->object[k];
    float to = ground_at(s, (float)o->x, (float)o->y - 1), d = to - was[k].h;
    if (was[k].map != s->map_generation || abs(o->x - was[k].x) + abs(o->y - was[k].y) > 24)
        was[k].h = to;
    else if (o->x != was[k].x || o->y != was[k].y || fabsf(d) > 0.01f)
        was[k].h += d > 2.5f ? 2.5f : d < -2.5f ? -2.5f : d;
    was[k].map = s->map_generation;
    was[k].x = o->x;
    was[k].y = o->y;
    return was[k].h;
}

void s3d_heights(const ct_scene *s, float *lo, float *hi)
{
    *lo = 0, *hi = 1;
    for (int y = 0; have_terrain && y <= 2 * s->map_h; y++)
        for (int x = 0; x <= 2 * s->map_w; x++) {
            *lo = ter_h[y][x] < *lo ? ter_h[y][x] : *lo;
            *hi = ter_h[y][x] > *hi ? ter_h[y][x] : *hi;
        }
}
float s3d_floor_at(const ct_scene *s, float x, float y)
{
    return ctx_ok && shaped ? ground_at(s, x, y) : 0.0f;
}

int s3d_underfoot(const ct_scene *s, float x, float y, float z, float rgb[3])
{
    int n = 0, px = (int)x, py = (int)(z - y), W = 16 * s->map_w, H = 16 * s->map_h;
    rgb[0] = rgb[1] = rgb[2] = 0;
    for (int j = -8; ctx_ok && j <= 12; j += 4)
        for (int i = -14; i <= 14; i += 4) {
            int u = px + i, v = py + j, c = u < 0 || v < 0 || u >= W || v >= H ? -1 : ground_color(s, u, v);
            if (c < 0)
                continue;
            for (int k = 0; k < 3; k++)
                rgb[k] += (float)(c >> 5 * k & 31) / 31;
            n++;
        }
    for (int k = 0; k < 3 && n; k++)
        rgb[k] /= (float)n;
    return n >= 8;
}

static int drawn_over(const ct_scene *s, int l, int x, int y, int prio)
{
    const ct_scene_layer *L = layer_of(s, l);
    uint16_t e = L ? L->tiles[y * CT_SCENE_STRIDE + x] : 0;
    return L && prio < 3 && (e & 0x2000) && !tile_empty(s, L, e);
}

/* How far object k has to come forward (it is only drawn as if nearer) so that
   no ground cuts into it: what of a landscape lies between it and the camera
   and is not drawn over it by the console, either. */
static float clear_of_ground(const ct_scene *s, int k, int prio, const s3d_params *p)
{
    const ct_scene_object *o = &s->object[k];
    float tilt = p->tilt > 0.2f ? p->tilt : 0.8f, up = cosf(tilt), to = sinf(tilt), need = 0;
    int l = 6, r = 6, top = 24;   /* how wide and high it is */
    for (int j = 0; j < o->n_pieces; j++) {
        int x, y, size;
        if (!oam_visible(s, o->piece[j] & 127, &x, &y, &size))
            continue;
        int a = o->x - (s->camera_x + x), t = (int)(o->y - s->camera_y) - y;
        l = a > l ? a : l;
        r = size - a > r ? size - a : r;
        top = t > top ? t : top;
    }
    l = l > 40 ? 40 : l;
    r = r > 40 ? 40 : r;
    float base = terrain_at(s, (float)o->x, (float)o->y - 1), foot = (float)o->y + base,
          high = p->stretch * (float)(top > 72 ? 72 : top);
    for (int dx = -l; dx <= r; dx += 4)
        for (int dy = -24; dy <= 72; dy += 4) {
            int x = o->x + dx, y = o->y + dy, tx = x >> 3, ty = y >> 3;
            if (x < 0 || y < 0 || tx >= 2 * s->map_w || ty >= 2 * s->map_h || ter_void[ty][tx])
                continue;
            float h = terrain_at(s, (float)x, (float)y), n = ((float)y + h - foot) / to, at = h - n * up - base;
            if (n <= need || n > 120 || at < -2 || at > high)
                continue;
            if (!drawn_over(s, 0, tx, ty, prio) && !drawn_over(s, 1, tx, ty, prio))
                need = n;
        }
    return need;
}

/* That, for who stays where they are, the most of all their poses: standing
   still they don't shift in depth as they breathe. */
static float steady_clear(const ct_scene *s, int k, float need)
{
    static struct { int x, y; uint32_t map; float need; } was[CT_SCENE_MAX_OBJECTS];
    const ct_scene_object *o = &s->object[k];
    if (was[k].map != s->map_id || was[k].x != o->x || was[k].y != o->y || need > was[k].need)
        was[k].map = s->map_id, was[k].x = o->x, was[k].y = o->y, was[k].need = need;
    return was[k].need;
}

/* The most object k may come forward: not past what is made to be walked
   behind (leaves, an arch, the edge of a roof): what the console draws over it. */
static float behind_what(const ct_scene *s, int k, int prio, const s3d_params *p)
{
    const ct_scene_object *o = &s->object[k];
    float to = sinf(p->tilt > 0.2f ? p->tilt : 0.8f), foot = (float)o->y + s3d_ground(s, k), most = 1e9f;
    for (int dy = 2; dy < 40; dy += 6)
        for (int dx = -6; dx <= 6; dx += 6) {
            int x = (o->x + dx) >> 3, y = (o->y - dy) >> 3;
            if (o->x + dx < 0 || o->y - dy < 0 || x >= 2 * s->map_w || y >= 2 * s->map_h)
                continue;
            for (int l = 0; l < 2; l++) {
                const spot *q = &spots[l][y][x];
                if (!q->kind || q->kind == '_' || q->loose || !drawn_over(s, l, x, y, prio))
                    continue;
                float up = have_terrain ? ground_at(s, (float)(8 * x + 4), (float)(8 * y + 4)) : 0;
                float z = q->kind == 'f' || q->kind == 's' || q->kind == 'r' ? (float)q->z : (float)(8 * y + 8 + q->h) + up;
                float d = (z - foot) / to - 1.5f;
                if (d > 0 && d < most)
                    most = d;
            }
        }
    return most;
}

static int object_prio(const ct_scene *s, const ct_scene_object *o)
{
    int prio = 0;
    for (int j = 0; j < o->n_pieces; j++) {
        int pr = (s->oam[2 * (o->piece[j] & 127) + 1] >> 12) & 3;
        prio = pr > prio ? pr : prio;
    }
    for (int j = 0; o->n_parts && s->part_chr && j < o->n_parts; j++)
        prio = o->part[j].prio > prio ? o->part[j].prio : prio;
    return prio;
}

/* What glows on such a machine: its middle in the front layer, half as wide,
   half as high; 5 red, 6 blue; only what is darker than that; how far it shines. */
static const struct { uint16_t map; int16_t at[4]; uint8_t kind, dark, reach; } front_lamps[] = {
    {0x0DB, {128, 160, 8, 6}, 5, 255, 90},                                       /* its eye, */
    {0x0DB, {102, 157, 5, 3}, 6, 120, 60}, {0x0DB, {153, 157, 5, 3}, 6, 120, 60},   /* the slots beside it, */
    {0x0DB, {128, 139, 10, 6}, 6, 105, 70},                                      /* the grille over it, */
    {0x0DB, {76, 146, 3, 3}, 6, 105, 0}, {0x0DB, {179, 146, 3, 3}, 6, 105, 0},   /* its arms, */
    {0x0DB, {80, 161, 3, 2}, 6, 120, 0}, {0x0DB, {175, 161, 3, 2}, 6, 120, 0},
    {0x0DB, {128, 216, 4, 3}, 5, 255, 70},                                       /* and its foot */
};
static float awake;
static float cast_at[8][4];
static int n_cast;
static void cast(float x, float y, float z, float wide)
{
    if (n_cast < 8) {
        float *c = cast_at[n_cast++];
        c[0] = x, c[1] = y, c[2] = z, c[3] = wide;
    }
}
int s3d_cast(int k, float at[4])
{
    if (k >= n_cast)
        return 0;
    memcpy(at, cast_at[k], sizeof cast_at[k]);
    return 1;
}
static int since = 100000;
float s3d_awake(void) { return awake; }

/* A front layer that moves by itself (ct_scene.front_loose), a machine that
   comes down: all of it that hangs together with what the console shows, as
   one that stands there, of metal. */
static void stand_front(const ct_scene *s, const s3d_params *p, s3d_mesh *m)
{
    enum { N = CT_SCENE_STRIDE, LONG = 32 };
    static uint8_t in[N][N];
    static int16_t q[N * N][2];
    static uint32_t map;
    static float high_was;
    const ct_scene_layer *L = &s->layer[0];
    int W = 2 * s->map_w, H = 2 * s->map_h, n = 0, top = 0, x0 = N, x1 = -1, y0 = N, y1 = -1;
    if (!L->tiles || L->bpp != 4 || !s->cgram)
        return;
    memset(in, 0, sizeof in);
    for (int y = 0; y < H && y < N; y++)
        for (int x = 0; x < W && x < N; x++) {
            int sx = 8 * x + s->front_x - s->camera_x, sy = 8 * y + s->front_y - s->camera_y;
            if (sx > -8 && sy > -8 && sx < 256 && sy < 224 && !tile_empty(s, L, L->tiles[y * N + x]))
                in[y][x] = 1, q[top][0] = (int16_t)x, q[top++][1] = (int16_t)y;
        }
    for (; n < top; n++)
        for (int k = 0; k < 9; k++) {
            int x = q[n][0] + k % 3 - 1, y = q[n][1] + k / 3 - 1;
            if (x < 0 || y < 0 || x >= W || y >= H || x >= N || y >= N || in[y][x] || tile_empty(s, L, L->tiles[y * N + x]))
                continue;
            in[y][x] = 1, q[top][0] = (int16_t)x, q[top++][1] = (int16_t)y;
        }
    for (int k = 0; k < top; k++) {
        x0 = q[k][0] < x0 ? q[k][0] : x0, x1 = q[k][0] > x1 ? q[k][0] : x1;
        y0 = q[k][1] < y0 ? q[k][1] : y0, y1 = q[k][1] > y1 ? q[k][1] : y1;
    }
    if (map != s->map_generation)
        map = s->map_generation, high_was = 0;
    if (!top || x1 - x0 >= LONG || y1 - y0 >= LONG)
        return;
    /* its lowest pixel's row, and where that comes down */
    int low = 0;
    for (int k = 0; k < top; k++)
        for (int r = 7; r >= 0 && q[k][1] == y1; r--) {
            uint16_t e = L->tiles[q[k][1] * N + q[k][0]];
            uint32_t a = tile_addr(L, e) + (uint32_t)(e & 0x8000 ? 7 - r : r);
            if (s->vram[a & S3D_ADDR_MASK] | s->vram[(a + 8) & S3D_ADDR_MASK]) {
                low = r + 1 > low ? r + 1 : low;
                break;
            }
        }
    float foot = (float)(8 * y1 + low + s->front_y), high = s->front_land > s->front_y ? (float)(s->front_land - s->front_y) : 0, land = foot + high;
    float mid = 4.0f * (float)(x0 + x1 + 1) + (float)s->front_x, up = ctx_ok && shaped ? ground_at(s, mid, land - 1) : 0.0f, z = land + up;
    int v0 = m->nv;
    s3d_figure_begin();
    fig_who = standing = 63;
    for (int k = 0; k < top; k++) {
        uint16_t e = L->tiles[q[k][1] * N + q[k][0]];
        s3d_figure_look(&s->cgram[16 * (e >> 10 & 7)], s->map_id == 0x0DB ? 0x55555554u : 0);
        s3d_figure_add(s->vram, S3D_ADDR_MASK, tile_addr(L, e), 8 * (q[k][0] - x0), 8 * (q[k][1] - y0), e >> 14 & 1, e >> 15, 16);
    }
    for (size_t j = 0; j < sizeof front_lamps / sizeof *front_lamps; j++) {
        const int16_t *f = front_lamps[j].at;
        for (int v = -f[3]; v <= f[3] && front_lamps[j].map == s->map_id; v++)
            for (int u = -f[2]; u <= f[2]; u++) {
                int x = f[0] + u - 8 * x0 + FIG_AT, y = f[1] + v - 8 * y0 + FIG_AT;
                if (x > 0 && y > 0 && x < FIG && y < FIG && fig[y][x] && u * u * f[3] * f[3] + v * v * f[2] * f[2] <= f[2] * f[2] * f[3] * f[3] &&
                    fig_l[y][x] < front_lamps[j].dark)
                    fig_k[y][x] = front_lamps[j].kind;
            }
    }
    figure_on = 1;
    near_px = 0;
    for (int k = 0; k < top; k++) {
        uint16_t e = L->tiles[q[k][1] * N + q[k][0]];
        float tl[3] = {(float)(8 * q[k][0] + s->front_x), up + (land - (float)(8 * q[k][1] + s->front_y)) * p->stretch, z};
        const float U[3] = {1, 0, 0}, V[3] = {0, -p->stretch, 0};
        s3d_emit(m, tl, U, V, tile_addr(L, e) | (uint32_t)(e >> 10 & 7) << S3D_PAL_SHIFT | S3D_OF_MAP |
                                  (uint32_t)S3D_N_SPRITE << S3D_NORMAL_SHIFT | S3D_RAISED, e & 0x4000, e & 0x8000);
        set_cell(m, s3d_figure_cell(8 * (q[k][0] - x0), 8 * (q[k][1] - y0), e >> 14 & 1, e >> 15));
    }
    stand(v0, m, mid, up, z, p->stretch);
    figure_on = 0;
    if (high < 60)   /* (it grows dark under it as it comes) */
        cast(mid, up, z - 2, 4.0f * (float)(x1 - x0 + 1) * (1 - (high > 0 ? high : 0) / 60));
    /* It comes down dark; its eye opens with the blow, then breathes. */
    if (high < 1 && high_was >= 1) {
        since = 0;
        if (p->fx)
            s3d_fx_land(mid, up, z, 4.0f * (float)(x1 - x0 + 1));
    }
    high_was = high;
    since += since < 100000;
    float t_ = (float)since / 60.0f, on = high > 0 ? 0.25f : fminf(1, t_ * 2.5f) * (t_ < 0.5f && since / 3 % 2 ? 0.35f : 1.0f);
    awake = on * (1.0f + 0.16f * sinf(2.4f * t_)) + (high > 0 ? 0 : 0.9f * expf(-1.6f * fabsf(t_ - 0.55f) * (t_ < 0.55f ? 4 : 1)));
    for (size_t j = 0; p->fx && j < sizeof front_lamps / sizeof *front_lamps; j++) {
        const int16_t *f = front_lamps[j].at;
        if (front_lamps[j].map != s->map_id || !front_lamps[j].reach)
            continue;
        static const float ink[2][3] = {{1.0f, 0.16f, 0.07f}, {0.25f, 0.80f, 1.0f}};
        float x = (float)(f[0] + s->front_x), y = up + (land - (float)(f[1] + s->front_y)) * p->stretch;
        if (j == 0)   /* (the eye looks down at them) */
            s3d_fx_gaze(63, x, y, z + 4, 0, 1, ink[0], 1.5f * awake);
        s3d_fx_shine(x, y, z + 10, ink[front_lamps[j].kind == 6], 0.55f * awake, front_lamps[j].reach);
    }
}

const uint8_t *s3d_craft(const ct_scene *s)
{
    static uint8_t px[FORM_ROOM][4], mask[FORM_ROOM];
    static float l[FORM_ROOM], d[FORM_ROOM];
    static int8_t n[2 * FORM_ROOM];
    enum { C = S3D_CRAFT };
    const ct_scene_layer *L = &s->layer[0];
    if (s->mode != CT_SCENE_FIELD || (s->map_id != 0x16E && s->map_id != 0x0F3 && !s->cabin) || !L->tiles || !L->present || L->bpp != 4 || !s->cgram || !s->vram)
        return NULL;
    memset(px, 0, sizeof px);
    memset(mask, 0, sizeof mask);
    int x0 = C, x1 = -1;
    for (int y = 0; y < C && y < 16 * s->map_h; y++)
        for (int x = 0; x < C && x < 16 * s->map_w; x++) {
            uint16_t e = L->tiles[y / 8 * CT_SCENE_STRIDE + x / 8];
            int r = e & 0x8000 ? 7 - (y & 7) : y & 7, b = e & 0x4000 ? x & 7 : 7 - (x & 7), k = y * C + x;
            uint32_t a = tile_addr(L, e) + (uint32_t)r;
            unsigned q0 = s->vram[a & S3D_ADDR_MASK], q1 = s->vram[(a + 8) & S3D_ADDR_MASK];
            unsigned i = (q0 >> b & 1) | (q0 >> (8 + b) & 1) << 1 | (q1 >> b & 1) << 2 | (q1 >> (8 + b) & 1) << 3;
            if (!i)
                continue;
            uint16_t c = s->cgram[16 * (e >> 10 & 7) + i];
            float R = (float)(c & 31) / 31, G = (float)(c >> 5 & 31) / 31, B = (float)(c >> 10 & 31) / 31;
            mask[k] = 1;
            l[k] = cbrtf(0.21f * powf(R, 2.2f) + 0.72f * powf(G, 2.2f) + 0.07f * powf(B, 2.2f));
            px[k][3] = s->map_id == 0x16E && R > 0.78f && B < 0.43f ? 3 : 2;   /* (its engines' fire; metal) */
            x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1;
        }
    if (x1 < x0)
        return NULL;
    form_of(mask, l, C, C, d, n);
    /* Its body stands higher than its wings, and keeps the light from one of them. */
    float mid = 0.5f * (float)(x0 + x1);
    for (int y = 0; y < C; y++)
        for (int x = 0; x < C; x++) {
            float u = fabsf((float)x - mid) / 36;
            d[y * C + x] += mask[y * C + x] && u < 1 ? 20 * sqrtf(1 - u * u) : 0;
        }
    for (int y = 0; y < C; y++)
        for (int x = 0; x < C; x++) {
            int k = y * C + x;
            if (!mask[k])
                continue;
            for (int j = 2; j < 44 && !px[k][0]; j++) {
                int u = x - j, v = y - j * 2 / 5;
                px[k][0] = u >= 0 && v >= 0 && d[v * C + u] > d[k] + 2 + 0.55f * (float)j;
            }
            px[k][1] = (uint8_t)(128 + n[2 * k]), px[k][2] = (uint8_t)(128 + n[2 * k + 1]);
        }
    return px[0];
}

#include "scene3d_hung.h"

int s3d_build_sprites(const ct_scene *s, const s3d_params *p, s3d_mesh *m)
{
    float clear[CT_SCENE_MAX_OBJECTS] = {0};
    n_stood = n_cast = 0;
    s3d_edges_begin();
    m->nv = m->ni = m->ni_floor = 0;
    oom = 0;
    if (s->mode != CT_SCENE_FIELD || !s->oam || !s->vram)
        return 0;
    uint8_t owned[128] = {0}, off[128];
    for (int e = 0; e < 128; e++)   /* (flat on the screen, as a picture there) */
        off[e] = owned[e] = (s->sprite_off[e / 32] | s->sprite_gone[e / 32]) >> (e % 32) & 1;
    for (int e = 0; s->battle && e < 128; e++) {   /* the flat shadow of what is in the air: a real one */
        int x, y, size;
        if (off[e] || (s->oam[2 * e + 1] & 0xFFF) != 0x202 || !oam_visible(s, e, &x, &y, &size))
            continue;
        float mid = (float)(s->camera_x + x + size / 2), low = (float)(s->camera_y + y + size - 1);
        float up = ctx_ok && shaped ? ground_at(s, mid, low) : 0.0f;
        cast(mid, up, low - 3 + up, (float)size + 6);
        off[e] = owned[e] = 1;
    }
    s3d_fx_begin(s);
    if (p->fx)
        s3d_spell_look(s);
    if (p->fx && ctx_ok && shaped && have_terrain)
        spray_falls(s);
    int in_land = ctx_ok && shaped && have_terrain;
    for (int k = 0; in_land && k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++)
        if (s->object[k].n_pieces || (s->object[k].n_parts && s->part_chr))
            clear[k] = steady_clear(s, k, clear_of_ground(s, k, object_prio(s, &s->object[k]), p));
    /* Whoever stands before another stays before them. */
    float back[CT_SCENE_MAX_OBJECTS];
    memcpy(back, clear, sizeof back);
    for (int k = 0; in_land && k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++)
        for (int j = 0; j < s->n_objects && j < CT_SCENE_MAX_OBJECTS; j++) {
            const ct_scene_object *a = &s->object[k], *b = &s->object[j];
            if (back[j] > 0 && a->y >= b->y && abs(a->x - b->x) < 64) {
                float d = back[j] - ((float)(a->y - b->y) + s3d_ground(s, k) - s3d_ground(s, j));
                if (d > clear[k])
                    clear[k] = d;
            }
        }
    /* (and who stands still doesn't shift as others come and go behind them) */
    for (int k = 0; in_land && !s->battle && k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++) {
        static struct { int x, y; uint32_t map; float at; } stood[CT_SCENE_MAX_OBJECTS];
        const ct_scene_object *o = &s->object[k];
        if (stood[k].map == s->map_id && stood[k].x == o->x && stood[k].y == o->y)
            clear[k] = clear[k] > stood[k].at + 1 ? stood[k].at + 1 : clear[k] < stood[k].at ? stood[k].at : clear[k];
        stood[k].map = s->map_id, stood[k].x = o->x, stood[k].y = o->y, stood[k].at = clear[k];
    }
    /* Where two overlap and the console draws the one further back over the
       other (someone up on a machine), it is in front here too. */
    float over[CT_SCENE_MAX_OBJECTS] = {0};
    int box[CT_SCENE_MAX_OBJECTS][4], first[CT_SCENE_MAX_OBJECTS];
    for (int k = 0; k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++) {
        const ct_scene_object *o = &s->object[k];
        int *b = box[k], x, y, size;
        b[0] = b[1] = 999, b[2] = b[3] = -999, first[k] = 128;
        for (int j = 0; j < o->n_pieces; j++) {
            int e = o->piece[j] & 127;
            if (!oam_visible(s, e, &x, &y, &size))
                continue;
            first[k] = e < first[k] ? e : first[k];
            b[0] = x < b[0] ? x : b[0], b[1] = y < b[1] ? y : b[1];
            b[2] = x + size > b[2] ? x + size : b[2], b[3] = y + size > b[3] ? y + size : b[3];
        }
    }
    for (int k = 0; k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++)
        for (int j = 0; j < s->n_objects && j < CT_SCENE_MAX_OBJECTS; j++) {
            const ct_scene_object *a = &s->object[k], *b = &s->object[j];
            if (k == j || first[k] > 127 || first[j] > 127 || a->y >= b->y || b->y - a->y > 64 ||
                box[k][0] + 4 >= box[j][2] || box[j][0] + 4 >= box[k][2] || box[k][1] + 4 >= box[j][3] || box[j][1] + 4 >= box[k][3])
                continue;
            int pa = object_prio(s, a), pb = object_prio(s, b);
            if (pa < pb || (pa == pb && first[k] > first[j]))
                continue;
            /* (People keep to their own ground: who stands still isn't drawn
               nearer as another walks up to them, whatever their priorities,
               which are for the map's tiles. Only who is up on something
               large, or what is held right before someone.) */
            if (!s->battle && (b->party || (box[j][2] - box[j][0] <= 40 && box[j][3] - box[j][1] <= 48)) && (pa > pb || b->y - a->y > 8))
                continue;
            float d = (float)(b->y - a->y) + s3d_ground(s, j) - s3d_ground(s, k) + 2;
            over[k] = d > over[k] ? d : over[k];
        }
    for (int k = 0; k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++) {
        const ct_scene_object *o = &s->object[k];
        int parts = o->n_parts && s->part_chr;
        if (!o->n_pieces && !parts)
            continue;
        int foot_sy = (int)(o->y - s->camera_y);
        /* The sprite's lowest drawn row stands on the floor, never under it. */
        int bottom = -100000;
        if (parts && (bottom = parts_bottom(s, k)) != -100000)
            bottom += foot_sy;
        for (int j = 0; !parts && j < o->n_pieces; j++) {
            int b = drawn_bottom(s, o->piece[j] & 127);
            if (b > bottom)
                bottom = b;
        }
        for (int j = 0; !parts && bottom == -100000 && j < o->n_pieces; j++) {   /* nothing drawn: its box */
            int x, y, size;
            if (oam_visible(s, o->piece[j] & 127, &x, &y, &size))
                bottom = y + size;
        }
        if (parts)
            for (int j = 0; j < o->n_pieces; j++)
                owned[o->piece[j] & 127] = 1;
        if (bottom == -100000)
            continue;
        float lift = bottom > foot_sy ? (float)(bottom - foot_sy) : 0.0f;
        lift = steady_lift(s, k, lift) - (float)o->z;
        if (lift < 0)
            lift = 0;
        /* (Who leaps at a foe that is raised so goes up with it.) */
        static float raised[CT_SCENE_MAX_OBJECTS];
        raised[k] = s->battle ? lift : 0;
        for (int j = 3; s->battle && k < 3 && bottom < foot_sy - 4 && j < 11 && j < s->n_objects; j++)
            if (first[j] < 128 && first[k] < 128 && raised[j] > lift && box[j][0] < box[k][2] && box[j][2] > box[k][0] &&
                box[j][1] < box[k][3] && box[j][3] > box[k][1])
                lift = raised[j];
        int v0 = m->nv;
        /* Standing in a raised cell: the console drew it over the wall
           there if its priority beats the wall's tiles (always for
           priority 3; for less, unless they are overhead tiles). Then it
           stands in front of the wall, or on top of it, raised so its
           screen row stays where the console had it. */
        float ground = ctx_ok && shaped ? s3d_ground(s, k) : 0.0f, foot_z = (float)o->y + ground, base_y = ground;
        int climbs = 0;   /* on stairs to the side: there its banister is before it, its wall behind */
        if (ctx_ok && shaped && have_levels && !have_terrain && !s->battle)
            foot_z += flight_middle((float)o->x, (float)o->y, &climbs);
        int cx = o->x / 16, cy = o->y / 16, prio = object_prio(s, o);
        int tent = ctx_ok && shaped ? tent_at(o->x, o->y) : -1;
        const spot *on = ctx_ok && shaped && tent < 0 ? spot_under(s, o->x, o->y - 1) : NULL;
        lying = on && on->kind == 'b' ? on->h : 0;
        /* On a platform: a stage, a table, a bed. Not on a wall's or a hedge's
           top: whoever is there walks behind it, on the ground. Nor on one the
           console draws over people who can walk there. */
        float ahead = 0;   /* how far it comes forward without moving */
        if (on && (on->kind == 'b' ||
                   (on->kind == 't' &&
                    (prio == 3 || s->cells[cy * CT_SCENE_MAX_CELLS + cx].cls == CT_CELL_SOLID ||
                     !(s->cells[cy * CT_SCENE_MAX_CELLS + cx].flags & CT_CELL_OVERHEAD))))) {
            foot_z = (float)(o->y + on->h);
            base_y = on->h;
        } else if (tent >= 0) {
            if (foot_z > 8.0f * (float)tents[tent].y + 86)
                foot_z = 8.0f * (float)tents[tent].y + 86;   /* inside, behind its edge */
        } else if (ctx_ok && shaped) {
            /* Where the console drew it over what now stands in front of it (its
               feet reach a wall's foot, the edge of a stall over the man inside),
               it is drawn over that here too, where it stands. */
            /* (In a fight all of it, however large: half a giant isn't behind a
               railing the other half stands before.) */
            int tall = 32, left = -6, right = 6, most = 40;
            if (s->battle && first[k] < 128) {
                tall = foot_sy - box[k][1] - 4 > 32 ? foot_sy - box[k][1] - 4 : 32;
                left = box[k][0] + 6 + (int)s->camera_x - o->x < left ? box[k][0] + 6 + (int)s->camera_x - o->x : left;
                right = box[k][2] - 6 + (int)s->camera_x - o->x > right ? box[k][2] - 6 + (int)s->camera_x - o->x : right;
                most = 96;
            }
            for (int dy = 1; dy < tall; dy += 6)
                for (int dx = left; dx <= right; dx += 6) {
                    int tx = (o->x + dx) >> 3, ty = (o->y - dy) >> 3;
                    if (tx < 0 || ty < 0 || tx >= 2 * s->map_w || ty >= 2 * s->map_h)
                        continue;
                    for (int l = 0; l < 2; l++) {
                        const spot *q = &spots[l][ty][tx];
                        if (!q->kind || q->kind == '_' || q->loose ||
                            (prio < 3 && s->layer[l].tiles[ty * CT_SCENE_STRIDE + tx] & 0x2000))
                            continue;
                        float d = (q->kind == 'f' || q->kind == 's' || q->kind == 'r'
                                       ? (float)q->z : (float)(8 * ty + 8 + q->h)) - foot_z;
                        if (d > ahead && d <= (float)most)
                            ahead = d;
                    }
                }
        }
        if (ctx_ok && shaped && tent < 0 && base_y == ground) {   /* it hangs under one of the map's (a bell in its arch) */
            float z = hangs_at(s, o);
            if (z > foot_z) {
                base_y += z - foot_z;
                foot_z = z;
            }
        }
        ahead = over[k] > ahead ? over[k] : ahead;
        ahead = climbs ? 0 : ahead;
        near_px = ahead > 0 ? 1.5f * ahead + 3 : 0;
        if (clear[k] > 0 && clear[k] + 3 > near_px)
            near_px = clear[k] + 3;
        if (near_px > 0 && ctx_ok && shaped && tent < 0) {
            float most = behind_what(s, k, prio, p);
            near_px = near_px > most ? most : near_px;
        }
        if (o->top)
            near_px = 160;
        if (ctx_ok && !shaped && cx >= 0 && cy >= 0 && cx < s->map_w && cy < s->map_h &&
            ctx.run_b[cy][cx] >= 0 &&
            (prio == 3 || s->cells[cy * CT_SCENE_MAX_CELLS + cx].raw == 0x1E ||
             !(s->cells[cy * CT_SCENE_MAX_CELLS + cx].flags & CT_CELL_OVERHEAD))) {
            int b = ctx.run_b[cy][cx], h = ctx.run_h[cy][cx];
            float up = b - cy < h ? (float)((b + 1) * 16 + 2 - o->y) : (float)(h * 16);
            foot_z += up;
            base_y = up;
        }
        if (s->vista && o->y < s->vista->foot) {   /* before the picture, as high as it is there */
            float at[3];
            s3d_vista_point(s, (float)o->x, (float)o->y, at);
            base_y = at[1];
            foot_z = at[2] > (float)s->vista->foot - 20 ? at[2] + 4 : (float)s->vista->foot - 16;
        }
        /* Another part of what has been placed already (a tank's head): where that is. */
        static struct { float lift, foot_z, base_y, near_px; } put[CT_SCENE_MAX_OBJECTS];
        int lead = s->battle ? 0 : who_is(s, o) - 1;
        if (lead > 0 && lead < k)
            lift = put[lead].lift, foot_z = put[lead].foot_z, base_y = put[lead].base_y, near_px = put[lead].near_px;
        put[k].lift = lift, put[k].foot_z = foot_z, put[k].base_y = base_y, put[k].near_px = near_px;
        if (o->fx > CT_FX_SHINE && p->fx &&
            ((!prio && o->fx != CT_FX_GATE) ||   /* behind it all: not to be seen */
             s3d_fx_object(s, k, foot_z, base_y, p->stretch))) {
            for (int j = 0; j < o->n_pieces; j++)
                owned[o->piece[j] & 127] = 1;
            continue;
        }
        if (o->fx == CT_FX_SPARKS)   /* (on the near side of what strikes: that is a solid) */
            foot_z += 5, near_px += 5;
        if (!lying && emit_hung(s, m, k, foot_sy, parts, foot_z, base_y + lift * p->stretch, p->stretch, near_px)) {
            note_top(k, v0, m);
            for (int j = 0; j < o->n_pieces; j++)
                owned[o->piece[j] & 127] = 1;
            continue;
        }
        if (s->cabin && s->back_tiles && prio < 3 && o->n_pieces) {
            lying = UNDER_HULL;
            figure_on = 0;
            near_px = 0;
            for (int j = 0; j < o->n_pieces; j++) {
                if (!off[o->piece[j] & 127])
                    emit_piece(s, m, o->piece[j], foot_z, base_y, foot_sy, lift, p->stretch);
                owned[o->piece[j] & 127] = 1;
            }
            lying = 0;
            continue;
        }
        if (s3d_spell_takes(k) && p->fx) {      /* (scene3d_spell.c makes it, and its light) */
            for (int j = 0; j < o->n_pieces; j++)
                owned[o->piece[j] & 127] = 1;
            continue;
        }
        figure_on = !o->fx && !o->lights;
        standing = who_is(s, o);
        s3d_sprite_image im;
        int whole_pic = sprite_hook && sprite_hook(sprite_hook_user, s, k, &im);
        if (o->eyes && o->party && (o->n_pieces || o->n_parts) && p->fx && !lying && o->facing <= 3)
        {
            static const float way[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}}, green[3] = {120 / 255.0f, 1, 205 / 255.0f};
            s3d_fx_gaze(k, (float)o->x, base_y + 24 * p->stretch, foot_z, way[o->facing][0], way[o->facing][1], green, 1.5f);
        }
        if (parts && !whole_pic) {
            emit_parts(s, m, k, foot_z, base_y, lift, p->stretch);
            for (int j = v0; j < m->nv && o->fx && p->fx; j++)
                m->v[j].tile |= S3D_SHINE;
            stand(v0, m, (float)o->x, base_y, foot_z, p->stretch);
            note_top(k, v0, m);
            continue;
        }
        if (whole_pic) {
            /* one quad for the whole picture, where its entries would be */
            float st = p->stretch, h = (float)(foot_sy - im.y) + lift;
            float tl[3] = {(float)(s->camera_x + im.x), base_y + h * st,
                           foot_z + (float)(127 - (o->n_pieces ? o->piece[0] : k)) * 0.004f};
            const float U[3] = {(float)im.w / 8.0f, 0, 0};
            float V[3] = {0, -st * (float)im.h / 8.0f, 0};
            if (lying) {   /* on a bed: flat there, as its pieces would be (emit_sprite_quad) */
                float push = (float)(127 - (o->n_pieces ? o->piece[0] : k)) * 0.004f;
                tl[1] = (float)lying + 0.3f + push, tl[2] = (float)(s->camera_y + im.y + lying);
                V[1] = 0, V[2] = (float)im.h / 8.0f;
            }
            /* In strips as high as a tile: seen from above it is further away at
               its feet, and one tall quad would squeeze the pixels there. */
            for (int y0 = 0; y0 < im.h; y0 += 8) {
                int y1 = y0 + 8 < im.h ? y0 + 8 : im.h, q0 = m->nv;
                float a = (float)y0 / (float)im.h, b = (float)y1 / (float)im.h, at[3], W[3];
                for (int i = 0; i < 3; i++)
                    at[i] = tl[i] + 8 * a * V[i], W[i] = (b - a) * V[i];
                s3d_emit(m, at, U, W,
                         (im.tile & (S3D_PACKED | S3D_ENTRY_MASK)) | S3D_OBJ |
                             (uint32_t)S3D_N_SPRITE << S3D_NORMAL_SHIFT | S3D_RAISED |
                             (s3d_hole && s->battle && prio < 2 ? S3D_SUNK : 0),
                         im.hflip, 0);
                for (int i = q0; i < m->nv; i++) {
                    float t = i - q0 < 2 ? a : b;
                    m->v[i].v = 8 * (im.vflip ? 1 - t : t);
                }
            }
            stand(v0, m, (float)o->x, base_y, foot_z, p->stretch);
            note_top(k, v0, m);
            for (int j = 0; j < o->n_pieces; j++)
                owned[o->piece[j] & 127] = 1;
            if (o->eyes && !o->party && p->fx && !lying)
                light_eyes(s, o, k, foot_z, base_y, foot_sy, lift, st);
            if (lying)   /* and its blanket over it */
                emit_cover(s, m, o, foot_z, base_y, foot_sy, lift, p->stretch);
            continue;
        }
        if (figure_on)
            figure_of(s, o);
        hit_set = o->hit;
        for (int j = 0; j < o->n_pieces; j++) {
            if (off[o->piece[j] & 127])
                continue;
            emit_piece(s, m, o->piece[j], foot_z, base_y, foot_sy, lift, p->stretch);
            owned[o->piece[j] & 127] = 1;
        }
        hit_set = 0;
        unsigned set = s->oam[2 * (o->piece[0] & 127) + 1] >> 9 & 7;
        if (p->fx && (o->lights || o->hit || (s->battle && set >= 1 && set <= 3)))
            shine_of(s, o, foot_z, base_y, foot_sy, lift, p->stretch, o->lights || o->hit ? 1 : S3D_FX_COLOR);
        for (int j = v0; j < m->nv && o->fx && p->fx; j++)
            m->v[j].tile |= S3D_SHINE;
        if (o->eyes && !o->party && p->fx)
            light_eyes(s, o, k, foot_z, base_y, foot_sy, lift, p->stretch);
        stand(v0, m, (float)o->x, base_y, foot_z, p->stretch);
        note_top(k, v0, m);
        if (lying || (!shaped && !s->vista))   /* (elsewhere tiles would jump out as someone comes near) */
            emit_cover(s, m, o, foot_z, base_y, foot_sy, lift, p->stretch);
    }
    lying = 0;
    near_px = 0;
    figure_on = 0;
    if (s->front_loose)
        stand_front(s, p, m);
    /* The rest (effects, markers, bats): each stands at its own bottom edge;
       those of one picture, side by side in the same colors, as one. */
    struct { int x, y, size, of; } loose[128];
    for (int e = 0; e < 128; e++)
        loose[e].of = owned[e] || !oam_visible(s, e, &loose[e].x, &loose[e].y, &loose[e].size) ? -1 : e;
    for (int go = 1; go;) {
        go = 0;
        for (int e = 0; e < 128; e++)
            for (int i = 0; i < e && loose[e].of >= 0; i++)
                if (loose[i].of >= 0 && loose[i].of != loose[e].of && !((s->oam[2 * e + 1] ^ s->oam[2 * i + 1]) & 0x3E00) &&
                    loose[i].x <= loose[e].x + loose[e].size && loose[e].x <= loose[i].x + loose[i].size &&
                    loose[i].y <= loose[e].y + loose[e].size && loose[e].y <= loose[i].y + loose[i].size)
                    loose[e].of = loose[i].of = loose[e].of < loose[i].of ? loose[e].of : loose[i].of, go = 1;
    }
    for (int g = 0; g < 128; g++) {
        int x0 = 1 << 20, x1 = -(1 << 20), y1 = -(1 << 20), v0 = m->nv, back = 0;
        for (int e = g; e < 128; e++)
            if (loose[e].of == g) {
                x0 = loose[e].x < x0 ? loose[e].x : x0;
                x1 = loose[e].x + loose[e].size > x1 ? loose[e].x + loose[e].size : x1;
                y1 = loose[e].y + loose[e].size > y1 ? loose[e].y + loose[e].size : y1;
                back = (s->oam[2 * e + 1] >> 12 & 3) < 3;
            }
        if (x1 < x0)
            continue;
        float mid = (float)(s->camera_x + (x0 + x1) / 2);
        float up = ctx_ok && shaped ? ground_at(s, mid, (float)(s->camera_y + y1 - 1)) : 0.0f, z = (float)(s->camera_y + y1) + up;
        lying = s->cabin && s->back_tiles && back ? UNDER_HULL : 0;
        for (int e = g; e < 128; e++)
            if (loose[e].of == g)
                emit_piece(s, m, e, z, up, y1, 0.0f, p->stretch);
        stand(v0, m, mid, up, z, p->stretch);
        for (int i = v0; i < m->nv; i++)
            m->v[i].side = m->v[i].up = 0;
    }
    lying = 0;
    s3d_fx_end();
    return oom ? -1 : m->ni / 6;
}
