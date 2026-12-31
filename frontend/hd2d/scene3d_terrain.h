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
static void settle(int W, int H, int passes)
{
    for (int pass = 0; pass < passes; pass++)
        for (int y = 0; y <= H; y++)
            for (int x = 0; x <= W; x++) {
                if (ter_fix[y][x])
                    continue;
                float v = 0, w = 0;
                for (int d = -1; d <= 1; d += 2) {   /* up and down the picture */
                    int t = d < 0 ? y - 1 : y;       /* the tile row between */
                    if (y + d < 0 || y + d > H)
                        continue;
                    int face = 0;
                    for (int i = -1; i <= 0; i++)
                        if (x + i >= 0 && x + i < W && t < H)
                            face += ter_art[t][x + i] == A_ROCK || ter_art[t][x + i] == A_FALL;
                    float k = face ? 1.0f : 0.5f;
                    v += k * (ter_h[y + d][x] - 4.0f * (float)(face * d));   /* (north: higher) */
                    w += k;
                }
                for (int d = -1; d <= 1; d += 2)
                    if (x + d >= 0 && x + d <= W) {
                        v += 1.2f * ter_h[y][x + d];   /* (much: nothing drawn is bent sideways) */
                        w += 1.2f;
                    }
                ter_h[y][x] += 1.5f * (v / w - ter_h[y][x]);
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

static int find_terrain(const ct_scene *s)
{
    int W = 2 * s->map_w, H = 2 * s->map_h, rock = 0, n_reg = 0;
    have_terrain = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            ter_art[y][x] = (uint8_t)ter_class(s, x, y);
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
                ter_note(a, b, 2 * faces + edge, climb ? 12 : 1);   /* (in halves of a tile) */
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
    /* The corners: a floor's are at its height, the rest between. */
    memset(ter_fix, 0, sizeof ter_fix);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int k = 0; ter_reg[y][x] && k < 4; k++) {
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
    settle(W, H, 260);
    straight_falls(W, H);
    settle(W, H, 120);   /* the rock beside them follows */
    /* Nothing leans over what is before it. */
    for (int y = H - 1; y >= 0; y--)
        for (int x = 0; x <= W; x++)
            if (ter_h[y][x] > ter_h[y + 1][x] + 8)
                ter_h[y][x] = ter_h[y + 1][x] + 8;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            lv_hi[y][x] = 0.5f * (ter_h[y][x] + ter_h[y][x + 1]);
            lv_lo[y][x] = 0.5f * (ter_h[y + 1][x] + ter_h[y + 1][x + 1]);
        }
    find_steep(W, H);
    find_feet(W, H);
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

/* Tile (px, py) of layer l laid on the skin where (x, y) is. */
static void emit_skin(build_ctx *c, int l, int px, int py, int x, int y, uint32_t flags)
{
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
    /* Over the back of a ledge the skin is long: the tile again and again
       there, at its own size, never drawn out. */
    float fall = 0.5f * (ter_h[y + 1][x] + ter_h[y + 1][x + 1] - ter_h[y][x] - ter_h[y][x + 1]);
    int times = !wet && fall > 10 ? (int)(sqrtf(fall * fall + (8 + fall) * (8 + fall)) / 8.0f + 0.5f) : 1;
    if (!l && px == x && py == y && !goes_over(c->s, x, y))
        flags |= S3D_MIXED;
    flags |= l ? S3D_BACK : 0;
    for (int t = 0; t < times; t++) {
        float part[4][3], f0 = (float)t / (float)times, f1 = (float)(t + 1) / (float)times;
        for (int j = 0; j < 4; j++)
            for (int i = 0; i < 3; i++)
                part[j][i] = c4[j & 1][i] + (c4[2 + (j & 1)][i] - c4[j & 1][i]) * (j < 2 ? f0 : f1);
        if (s3d_emit_corners(c->m, part, pack(L, e, wet ? S3D_N_WATER : S3D_N_TERRAIN, times > 1 ? flags & ~(uint32_t)S3D_MIXED : flags),
                             (e & 0x4000) != 0, (e & 0x8000) != 0))
            return;
        s3d_vertex *q = &c->m->v[c->m->nv - 4];
        for (int j = 0; j < 4; j++) {
            int u = x + (j & 1), v = y + (j >> 1);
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
}
