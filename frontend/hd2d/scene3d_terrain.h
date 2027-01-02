/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Mountains, for the map as shapes (part of scene3d.c: included by
 * scene3d_levels.h). Where a tileset's sheet marks rock faces, falling water
 * and ground, the map is one skin over the corners of its tiles: a corner h
 * high is h further south than its picture (row = z - height), so every
 * height gives the original's picture from the original's view.
 *
 * Ground between edges is level. A rock face n px long in the picture under
 * one floor and over another says the first is n higher (or less, where the
 * second is before the foot of it). All of that together, weighed, gives
 * each floor's height; what is between floors, faces above all, is laid
 * between them as steep as its length in the picture. */
enum { A_NONE, A_GROUND, A_ROCK, A_FALL, A_WATER, A_OVER };
static uint8_t ter_art[T][T];
static int16_t ter_reg[T][T];
static float ter_h[T + 1][T + 1];
static uint8_t ter_fix[T + 1][T + 1];
static uint8_t ter_void[T][T];            /* nothing there: the dark between caves */
static float ter_steep[T + 1][T + 1];   /* how much the water there falls, 0-1 */
#define MAX_TREG 1200
#define MAX_TPAIR 6000
static struct { int16_t a, b; uint16_t n, weak; uint8_t run[40]; } ter_pair[MAX_TPAIR];
static int n_tpair;

static int ter_class(const ct_scene *s, int x, int y)
{
    int best = A_NONE, most = 0;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        if (!L || !L->shapes || !spots[l][y][x].kind)
            continue;
        char k = L->shapes[y * CT_SCENE_STRIDE + x];
        int a = k == CT_SHAPE_ROCK ? A_ROCK : k == CT_SHAPE_FALL ? A_FALL : k == CT_SHAPE_WATER ? A_WATER
                : leaves[l][y][x] ? A_OVER : k == CT_SHAPE_FLOOR ? A_GROUND : A_NONE;
        int n = coverage(s, l, x, y);
        if (a != A_NONE && n > most + (l ? 24 : 0)) {
            best = a;
            most = n;
        }
    }
    return best;
}

static void ter_note(int a, int b, int run, int times)
{
    int k = 0;
    while (k < n_tpair && (ter_pair[k].a != a || ter_pair[k].b != b))
        k++;
    if (k == n_tpair) {
        if (n_tpair == MAX_TPAIR)
            return;
        memset(&ter_pair[n_tpair], 0, sizeof ter_pair[0]);
        ter_pair[n_tpair].a = (int16_t)a;
        ter_pair[n_tpair++].b = (int16_t)b;
    }
    if (run < 0) {
        ter_pair[k].weak++;
        return;
    }
    run = run > 39 ? 39 : run;
    ter_pair[k].n = (uint16_t)(ter_pair[k].n + times);
    int n = ter_pair[k].run[run] + times;
    ter_pair[k].run[run] = (uint8_t)(n > 255 ? 255 : n);
}

/* What the falls near throw up at their feet. */
static struct { int16_t x, y, high; } ter_feet[512];
static int n_feet;

static void find_feet(int W, int H)
{
    n_feet = 0;
    for (int y = 1; y < H; y++)
        for (int x = 0; x < W && n_feet < 512; x++) {
            if (ter_art[y - 1][x] != A_FALL || ter_art[y][x] != A_WATER)
                continue;
            int up = y - 1;
            while (up > 0 && ter_art[up - 1][x] == A_FALL)
                up--;
            float high = ter_h[up][x] - ter_h[y][x];
            if (high < 12)
                continue;
            ter_feet[n_feet].x = (int16_t)x;
            ter_feet[n_feet].y = (int16_t)y;
            ter_feet[n_feet++].high = (int16_t)high;
        }
}

static void spray_falls(const ct_scene *s)
{
    for (int k = 0; k < n_feet; k++) {
        int x = ter_feet[k].x, y = ter_feet[k].y;
        float h = 0.5f * (ter_h[y][x] + ter_h[y][x + 1]), dx = 8.0f * (float)x - (float)s->camera_x - 128;
        float dy = 8.0f * (float)y - (float)s->camera_y - 112;
        if (dx > -330 && dx < 330 && dy > -330 && dy < 230)
            s3d_fx_spray(8.0f * (float)x, h, 8.0f * (float)y + h, ter_feet[k].high);
    }
}

/* How steep the water lies at each corner, by the ground's own shape and by
   what is drawn on it, eased over a tile or so: it bends over an edge. */
static void find_steep(int W, int H)
{
    static float was[T + 1][T + 1];
    for (int y = 0; y <= H; y++)
        for (int x = 0; x <= W; x++) {
            int y0 = y > 0 ? y - 1 : y, y1 = y < H ? y + 1 : y, n = 0, falls = 0;
            float hy = (ter_h[y0][x] - ter_h[y1][x]) / (8.0f * (float)(y1 - y0));   /* 0: level, 1: upright */
            for (int k = 0; k < 4; k++) {
                int u = x - (k & 1), v = y - (k >> 1);
                if (u < 0 || v < 0 || u >= W || v >= H || (ter_art[v][u] != A_WATER && ter_art[v][u] != A_FALL))
                    continue;
                n++;
                falls += ter_art[v][u] == A_FALL;
            }
            hy = hy < 0 ? 0 : hy > 1 ? 1 : hy;
            ter_steep[y][x] = n ? 0.5f * hy + 0.5f * (float)falls / (float)n : -1.0f;   /* (-1: no water) */
        }
    for (int pass = 0; pass < 2; pass++) {
        memcpy(was, ter_steep, sizeof was);
        for (int y = 0; y <= H; y++)
            for (int x = 0; x <= W; x++) {
                float sum = 2 * was[y][x], w = 2;
                if (was[y][x] < 0)
                    continue;
                for (int k = 0; k < 4; k++) {
                    int u = x + (k == 0) - (k == 1), v = y + (k == 2) - (k == 3);
                    if (u < 0 || v < 0 || u > W || v > H || was[v][u] < 0)
                        continue;
                    sum += was[v][u];
                    w++;
                }
                ter_steep[y][x] = sum / w;
            }
    }
}

/* Each corner between the floors settles to its neighbours, a face's height
   apart where a face is between them. */
static int is_void(int x, int y, int W, int H)
{
    return x < 0 || y < 0 || x >= W || y >= H || ter_void[y][x];
}

static int void_tile(const ct_scene *s, int x, int y)
{
    if (s->sky)   /* (no caves) */
        return 0;
    uint16_t b = s->cgram[0];
    int dark = (b & 31) + (b >> 5 & 31) + (b >> 10 & 31) < 24;   /* (nothing drawn: what is behind it all) */
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        uint16_t e = L ? L->tiles[y * CT_SCENE_STRIDE + x] : 0;
        if (!L || tile_empty(s, L, e))
            continue;
        if (!plain_under(s, L, e, 24))
            return 0;
        const ct_scene_layer *B = layer_of(s, 1);
        if (l || !B || (e & 0x2000u) || !(B->tiles[y * CT_SCENE_STRIDE + x] & 0x2000u))
            return 1;   /* (whatever is behind it) */
        dark = 1;
    }
    return dark;
}

/* Only where there is much of it: a hollow in a rock is dark, too. */
static void find_void(const ct_scene *s, int W, int H)
{
    static uint16_t q[T * T];
    static uint8_t seen[T][T];
    memset(seen, 0, sizeof seen);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            ter_void[y][x] = (uint8_t)void_tile(s, x, y);
    for (int i = 0; i < W * H; i++) {
        int n = 0, top = 0;
        if (!ter_void[i / W][i % W] || seen[i / W][i % W])
            continue;
        seen[i / W][i % W] = 1;
        q[top++] = (uint16_t)(i / W * T + i % W);
        while (n < top) {
            int x = q[n] % T, y = q[n] / T;
            n++;
            for (int d = 0; d < 4; d++) {
                int u = x + (d == 0) - (d == 1), v = y + (d == 2) - (d == 3);
                if (u < 0 || v < 0 || u >= W || v >= H || !ter_void[v][u] || seen[v][u])
                    continue;
                seen[v][u] = 1;
                q[top++] = (uint16_t)(v * T + u);
            }
        }
        for (n = 0; top < 48 && n < top; n++)
            ter_void[q[n] / T][q[n] % T] = 0;
    }
}

/* A dark color much of the map is filled with, tile after tile, and no more
   in them: no floor anyone painted. */
static int filled_dark(const ct_scene *s, uint16_t *color)
{
    static uint32_t map = ~0u, gen;
    static uint16_t was;
    static int found;
    if (s->mode != CT_SCENE_FIELD || !s->vram || !s->cgram || s->front || s->battle)
        return 0;
    if (map != s->map_id || gen != s->map_generation) {
        static uint16_t n[0x8000 / 8];   /* by address and palette */
        memset(n, 0, sizeof n);
        map = s->map_id, gen = s->map_generation, found = 0;
        int most = 0, all = 4 * s->map_w * s->map_h;
        for (int l = 0; l < 2; l++)
            for (int i = 0; i < all; i++) {
                const ct_scene_layer *L = layer_of(s, l);
                uint16_t e = L ? L->tiles[i / (2 * s->map_w) * CT_SCENE_STRIDE + i % (2 * s->map_w)] : 0;
                int k = (e & 0x3FF) | (e >> 10 & 3) << 10;
                if (!L || ++n[k] <= most || n[k] < 64 || tile_empty(s, L, e) || !plain_under(s, L, e, 16))
                    continue;
                uint32_t a = tile_addr(L, e);
                unsigned c = 0;
                for (int p = 0; p < 4; p++)
                    c |= (s->vram[(a + (p >> 1) * 8u) & S3D_ADDR_MASK] >> (8 * (p & 1)) & 1u) << p;
                uint16_t v = s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF];
                if ((v & 31) + (v >> 5 & 31) + (v >> 10 & 31) < 12)
                    most = n[k], was = v;
            }
        found = most * 9 > all;
    }
    *color = was;
    return found;
}

/* The color around the map: as its void is. */
int s3d_around_color(const ct_scene *s, uint16_t *color)
{
    if (s3d_void_color(s, color))
        return 1;
    if (!have_terrain || s->mode != CT_SCENE_FIELD || !s->vram || !s->cgram)
        return filled_dark(s, color);
    for (int y = 0; y < 2 * s->map_h; y++)
        for (int x = 0; x < 2 * s->map_w; x++)
            for (int l = 0; ter_void[y][x] && l < 2; l++) {
                const ct_scene_layer *L = layer_of(s, l);
                uint16_t e = L ? L->tiles[y * CT_SCENE_STRIDE + x] : 0;
                if (!L || tile_empty(s, L, e))
                    continue;
                uint32_t a = tile_addr(L, e);
                unsigned c = 0;
                for (int p = 0; p < 4; p++)
                    c |= (s->vram[(a + (p >> 1) * 8u) & S3D_ADDR_MASK] >> (8 * (p & 1)) & 1u) << p;
                *color = s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF];
                return 1;
            }
    return filled_dark(s, color);
}

/* Whether the void is within r tiles. */
static int by_void(int x, int y, int r, int W, int H)
{
    for (int v = y - r; v <= y + r; v++)
        for (int u = x - r; u <= x + r; u++)
            if (u >= 0 && v >= 0 && u < W && v < H && ter_void[v][u])
                return 1;
    return 0;
}

static void settle(int W, int H, int passes)
{
    /* Each free corner and the four about it, how much each counts, once. */
    static struct { float *h, *by[4], k[4], add[4], w; } free_[(T + 1) * (T + 1)];
    int n = 0;
    for (int y = 0; y <= H; y++)
        for (int x = 0; x <= W; x++) {
            if (ter_fix[y][x])
                continue;
            float w = 0, *h = &ter_h[y][x];
            free_[n].h = h;
            for (int d = -1, j = 0; d <= 1; d += 2, j++) {   /* up and down the picture */
                int t = d < 0 ? y - 1 : y;       /* the tile row between */
                free_[n].by[j] = h, free_[n].k[j] = free_[n].add[j] = 0;
                if (y + d < 0 || y + d > H)
                    continue;
                if (is_void(x - 1, t, W, H) && is_void(x, t, W, H))   /* (nothing joins them) */
                    continue;
                int face = 0;
                for (int i = -1; i <= 0; i++)
                    if (x + i >= 0 && x + i < W && t < H)
                        face += ter_art[t][x + i] == A_ROCK || ter_art[t][x + i] == A_FALL;
                free_[n].by[j] = &ter_h[y + d][x];
                free_[n].k[j] = face ? 1.0f : 0.5f;
                free_[n].add[j] = 4.0f * (float)(face * d);   /* (north: higher) */
                w += free_[n].k[j];
            }
            for (int d = -1, j = 2; d <= 1; d += 2, j++) {
                free_[n].by[j] = h, free_[n].k[j] = free_[n].add[j] = 0;
                if (x + d >= 0 && x + d <= W && !(is_void(d < 0 ? x - 1 : x, y - 1, W, H) && is_void(d < 0 ? x - 1 : x, y, W, H))) {
                    free_[n].by[j] = &ter_h[y][x + d];
                    free_[n].k[j] = 1.2f;   /* (much: nothing drawn is bent sideways) */
                    w += 1.2f;
                }
            }
            free_[n].w = w;
            n += w > 0;
        }
    float most = 1;
    int pass = 0;
    for (; pass < passes && most > 0.003f; pass++) {
        most = 0;
        for (int i = 0; i < n; i++) {
            float v = 0;
            for (int j = 0; j < 4; j++)
                v += free_[i].k[j] * (*free_[i].by[j] + free_[i].add[j]);
            v = 1.8f * (v / free_[i].w - *free_[i].h);
            *free_[i].h += v;
            most = fmaxf(most, fabsf(v));
        }
    }
}

/* Each fall is one straight sheet, as high in a row on one side as on the
   other: water drawn straight falls straight. One with ledges in it keeps
   them, row by row. */
static void straight_falls(int W, int H)
{
    static uint8_t seen[T][T], mine[T + 1][T + 1];
    static uint16_t q[T * T];
    static float row[T + 1], cnt[T + 1];
    memset(seen, 0, sizeof seen);
    for (int i = 0; i < W * H; i++) {
        int n = 0, top = 0;
        if (seen[i / W][i % W] || ter_art[i / W][i % W] != A_FALL)
            continue;
        q[top++] = (uint16_t)(i / W * T + i % W);
        seen[i / W][i % W] = 1;
        while (n < top) {
            int x = q[n] % T, y = q[n] / T;
            n++;
            for (int k = 0; k < 4; k++) {
                int u = x + (k == 0) - (k == 1), v = y + (k == 2) - (k == 3);
                if (u < 0 || v < 0 || u >= W || v >= H || seen[v][u] || ter_art[v][u] != A_FALL)
                    continue;
                seen[v][u] = 1;
                q[top++] = (uint16_t)(v * T + u);
            }
        }
        if (top < 6)
            continue;
        memset(mine, 0, sizeof mine);
        memset(row, 0, sizeof row);
        memset(cnt, 0, sizeof cnt);
        int y0 = H, y1 = 0;
        for (int k = 0; k < top; k++)
            for (int c = 0; c < 4; c++) {
                int u = q[k] % T + (c & 1), v = q[k] / T + (c >> 1);
                if (mine[v][u])
                    continue;
                mine[v][u] = 1;
                row[v] += ter_h[v][u];
                cnt[v] += 1;
                y0 = v < y0 ? v : y0;
                y1 = v > y1 ? v : y1;
            }
        float sw = 0, sy = 0, sh = 0, syy = 0, syh = 0, off = 0;
        for (int y = y0; y <= y1; y++) {
            row[y] /= cnt[y];   /* (connected: every row has some) */
            sw += 1;
            sy += (float)y;
            sh += row[y];
            syy += (float)y * (float)y;
            syh += (float)y * row[y];
        }
        float d = sw * syy - sy * sy, b = d > 0 ? (sw * syh - sy * sh) / d : 0, a = (sh - b * sy) / sw;
        for (int y = y0; y <= y1; y++)
            off = fmaxf(off, fabsf(row[y] - a - b * (float)y));
        for (int y = y0 + 1; y <= y1; y++)   /* (water does not climb) */
            row[y] = fminf(row[y], row[y - 1]);
        int even = off < 10 && b <= 0 && b >= -8;
        for (int v = y0; v <= y1; v++)
            for (int u = 0; u <= W; u++)
                if (mine[v][u] && ter_fix[v][u] != 1) {
                    ter_fix[v][u] = 2;
                    ter_h[v][u] = even ? a + b * (float)v : row[v];
                }
    }
}

static void find_plain(const ct_scene *s);

/* A way up a face, a ladder or footholds: one straight sheet from the floor
   it hangs from to the one it stands on, whatever is beside it. Where the
   map ends first, as steep as it is drawn. */
static uint8_t ter_climb[T][T];

static int climbs(const ct_scene *s, int x, int y)
{
    return s->cells[(y / 2) * CT_SCENE_MAX_CELLS + x / 2].raw == 0x1E;
}
static void hang_climbs(const ct_scene *s, const float *lev, int W, int H)
{
    memset(ter_climb, 0, sizeof ter_climb);
    for (int x = 0; x + 1 < W; x += 2)
        for (int y = 0; y < H; y += 2) {
            if (!climbs(s, x, y))
                continue;
            int y0 = y, y1 = y, x1 = x + 2;
            while (y1 < H && climbs(s, x, y1))
                y1 += 2;
            y = y1;
            int t = y0 - 1, b = y1;
            while (t >= 0 && t >= y0 - 6 && !ter_reg[t][x] && !ter_reg[t][x + 1])
                t--;
            while (b < H && b < y1 + 6 && !ter_reg[b][x] && !ter_reg[b][x + 1])
                b++;
            int top = t >= 0 && t >= y0 - 6 ? ter_reg[t][x] ? ter_reg[t][x] : ter_reg[t][x + 1] : 0;
            int foot = b < H && b < y1 + 6 ? ter_reg[b][x] ? ter_reg[b][x] : ter_reg[b][x + 1] : 0;
            if (!top && !foot)
                continue;
            t = top ? t + 1 : y0;
            b = foot ? b : y1;
            float run = 8.0f * (float)(b - t);
            float lo = foot ? lev[foot] : lev[top] - run, hi = top ? lev[top] : lo + run;
            if (hi < lo || b <= t)
                continue;
            if (hi > lo + run)
                hi = lo + run;
            for (int v = t; v <= b; v++)
                for (int u = x; u <= x1; u++) {
                    ter_h[v][u] = hi + (lo - hi) * (float)(v - t) / (float)(b - t);
                    ter_fix[v][u] = 1;
                }
            /* The posts it hangs from stand beside it on its floor. */
            for (int v = t > 3 ? t - 3 : 0; v <= t; v++)
                for (int u = x - 1; u <= x1 + 1; u++) {
                    int free = u >= 0 && u <= W;
                    for (int k = 0; free && k < 4; k++) {
                        int j = v - (k >> 1), i = u - (k & 1);
                        free = j < 0 || i < 0 || i >= W || ((!ter_reg[j][i] || ter_reg[j][i] == top) && ter_art[j][i] != A_WATER && ter_art[j][i] != A_FALL);
                    }
                    if (free && top) {
                        ter_h[v][u] = hi;
                        ter_fix[v][u] = 1;
                    }
                }
            for (int v = t > 3 ? t - 3 : 0; v < b + 2 && v < H; v++)
                for (int u = x > 0 ? x - 1 : 0; u <= x1 && u < W; u++)
                    ter_climb[v][u] |= v <= t || (u >= x && u < x1);
        }
}

static int find_terrain(const ct_scene *s)
{
    int W = 2 * s->map_w, H = 2 * s->map_h, rock = 0, n_reg = 0;
    have_terrain = 0;
    find_void(s, W, H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            ter_art[y][x] = ter_void[y][x] ? A_NONE : (uint8_t)ter_class(s, x, y);
            ter_reg[y][x] = 0;
            rock += ter_art[y][x] == A_ROCK || ter_art[y][x] == A_FALL;
        }
    if (rock < 16)
        return 0;
    /* The floors: ground that can be walked on, ground that cannot, water;
       the cells along an edge part them. */
    static uint8_t open[T][T];
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int raw = s->cells[(y / 2) * CT_SCENE_MAX_CELLS + x / 2].raw, a = ter_art[y][x];
            open[y][x] = a == A_WATER ? 3 : a != A_GROUND || (raw >= 2 && raw <= 0x15) || raw == 0x1E ? 0 : raw == 1 ? 2 : 1;
        }
    static uint16_t q[T * T];
    for (int i = 0; i < W * H; i++) {
        int x0 = i % W, y0 = i / W, n = 0, top = 0;
        if (!open[y0][x0] || ter_reg[y0][x0] || n_reg + 1 >= MAX_TREG)
            continue;
        n_reg++;
        q[top++] = (uint16_t)(y0 * T + x0);
        ter_reg[y0][x0] = (int16_t)n_reg;
        while (n < top) {
            int cx = q[n] % T, cy = q[n] / T;
            n++;
            for (int k = 0; k < 4; k++) {
                int u = cx + (k == 0) - (k == 1), v = cy + (k == 2) - (k == 3);
                if (u < 0 || v < 0 || u >= W || v >= H || open[v][u] != open[y0][x0] || ter_reg[v][u])
                    continue;
                ter_reg[v][u] = (int16_t)n_reg;
                q[top++] = (uint16_t)(v * T + u);
            }
        }
        if (top < 4) {   /* a scrap: part of the edge */
            for (int k = 0; k < top; k++) {
                ter_reg[q[k] / T][q[k] % T] = 0;
                open[q[k] / T][q[k] % T] = 0;
            }
            n_reg--;
        }
    }
    /* What a thing stands on or is painted on is the floor it is by. */
    static uint8_t thing[T][T];
    memset(thing, 0, sizeof thing);
    for (int k = 0; k < s->n_chests; k++) {   /* and a chest stands level, on the floor one opens it from */
        static const int8_t by[8][2] = {{0, 2}, {1, 2}, {-1, 1}, {2, 1}, {-1, 0}, {2, 0}, {0, -1}, {1, -1}};
        int cx = s->chest[k].x / 8, cy = s->chest[k].y / 8, reg = 0;
        for (int j = 0; j < 8 && !reg; j++) {
            int x = cx + by[j][0], y = cy + by[j][1];
            if (x >= 0 && y >= 0 && x < W && y < H && ter_art[y][x] == A_GROUND && s->cells[(y / 2) * CT_SCENE_MAX_CELLS + x / 2].cls == CT_CELL_FLOOR)
                reg = ter_reg[y][x];
        }
        for (int q = 0; q < 4 && reg; q++) {
            ter_reg[cy + (q >> 1)][cx + (q & 1)] = (int16_t)reg;
            thing[cy + (q >> 1)][cx + (q & 1)] = 1;
        }
    }
    for (int pass = 0; pass < 3; pass++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int by[4] = {x ? ter_reg[y][x - 1] : 0, x + 1 < W ? ter_reg[y][x + 1] : 0,
                             y ? ter_reg[y - 1][x] : 0, y + 1 < H ? ter_reg[y + 1][x] : 0};
                if (ter_reg[y][x] || ter_art[y][x] != A_NONE || s->cells[(y / 2) * CT_SCENE_MAX_CELLS + x / 2].raw == 0x1E)
                    continue;
                for (int a = 0; a < 4; a++)
                    for (int b = a + 1; b < 4; b++)
                        if (by[a] && by[a] == by[b] && !ter_reg[y][x]) {
                            ter_reg[y][x] = (int16_t)by[a];
                            thing[y][x] = 1;
                        }
            }
    n_tpair = 0;
    for (int x = 0; x < W; x++)
        for (int y = 0; y + 1 < H; y++) {
            int a = ter_reg[y][x], e = y + 1, faces = 0, edge = 0, over = 0, climb = 0;
            if (!a || ter_reg[e][x] == a)
                continue;
            for (; e < H && !ter_reg[e][x]; e++) {
                climb |= s->cells[(e / 2) * CT_SCENE_MAX_CELLS + x / 2].raw == 0x1E;
                if (ter_art[e][x] == A_ROCK || ter_art[e][x] == A_FALL)
                    faces++;
                else if (ter_art[e][x] == A_GROUND || ter_art[e][x] == A_WATER)
                    edge++;
                else
                    over++;
            }
            if (e >= H || over)
                continue;
            int b = ter_reg[e][x];
            if (faces && edge <= 4 && a != b)
                ter_note(a, b, 2 * faces + edge, climb ? 40 : 1);   /* (in halves of a tile) */
            else if (!faces && edge <= 4 && a != b)
                ter_note(a, b, -1, 1);
        }
    for (int y = 0; y < H; y++)
        for (int x = 0; x + 1 < W; x++) {
            int a = ter_reg[y][x], e = x + 1;
            if (!a || ter_reg[y][e] == a)
                continue;
            while (e < W && e < x + 5 && !ter_reg[y][e] && (ter_art[y][e] == A_GROUND || ter_art[y][e] == A_WATER))
                e++;
            if (e < W && ter_reg[y][e] && ter_reg[y][e] != a)
                ter_note(a, ter_reg[y][e], -1, 1);
        }
    /* A way over water, a bridge: the floors at its ends are as high. */
    for (int up = 0; up < 2; up++)
        for (int i = 0; i < (up ? W : H); i++)
            for (int j = 0, from = 0, wet = 0; j < (up ? H : W); j++) {
                int x = up ? i : j, y = up ? j : i, raw = s->cells[(y / 2) * CT_SCENE_MAX_CELLS + x / 2].raw;
                if (raw) {
                    from = wet = 0;
                } else if (ter_art[y][x] == A_WATER) {
                    wet++;
                } else if (ter_reg[y][x]) {
                    if (from && wet >= 4 && from != ter_reg[y][x])
                        ter_note(from, ter_reg[y][x], 0, 12);
                    from = ter_reg[y][x];
                    wet = 0;
                }
            }
    static float lev[MAX_TREG], sum[MAX_TREG], wt[MAX_TREG];
    static float drop[MAX_TPAIR], weigh[MAX_TPAIR];
    memset(lev, 0, sizeof lev);
    for (int k = 0; k < n_tpair; k++) {
        int n = 0, r = 0;
        while (ter_pair[k].n && r < 39 && 5 * (n += ter_pair[k].run[r]) < 2 * ter_pair[k].n)   /* (rather less than the middle) */
            r++;
        drop[k] = 4.0f * (float)r;
        weigh[k] = ter_pair[k].n ? (float)(ter_pair[k].n > 12 ? 12 : ter_pair[k].n)
                                 : 0.02f * (float)(ter_pair[k].weak > 5 ? 5 : ter_pair[k].weak);
        drop[k] = ter_pair[k].n ? drop[k] : 0;
    }
    for (int pass = 0; pass < 400; pass++) {
        memset(sum, 0, sizeof sum);
        memset(wt, 0, sizeof wt);
        for (int k = 0; k < n_tpair; k++) {
            int a = ter_pair[k].a, b = ter_pair[k].b;
            sum[a] += weigh[k] * (lev[b] + drop[k]);
            wt[a] += weigh[k];
            sum[b] += weigh[k] * (lev[a] - drop[k]);
            wt[b] += weigh[k];
        }
        for (int k = 1; k <= n_reg; k++)
            if (wt[k] > 0)
                lev[k] += 0.6f * (sum[k] / wt[k] - lev[k]);
    }
    float low = 1e9f;
    for (int k = 1; k <= n_reg; k++)
        low = lev[k] < low ? lev[k] : low;
    for (int k = 1; k <= n_reg; k++)
        lev[k] -= low;
    /* The corners: a floor's are at its height, the rest between. Of a hollow
       with but a scrap of dry ground in it, 2 tiles deep, that has open ground
       much higher right before it: no floor of its own, it slopes up there. */
    static int16_t size_[MAX_TREG];
    static uint8_t scrap[MAX_TREG];
    memset(size_, 0, sizeof size_);
    memset(scrap, 0, sizeof scrap);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            size_[ter_reg[y][x]] += !thing[y][x] && ter_art[y][x] == A_GROUND ? 1 : 100 * (ter_reg[y][x] > 0 && size_[ter_reg[y][x]] < 200);
    for (int y = 0; y + 1 < H; y++)
        for (int x = 0; x < W; x++) {
            int a = ter_reg[y][x], e = y + 1;
            if (!a || size_[a] > 6)
                continue;
            while (e < H && e < y + 5 && !ter_reg[e][x] && ter_art[e][x] == A_GROUND)
                e++;
            scrap[a] |= e < H && ter_reg[e][x] && ter_reg[e][x] != a && lev[ter_reg[e][x]] > lev[a] + 16;
        }
    memset(ter_fix, 0, sizeof ter_fix);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int k = 0; ter_reg[y][x] && !scrap[ter_reg[y][x]] && k < 4; k++) {
                float *h = &ter_h[y + (k >> 1)][x + (k & 1)], v = lev[ter_reg[y][x]];
                uint8_t *f = &ter_fix[y + (k >> 1)][x + (k & 1)];
                int wet = ter_art[y][x] == A_WATER || thing[y][x];   /* (these lie level, whatever is by them) */
                *h = !*f || (wet && *f == 3) ? (*f && *h < v ? *h : v) : wet ? v : *f == 3 || *h > v ? *h : v;
                *f = wet || *f == 3 ? 3 : 1;
            }
    for (int y = H; y >= 0; y--)   /* to start from: up the faces */
        for (int x = 0; x <= W; x++)
            if (!ter_fix[y][x])
                ter_h[y][x] = y < H ? ter_h[y + 1][x] : 0;
    for (int y = 0; y <= H; y++)
        for (int x = 0; x <= W; x++)
            ter_fix[y][x] = ter_fix[y][x] != 0;
    hang_climbs(s, lev, W, H);
    settle(W, H, 260);
    straight_falls(W, H);
    settle(W, H, 120);   /* the rock beside them follows */
    /* Nothing leans over what is before it. */
    for (int y = H - 1; y >= 0; y--)
        for (int x = 0; x <= W; x++)
            if (ter_h[y][x] > ter_h[y + 1][x] + 8 && !(is_void(x - 1, y, W, H) && is_void(x, y, W, H)))   /* (the void is not before it) */
                ter_h[y][x] = ter_h[y + 1][x] + 8;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            lv_hi[y][x] = 0.5f * (ter_h[y][x] + ter_h[y][x + 1]);
            lv_lo[y][x] = 0.5f * (ter_h[y + 1][x] + ter_h[y + 1][x + 1]);
        }
    find_steep(W, H);
    find_feet(W, H);
    find_plain(s);
    have_terrain = 1;
    return 1;
}

static float terrain_at(const ct_scene *s, float x, float y)
{
    float W = 2.0f * (float)s->map_w - 0.001f, H = 2.0f * (float)s->map_h - 0.001f;
    x = x / 8 < 0 ? 0 : x / 8 > W ? W : x / 8;
    y = y / 8 < 0 ? 0 : y / 8 > H ? H : y / 8;
    int u = (int)x, v = (int)y;
    float a = x - (float)u, b = y - (float)v;
    return (ter_h[v][u] * (1 - a) + ter_h[v][u + 1] * a) * (1 - b) + (ter_h[v + 1][u] * (1 - a) + ter_h[v + 1][u + 1] * a) * b;
}

/* Plain pieces of the map's own ground and rock, each laid out over
   16 x 16 tiles (mirrored, so that it has no seams): what the shader shows
   where the skin is so steep that the picture on it would be drawn out. */
enum { MAX_PLAIN = 24, PLAIN = 16 };
static struct { int8_t art, pal; int16_t x, y; } plain[MAX_PLAIN];
static int n_plain;
static uint32_t plain_map[MAX_PLAIN * PLAIN][PLAIN];

/* How much is drawn on a tile: steps from one pixel to the next. */
static int tile_detail(const ct_scene *s, const ct_scene_layer *L, uint16_t e)
{
    uint32_t a = tile_addr(L, e);
    int n = 0;
    for (uint32_t r = 0; r < 8; r++) {
        unsigned d = 0;
        for (int p = 0; p < (L->bpp == 4 ? 2 : 1); p++) {
            unsigned w = s->vram[(a + 8u * (uint32_t)p + r) & S3D_ADDR_MASK];
            d |= (w ^ w >> 1) & 0x7F7F;
        }
        for (d = (d | d >> 8) & 0x7F; d; d &= d - 1)
            n++;
    }
    return n;
}

static void find_plain(const ct_scene *s)
{
    static uint16_t many[2][0x400];
    static const int8_t SIZE[2][2][2] = {{{6, 6}, {4, 4}}, {{8, 4}, {4, 4}}};
    int W = 2 * s->map_w, H = 2 * s->map_h;
    n_plain = 0;
    memset(plain_map, 0, sizeof plain_map);
    memset(many, 0, sizeof many);
    for (int l = 0; l < 2; l++)
        for (int y = 0; y < H && layer_of(s, l); y++)
            for (int x = 0; x < W; x++)
                many[l][layer_of(s, l)->tiles[y * CT_SCENE_STRIDE + x] & 0x3FF]++;
    for (int kind = 0; kind < 2; kind++) {
        static const uint8_t ART[2] = {A_GROUND, A_ROCK};
        int had = 0, best0 = 0;
        for (int size = 0; size < 2 && !had; size++)
            for (int w = SIZE[kind][size][0], h = SIZE[kind][size][1]; had < MAX_PLAIN / 2;) {
                int best = 0, bx = 0, by = 0, bl = 0;
                for (int l = 0; l < 2; l++) {
                    const ct_scene_layer *L = layer_of(s, l);
                    for (int y = 0; L && y + h <= H; y += 2)
                        for (int x = 0; x + w <= W; x += 2) {
                            int score = 0, pal = L->tiles[y * CT_SCENE_STRIDE + x] >> 10 & 7;
                            for (int k = 0; k < n_plain && score >= 0; k++)   /* (one from each part of the map) */
                                if (plain[k].art == ART[kind] && plain[k].pal == pal && abs(plain[k].x - x) + abs(plain[k].y - y) < 40)
                                    score = -1;
                            for (int k = 0; k < w * h && score >= 0; k++) {
                                int u = x + k % w, v = y + k / w;
                                uint16_t e = L->tiles[v * CT_SCENE_STRIDE + u];
                                char own = L->shapes ? L->shapes[v * CT_SCENE_STRIDE + u] : 0;
                                if (own != (kind ? CT_SHAPE_ROCK : CT_SHAPE_FLOOR) || ter_art[v][u] != ART[kind] || (e >> 10 & 7) != pal || coverage(s, l, u, v) < 64 ||
                                    (!l && goes_over(s, u, v))) {
                                    score = -1;
                                    break;
                                }
                                int m = many[l][e & 0x3FF], d = tile_detail(s, L, e);
                                score += (m > 60 ? 60 : m) + (kind ? d / 2 : 0);
                                if (kind && d < 14)   /* (a dark hollow is no rock) */
                                    score = -1;
                            }
                            if (score > best)
                                best = score, bx = x, by = y, bl = l;
                        }
                }
                if (!best || 2 * best < best0)
                    break;
                best0 = best0 ? best0 : best;
                const ct_scene_layer *L = layer_of(s, bl);
                for (int v = 0; v < PLAIN; v++)
                    for (int u = 0; u < PLAIN; u++) {
                        int a = u % (2 * w), b = v % (2 * h), fx = a >= w, fy = b >= h;
                        uint16_t e = L->tiles[(by + (fy ? 2 * h - 1 - b : b)) * CT_SCENE_STRIDE + bx + (fx ? 2 * w - 1 - a : a)];
                        plain_map[n_plain * PLAIN + v][u] = tile_addr(L, e) | (uint32_t)(e >> 10 & 7) << S3D_PAL_SHIFT |
                            (L->bpp == 2 ? S3D_2BPP : 0) | (uint32_t)((e >> 14 & 1) ^ fx) << 30 | (uint32_t)((e >> 15 & 1) ^ fy) << 31;
                    }
                plain[n_plain].art = (int8_t)ART[kind];
                plain[n_plain].pal = (int8_t)(L->tiles[by * CT_SCENE_STRIDE + bx] >> 10 & 7);
                plain[n_plain].x = (int16_t)bx;
                plain[n_plain++].y = (int16_t)by;
                had++;
            }
    }
}

const uint32_t *s3d_plain_map(int *rows)
{
    *rows = MAX_PLAIN * PLAIN;
    return plain_map[0];
}

/* The nearest plain piece of a kind, 1..; 0: none. In its own colors first. */
static int plain_near(int art, int pal, int x, int y)
{
    int best = 0, far = 1 << 30;
    for (int k = 0; k < n_plain; k++) {
        int d = abs(plain[k].x - x) + abs(plain[k].y - y) + (plain[k].pal != pal ? 200 : 0);
        if (plain[k].art == art && d < far)
            best = k + 1, far = d;
    }
    return best;
}

/* Tile (px, py) of layer l laid on the skin where (x, y) is. */
static void emit_skin(build_ctx *c, int l, int px, int py, int x, int y, uint32_t flags)
{
    if (ter_void[y][x])
        return;
    /* Two places with nothing between them but their rims are not joined. */
    int rim = by_void(x, y, 1, 2 * c->s->map_w, 2 * c->s->map_h);
    if (rim || by_void(x, y, 3, 2 * c->s->map_w, 2 * c->s->map_h)) {
        float l0 = ter_h[y][x], r0 = ter_h[y][x + 1], l1 = ter_h[y + 1][x], r1 = ter_h[y + 1][x + 1];
        if (fabsf(l0 - r0) > 14 || fabsf(l1 - r1) > 14 || l1 - l0 > 14 || r1 - r0 > 14)
            return;
    }
    const ct_scene_layer *L = layer_of(c->s, l);
    int W = 2 * c->s->map_w, H = 2 * c->s->map_h;
    uint16_t e = L->tiles[py * CT_SCENE_STRIDE + px];
    int a = (px == x && py == y) || sky_low[y][x] ? ter_art[y][x] : A_GROUND;
    float c4[4][3], lift = l ? goes_over(c->s, px, py) ? 0.12f : 0.0f : 0.06f;
    for (int j = 0; j < 4; j++) {
        float h = ter_h[y + (j >> 1)][x + (j & 1)] + lift;
        c4[j][0] = 8.0f * (float)(x + (j & 1));
        c4[j][1] = h;
        c4[j][2] = 8.0f * (float)(y + (j >> 1)) + h;
    }
    char own = L->shapes ? L->shapes[py * CT_SCENE_STRIDE + px] : 0;
    if (l && own != CT_SHAPE_FALL && own != CT_SHAPE_WATER)   /* the rock at its edge */
        a = A_ROCK;
    int wet = a == A_WATER || a == A_FALL;
    int pal = e >> 10 & 7, bare = wet || a == A_NONE || ter_climb[y][x] || rim ? 0 : plain_near(a == A_ROCK ? A_ROCK : A_GROUND, pal, x, y) + 32 * plain_near(A_ROCK, pal, x, y);
    if (!l && px == x && py == y && !goes_over(c->s, x, y))
        flags |= S3D_MIXED;
    flags |= l ? S3D_BACK : 0;
    if (s3d_emit_corners(c->m, c4, pack(L, e, wet ? S3D_N_WATER : S3D_N_TERRAIN, flags), (e & 0x4000) != 0, (e & 0x8000) != 0))
        return;
    s3d_vertex *q = &c->m->v[c->m->nv - 4];
    for (int j = 0; j < 4; j++) {
        int u = x + (j & 1), v = y + (j >> 1);
        q[j].cell = (float)bare;
        if (wet) {   /* 2: level, to 3: it falls */
            q[j].side = 2.0f + ter_steep[v][u];
            q[j].up = 0;
            continue;
        }
        int u0 = u > 0 ? u - 1 : u, u1 = u < W ? u + 1 : u, v0 = v > 0 ? v - 1 : v, v1 = v < H ? v + 1 : v;
        float hx = (ter_h[v][u1] - ter_h[v][u0]) / (8.0f * (float)(u1 - u0));
        float hy = (ter_h[v1][u] - ter_h[v0][u]) / (8.0f * (float)(v1 - v0));
        /* across (1, hx, hx), down the picture (0, hy, 1 + hy) */
        float n[3] = {hy * hx - hx * (1 + hy), 1 + hy, -hy};
        float r = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        q[j].side = r > 0.01f ? n[0] / r : 0;
        q[j].up = (r > 0.01f ? n[2] / r : 0) + 4.0f;   /* (4: said) */
    }
}
