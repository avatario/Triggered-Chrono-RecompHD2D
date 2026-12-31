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
static float ter_shore[T + 1][T + 1], ter_foot[T + 1][T + 1];   /* px to water's edge; to the foot of a fall */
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
                *h = *f && *h > v ? *h : v;
                *f = 1;
            }
    for (int y = H; y >= 0; y--)   /* to start from: up the faces */
        for (int x = 0; x <= W; x++)
            if (!ter_fix[y][x])
                ter_h[y][x] = y < H ? ter_h[y + 1][x] : 0;
    for (int pass = 0; pass < 260; pass++)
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
                        v += 0.3f * ter_h[y][x + d];
                        w += 0.3f;
                    }
                ter_h[y][x] += 1.5f * (v / w - ter_h[y][x]);
            }
    /* Nothing leans over what is before it. */
    for (int y = H - 1; y >= 0; y--)
        for (int x = 0; x <= W; x++)
            if (ter_h[y][x] > ter_h[y + 1][x] + 8)
                ter_h[y][x] = ter_h[y + 1][x] + 8;
    /* How far water is from its shore, and from the foot of a fall. */
    for (int y = 0; y <= H; y++)
        for (int x = 0; x <= W; x++) {
            int wet = 0, dry = 0, fall = 0;
            for (int k = 0; k < 4; k++) {
                int u = x - (k & 1), v = y - (k >> 1);
                int a = u < 0 || v < 0 || u >= W || v >= H ? A_WATER : ter_art[v][u];
                wet += a == A_WATER;
                fall += a == A_FALL && k >= 2;   /* (north of here) */
                dry += a != A_WATER && a != A_FALL;
            }
            ter_shore[y][x] = dry ? 0.0f : 99.0f;
            ter_foot[y][x] = fall && wet ? 0.0f : 99.0f;
        }
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < (W + 1) * (H + 1); i++) {
            int j = pass ? (W + 1) * (H + 1) - 1 - i : i, x = j % (W + 1), y = j / (W + 1), d = pass ? 1 : -1;
            for (int k = 0; k < 4; k++) {
                static const int8_t at[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};
                int u = x + d * at[k][0], v = y + d * at[k][1];
                if (u < 0 || v < 0 || u > W || v > H)
                    continue;
                float w = k < 2 ? 8.0f : 11.3f;
                ter_shore[y][x] = fminf(ter_shore[y][x], ter_shore[v][u] + w);
                ter_foot[y][x] = fminf(ter_foot[y][x], ter_foot[v][u] + w);
            }
        }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            lv_hi[y][x] = 0.5f * (ter_h[y][x] + ter_h[y][x + 1]);
            lv_lo[y][x] = 0.5f * (ter_h[y + 1][x] + ter_h[y + 1][x + 1]);
        }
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
    int a = px == x && py == y ? ter_art[y][x] : A_GROUND;
    float c4[4][3], lift = l ? goes_over(c->s, px, py) ? 0.12f : 0.0f : 0.06f;
    for (int j = 0; j < 4; j++) {
        float h = ter_h[y + (j >> 1)][x + (j & 1)] + lift;
        c4[j][0] = 8.0f * (float)(x + (j & 1));
        c4[j][1] = h;
        c4[j][2] = 8.0f * (float)(y + (j >> 1)) + h;
    }
    int wet = a == A_WATER || a == A_FALL;
    if (s3d_emit_corners(c->m, c4, pack(L, e, wet ? S3D_N_WATER : S3D_N_TERRAIN, flags), (e & 0x4000) != 0, (e & 0x8000) != 0))
        return;
    s3d_vertex *q = &c->m->v[c->m->nv - 4];
    for (int j = 0; j < 4; j++) {
        int u = x + (j & 1), v = y + (j >> 1);
        if (wet) {   /* 2 and more: falling; else how near the shore and a fall's foot are */
            q[j].side = a == A_FALL ? 2.0f + fmaxf(0, 1 - ter_foot[v][u] / 40.0f) : fmaxf(0, 1 - ter_foot[v][u] / 40.0f);
            q[j].up = fmaxf(0, 1 - ter_shore[v][u] / 24.0f);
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
