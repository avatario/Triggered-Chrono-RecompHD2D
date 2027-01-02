/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d.c: the wood goes on past a map's edge. Where its border is
 * trees, others stand behind them, no two alike and in no row, each a trunk
 * and some round crowns, with the leaves and the bark of the map's own
 * pictures: no straight cut where the map ends. */
enum { LEAF_W = 4, LEAF_H = 3, MAX_LEAFY = 3, MAX_BORDER = 260 };
typedef struct { int8_t l; int16_t x, y; } art_at;
static art_at leafy[MAX_LEAFY], bark;
static int n_leafy, has_bark, wood_side[2];   /* (the last: left, right: a wood closes that side) */

static float wood_light;   /* how light its leaves are, 0-3 */

static float tree_rnd(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return (float)(*s >> 8) / 16777216.0f;
}
static float art_light(const ct_scene *s, int l, int x, int y)
{
    float sum = 0;
    for (int k = 0; k < 8; k++) {
        float c[3];
        if (map_pixel(s, layer_of(s, l), 8 * x + (k * 3 & 7), 8 * y + k, c))
            sum += c[0] + c[1] + c[2];
    }
    return sum / 8;
}
static void find_wood(const ct_scene *s)
{
    int W = 2 * s->map_w, H = 2 * s->map_h;
    n_leafy = has_bark = 0;
    wood_light = 3;
    static float lit[2][T][T];   /* a tile all leaves: how light; -1 else */
    for (int l = 0; l < 2; l++)
        for (int y = 0; layer_of(s, l) && y < H; y++)
            for (int x = 0; x < W; x++)
                lit[l][y][x] = leaves[l][y][x] == 1 && coverage(s, l, x, y) == 64 &&
                               !(layer_of(s, l)->shapes && layer_of(s, l)->shapes[y * CT_SCENE_STRIDE + x] == CT_SHAPE_TRUNKS) ? art_light(s, l, x, y) : -1;   /* (no bark) */
    for (; n_leafy < MAX_LEAFY; n_leafy++) {
        float best = 0;
        for (int l = 0; l < 2; l++)
            for (int y = 0; layer_of(s, l) && y + LEAF_H <= H; y += 2)
                for (int x = 0; x + LEAF_W <= W; x += 2) {
                    float light = 0;
                    int ok = leaves[l][y][x] == 1;
                    for (int k = 0; k < n_leafy && ok; k++)
                        ok = leafy[k].l != l || abs(leafy[k].x - x) >= LEAF_W || abs(leafy[k].y - y) >= LEAF_H;
                    for (int k = 0; k < LEAF_W * LEAF_H && ok; k++) {
                        int u = x + k % LEAF_W, v = y + k / LEAF_W;
                        ok = lit[l][v][u] >= 0;
                        light += ok ? lit[l][v][u] : 0;
                    }
                    if (ok && light > best)
                        best = light, leafy[n_leafy] = (art_at){(int8_t)l, (int16_t)x, (int16_t)y};
                }
        if (best <= 0)
            break;
        if (!n_leafy)
            wood_light = best / (LEAF_W * LEAF_H);
    }
    float best = 0;
    for (int l = 0; l < 2; l++)
        for (int y = 0; layer_of(s, l) && y + 2 <= H; y++)
            for (int x = 0; x < W; x++) {   /* (one tile wide: the trunk alone, nothing of the dark beside it) */
                float light = 0;
                int ok = 1;
                for (int k = 0; k < 2 && ok; k++) {
                    ok = leaves[l][y + k][x] == 2 && coverage(s, l, x, y + k) == 64;
                    light += ok ? 0.02f * art_light(s, l, x, y + k) : 0;
                }
                for (int k = 0; k < 128 && ok; k++) {
                    int p = map_color(s, layer_of(s, l), 8 * x + (k & 7), 8 * y + (k >> 3));
                    light += p >= 0 && (p & 31) + (p >> 5 & 31) + (p >> 10 & 31) >= 15 ? 1.0f : 0.0f;
                }
                if (ok && light > best)
                    best = light, bark = (art_at){(int8_t)l, (int16_t)x, (int16_t)y}, has_bark = 1;
            }
}

static void wood_quad(build_ctx *c, int l, int tx, int ty, float p[4][3], float n[4][3])
{
    const ct_scene_layer *L = layer_of(c->s, l);
    uint16_t e = L->tiles[ty * CT_SCENE_STRIDE + tx];
    if (s3d_emit_corners(c->m, p, pack(L, e, S3D_N_TERRAIN, S3D_RAISED), 0, 0))
        return;
    s3d_vertex *w = &c->m->v[c->m->nv - 4];
    for (int j = 0; j < 4; j++) {
        float u = j & 1 ? 7.98f : 0.02f, v = j >> 1 ? 7.98f : 0.02f;
        w[j].u = e & 0x4000 ? 8 - u : u;
        w[j].v = e & 0x8000 ? 8 - v : v;
        w[j].side = n[j][0];
        w[j].up = n[j][2] + 8;   /* (8: outside the map, and meant to be) */
    }
}

/* The same with leaves before it, as many sprigs as it is large; itself it is
   the dark under them. */
static void leafy_quad(build_ctx *c, int l, int tx, int ty, float p[4][3], float n[4][3])
{
    int was = c->m->nv;
    wood_quad(c, l, tx, ty, p, n);
    for (int k = was; k < c->m->nv; k++)
        c->m->v[k].up += 6;      /* (14: said) */
    sprigs(c, l, tx, ty, p, 0, 0, 8, 4.4f, 1);
}

/* A crown of leaves: round, but lumpy: a net of tiles, bent over the half
   that is seen from before and above (no point where they all meet). */
static void crown(build_ctx *c, const float at[3], float r, float flat, const art_at *a, uint32_t *s)
{
    int n_ = (int)(2.9f * r / 10 + 0.5f);
    float w0 = 6.28f * tree_rnd(s), w1 = 6.28f * tree_rnd(s);
    n_ = n_ < 4 ? 4 : n_;
    int off = (int)(tree_rnd(s) * LEAF_W), row = (int)(tree_rnd(s) * LEAF_H);
    const float ey = 0.77f, ez = 0.64f;   /* towards the eye */
    enum { NET = 24 };
    static float P_[NET + 1][NET + 1][3], N_[NET + 1][NET + 1][3];
    n_ = n_ > NET ? NET : n_;
    for (int j = 0; j <= n_; j++)
        for (int i = 0; i <= n_; i++) {
                float u = 2 * (float)i / (float)n_ - 1, v = 2 * (float)j / (float)n_ - 1, *N = N_[j][i], *P = P_[j][i];
                float x = u * sqrtf(1 - v * v / 2), y = -v * sqrtf(1 - u * u / 2);   /* (an even net, bent to a disc) */
                float q = fminf(sqrtf(x * x + y * y), 1), b = 1.75f * q, m = q > 0.001f ? sinf(b) / q : 1.75f, e = cosf(b);   /* (a little past its rim) */
                x *= m, y *= m;
                N[0] = x, N[1] = y * ez + e * ey, N[2] = e * ez - y * ey;
                float d = r * (1 + 0.10f * sinf(4 * x + w0) * cosf(3 * y + w1) + 0.07f * sinf(6 * y + 3 * x + w1));
                P[0] = at[0] + d * N[0];
                P[1] = at[1] + d * flat * N[1];
                P[2] = at[2] + d * N[2];
        }
    for (int j = 0; j < n_; j++)
        for (int i = 0; i < n_; i++) {
            float p[4][3], n[4][3];
            for (int k = 0; k < 4; k++) {
                memcpy(p[k], P_[j + (k >> 1)][i + (k & 1)], sizeof p[k]);
                memcpy(n[k], N_[j + (k >> 1)][i + (k & 1)], sizeof n[k]);
            }
            leafy_quad(c, a->l, a->x + (i + off) % LEAF_W, a->y + (j + row) % LEAF_H, p, n);
        }
}
static void border_tree(build_ctx *c, float x, float z, float tall, uint32_t *s)
{
    const art_at *a = &leafy[(int)(tree_rnd(s) * (float)n_leafy) % n_leafy];
    float r = tall * (0.27f + 0.09f * tree_rnd(s)), lean = 5 * (tree_rnd(s) - 0.5f), foot = ground_at(c->s, x, z);
    float stem = 0.5f * tall, thick = 3.4f + 0.045f * tall + 1.5f * tree_rnd(s);
    if (has_bark)
        for (int j = 0; j < 4; j++)
            for (int i = 0; i < 4; i++) {   /* (the near half) */
                float p[4][3], n[4][3];
                for (int k = 0; k < 4; k++) {
                    float w = 3.1416f * (1 - (float)(i + (k & 1)) / 4), t = 1 - (float)(j + (k >> 1)) / 4, d = thick * (0.72f + 0.75f * (1 - t) * (1 - t) * (1 - t) * (1 - t));
                    n[k][0] = cosf(w), n[k][1] = 0, n[k][2] = sinf(w);
                    p[k][0] = x + lean * t + d * n[k][0], p[k][1] = foot + stem * t, p[k][2] = z + d * n[k][2];
                }
                wood_quad(c, bark.l, bark.x, bark.y + (j & 1), p, n);
            }
    float top[3] = {x + lean, foot + tall - r * 0.85f, z};
    crown(c, top, r, 0.85f, a, s);
    int more = 3 + (int)(2.99f * tree_rnd(s));
    float turn = 6.28f * tree_rnd(s);
    for (int k = 0; k < more; k++) {
        float w = turn + 6.2832f * (float)k / (float)more + 0.7f * (tree_rnd(s) - 0.5f), q = r * (0.56f + 0.26f * tree_rnd(s)), d = r * (0.72f + 0.25f * tree_rnd(s));
        float at[3] = {top[0] + d * cosf(w), top[1] - r * (0.30f + 0.35f * tree_rnd(s)), top[2] + 0.8f * d * sinf(w)};
        crown(c, at, q, 0.82f, a, s);
    }
}

/* Whether the map's edge is trees there: (x, y) on it, (dx, dy) inwards. */
static int wooded(int W, int H, int x, int y, int dx, int dy)
{
    for (int k = 0; k < 5; k++, x += dx, y += dy)
        if (x >= 0 && y >= 0 && x < W && y < H && (leaves[0][y][x] || leaves[1][y][x]))
            return 1;
    return 0;
}
static void emit_border(build_ctx *c)
{
    const ct_scene *s = c->s;
    int W = 2 * s->map_w, H = 2 * s->map_h, n = 0;
    wood_side[0] = wood_side[1] = wood_top = n_leafy = has_bark = 0;
    if (!have_trees || s->mode != CT_SCENE_FIELD || s->vista || s->back_tiles || s->front)
        return;
    find_wood(s);
    if (!n_leafy || (!has_bark && !have_terrain))   /* (heaps of rubble are no wood) */
        return;
    int x0 = 0, y0 = 0, x1 = W, y1 = H;
    if (s->area[2] > 0) {
        x0 = s->area[0] / 8, y0 = s->area[1] / 8;
        x1 = s->area[2] / 8 < W ? s->area[2] / 8 : W, y1 = s->area[3] / 8 < H ? s->area[3] / 8 : H;
    }
    /* (a console picture is two rows shorter than the map it looks at) */
    int south = y1 >= H - 4;
    /* (not where the place only ends within its map: others are beside it) */
    int ends[4] = {x0 < 2, y0 < 2, x1 > W - 2, south};
    uint32_t r = s->map_id * 2654435761u | 1;
    for (int k = 0; k < 6; k++)
        tree_rnd(&r);
    for (int k = 0; k < 2; k++) {
        int got = 0, all = 0;
        for (int y = y0; y < y1; y++)
            got += wooded(W, H, k ? x1 - 1 : x0, y, k ? -1 : 1, 0), all++;
        wood_side[k] = ends[2 * k] && all && 5 * got > 2 * all;
    }
    for (int x = x0, got = 0; x < x1 && ends[1]; x++)
        got += wooded(W, H, x, y0, 0, 1), wood_top = 5 * got > 2 * (x1 - x0);
    /* The ground goes on under them, and ends nowhere in a line; without
       grass it is undergrowth. */
    for (int y = y0 - 12; y < y1 + 13 && !have_terrain; y++)
        for (int x = x0 - 13; x < x1 + 13; x++) {
            int ox = x < x0 ? x0 - x : x >= x1 ? x - x1 + 1 : 0, oy = y < y0 ? y0 - y : y >= y1 ? y - y1 + 1 : 0;
            int ix = x < x0 ? x0 : x >= x1 ? x1 - 1 : x, iy = y < y0 ? y0 : y >= y1 ? y1 - 1 : y;
            if (!(ox | oy) || (x < x0 && !ends[0]) || (y < y0 && !ends[1]) || (x >= x1 && !ends[2]) || (y >= y1 && !ends[3]) || (float)(ox + oy) > 10 + 2 * sinf(0.9f * (float)x + 1.3f * (float)y) + sinf(0.37f * (float)(x - y)) ||
                !((ox && wood_side[x >= x1]) || wooded(W, H, ix, iy, ox ? x < x0 ? 1 : -1 : 0, oy ? y < y0 ? 1 : -1 : 0)))
                continue;
            float p[4][3], up[4][3] = {{0, 1, 0}, {0, 1, 0}, {0, 1, 0}, {0, 1, 0}};
            for (int k = 0; k < 4; k++)
                p[k][0] = 8.0f * (float)(x + (k & 1)), p[k][1] = -0.1f, p[k][2] = 8.0f * (float)(y + (k >> 1));
            if (grass_x < 0 || grass_blue) {
                const art_at *a = &leafy[((x >> 2) * 7 + (y >> 1) * 5 & 63) % n_leafy];
                wood_quad(c, a->l, a->x + (x & 3) % LEAF_W, a->y + ((y % LEAF_H) + LEAF_H) % LEAF_H, p, up);
                continue;
            }
            for (int l = 1; l >= 0; l--)
                if (spots[l][grass_y + (y & 1)][grass_x + (x & 1)].kind == '_') {
                    wood_quad(c, l, grass_x + (x & 1), grass_y + (y & 1), p, up);
                    break;
                }
        }
    /* On a landscape the wood at a side stands as high as its ground: its
       leaves bend over that edge, down behind the first trees beyond it. */
    for (int side = 0; side < 2 && have_terrain; side++)
        for (int y = y0; y < y1 + 9 && ends[2 * side]; y++) {
            float in = side ? 8.0f * (float)x1 - 9 : 8.0f * (float)x0 + 9, top[2], z[2];   /* (from a little inside) */
            int ok = 1;
            for (int j = 0; j < 2; j++) {
                float q = 8.0f * (float)(y + j), up = ground_at(s, in, fminf(q, 8.0f * (float)H - 1));
                int leafy_ = tree_at(tree_c, in, q) >= 0.25f;
                ok &= leafy_;
                top[j] = (leafy_ ? tree_at(tree_h, in, q) : 0) + up - 1.5f, z[j] = q + up;
            }
            for (int i = ok ? 0 : 1; (ok || wood_side[side]) && i < 8; i++) {
                float p[4][3], up[4][3];
                for (int k = 0; k < 4; k++) {
                    int j = k >> 1, o = side ? i + (k & 1) : i + 1 - (k & 1);
                    float d = o < 2 ? 0 : (float)(o - 1) / 7;
                    p[k][0] = in + (side ? 8.0f : -8.0f) * (float)o, p[k][1] = top[j] - 46 * d * d, p[k][2] = z[j];
                    up[k][0] = (side ? 0.8f : -0.8f) * d, up[k][1] = 1 - 0.4f * d, up[k][2] = 0.3f;
                }
                const art_at *a = &leafy[y / LEAF_H % n_leafy];
                leafy_quad(c, a->l, a->x + i % LEAF_W, a->y + y % LEAF_H, p, up);
            }
        }
    for (int row = 0; row < 3; row++) {
        for (float x = 8.0f * (float)x0 - 30; x < 8.0f * (float)x1 + 30 && n < MAX_BORDER; x += 21 + 17 * tree_rnd(&r)) {
            int tx = (int)x / 8 < x0 ? x0 : (int)x / 8 >= x1 ? x1 - 1 : (int)x / 8;
            if (ends[1] && wooded(W, H, tx, y0, 0, 1) && tree_rnd(&r) > 0.12f * (float)row) {   /* behind */
                float tall = 58 + 30 * tree_rnd(&r);
                border_tree(c, x + 8 * (tree_rnd(&r) - 0.5f), 8.0f * (float)y0 + 34 - 25 * (float)row + 14 * (tree_rnd(&r) - 0.5f), tall, &r);
                n++;
            }
            if (ends[3] && wooded(W, H, tx, y1 - 1, 0, -1)) {   /* before it: only their tops come up */
                float tall = 76 + 16 * tree_rnd(&r);
                border_tree(c, x + 8 * (tree_rnd(&r) - 0.5f), 8.0f * (float)y1 + 0.66f * tall - 4 + 15 * (float)row + 7 * tree_rnd(&r), tall, &r);
                n++;
            }
        }
        for (float y = 8.0f * (float)y0 + 20; y < 8.0f * (float)y1 + 70 && n < MAX_BORDER; y += 22 + 16 * tree_rnd(&r))
            for (int side = 0; side < 2; side++) {
                int ty = (int)(y - 24) / 8 < y0 ? y0 : (int)(y - 24) / 8 >= y1 ? y1 - 1 : (int)(y - 24) / 8;
                if (!ends[2 * side] || !(wood_side[side] || wooded(W, H, side ? x1 - 1 : x0, ty, side ? -1 : 1, 0)) || tree_rnd(&r) < 0.1f * (float)row)
                    continue;
                float tall = 50 + 30 * tree_rnd(&r), out = 0.42f * tall + 27 * (float)row + 14 * tree_rnd(&r);
                border_tree(c, side ? 8.0f * (float)x1 + out : 8.0f * (float)x0 - out, y + 12 * (tree_rnd(&r) - 0.5f), tall, &r);
                n++;
            }
    }
}
/* Hills and cliffs go on past the map's foot: level where they are level
   there, a face further down; with the last rows' pictures, to and fro. */
static int foot_row;   /* (where, px; 0: they don't) */
int s3d_foot(void)
{
    return foot_row;
}
static void emit_foot(build_ctx *c)
{
    foot_row = 0;
    foot_sea[1] = 0;
    enum { OUT = 16, BACK = 5 };
    const ct_scene *s = c->s;
    int W = 2 * s->map_w, H = 2 * s->map_h, y1 = s->area[2] > 0 && s->area[3] / 8 < H ? s->area[3] / 8 : H;
    for (int on = 0; s->shore && y1 > 2 * BACK && !on; y1 -= !on)   /* (only so much of it is painted) */
        for (int x = 0; x < W; x++)
            on += layer_of(s, 0) && coverage(s, 0, x, y1 - 1) > 20;
    int sea = 0;   /* (it goes on below, whatever else is kept there) */
    for (int x = 0; x < W && y1 > 0; x++)
        sea += have_terrain && ter_art[y1 - 1][x] == A_WATER;
    if (!have_terrain || s->mode != CT_SCENE_FIELD || s->vista || s->front || s->mood == CT_MOOD_CAVE || y1 < 2 * BACK || (!s->back_tiles && y1 < H - 4 && sea < W / 4))
        return;
    foot_row = 8 * y1;
    foot_sea[0] = y1, foot_sea[1] = s->shore || y1 + OUT > T ? 0 : OUT;
    int by_sea = foot_sea[1] && sea >= W / 4;
    for (int x = 0; x < W; x++) {
        int free = 1;   /* (not over what lies below) */
        for (int y = y1; y < H && y < y1 + 3 && y1 < H - 4 && sea < W / 4; y++)
            free &= ter_void[y][x] || !((layer_of(s, 0) && coverage(s, 0, x, y)) || (layer_of(s, 1) && coverage(s, 1, x, y)));
        int any = (layer_of(s, 0) && coverage(s, 0, x, y1 - 1) > 20) || (layer_of(s, 1) && coverage(s, 1, x, y1 - 1) > 20);
        if (!free || !any || ter_void[y1 - 1][x] || (x > 0 && ter_void[y1 - 1][x - 1]) || (x + 1 < W && ter_void[y1 - 1][x + 1]))
            continue;
        float down[2];
        for (int k = 0; k < 2; k++) {   /* per row, at its left and right edge */
            int rock = 0;
            for (int i = -1; i <= 0; i++) {
                int u = x + k + i;
                u = u < 0 ? 0 : u >= W ? W - 1 : u;
                rock += ter_art[y1 - 1][u] == A_ROCK || ter_art[y1 - 1][u] == A_FALL;
            }
            down[k] = s->shore ? 0.0f : 4.0f * (float)rock;
        }
        int from = x;   /* (on a shore a rock ends at the map's foot: the ground beside it goes on) */
        for (int k = 1; s->shore && ter_art[y1 - 1][from] != A_GROUND && k < 2 * W; k++) {
            int u = k & 1 ? x + (k + 1) / 2 : x - k / 2;
            from = u >= 0 && u < W && ter_art[y1 - 1][u] == A_GROUND ? u : from;
        }
        for (int k = 1; by_sea && ter_art[y1 - 1][x] != A_WATER && ter_art[y1 - 1][from] != A_ROCK && k < 24; k++) {
            int u = k & 1 ? x + (k + 1) / 2 : x - k / 2;   /* (a grassy ledge ends there: the rock about it goes on down) */
            from = u >= 0 && u < W && ter_art[y1 - 1][u] == A_ROCK ? u : from;
        }
        for (int out = 0; out < OUT; out++) {
            int at = out % (2 * BACK), y = y1 - 1 - (at < BACK ? at : 2 * BACK - 1 - at);
            while (by_sea && y < y1 - 1 && ter_art[y][from] != ter_art[y1 - 1][from])   /* (a cliff by the sea: no meadow in it) */
                y++;
            float p[4][3], n[4][3];
            for (int k = 0; k < 4; k++) {
                float d = down[k & 1], r = (float)(out + (k >> 1)), h = ter_h[y1][x + (k & 1)] - d * r;
                p[k][0] = 8.0f * (float)(x + (k & 1)), p[k][1] = h, p[k][2] = 8.0f * (float)y1 + 8 * r + h;
                n[k][0] = 0, n[k][1] = 1 - d / 8, n[k][2] = d / 8;
            }
            if (foot_sea[1] && ter_art[y1 - 1][x] == A_WATER) {   /* (with waves of its own: see find_water) */
                int l = layer_of(s, 0) && coverage(s, 0, x, y1 - 1) ? 0 : 1;
                const ct_scene_layer *L = layer_of(s, l);
                uint16_t e = L->tiles[(ter_art[y][x] == A_WATER ? y : y1 - 1) * CT_SCENE_STRIDE + x];
                if (!s3d_emit_corners(c->m, p, pack(L, e, S3D_N_WATER, l ? S3D_BACK : 0), (e & 0x4000) != 0, (e & 0x8000) != 0))
                    for (int j = 0; j < 4; j++)
                        c->m->v[c->m->nv - 4 + j].side = 2, c->m->v[c->m->nv - 4 + j].up = 8;
                continue;
            }
            int as = from;   /* (no foot of a tree without the tree: the snow beside it) */
            for (int k = 1; (rooted[0][y][as] || rooted[1][y][as]) && k < 24; k++) {
                int u = k & 1 ? from + (k + 1) / 2 : from - k / 2;
                as = u >= 0 && u < W && ter_art[y][u] == A_GROUND ? u : as;
            }
            for (int l = 1; l >= 0; l--)
                if (layer_of(s, l) && coverage(s, l, as, y))
                    leaves[l][y][as] == 1 ? leafy_quad(c, l, as, y, p, n) : wood_quad(c, l, as, y, p, n);
        }
    }
}
/* In hills and caves: whether (x, y) is level ground, r px about it too. */
int s3d_level_floor(const ct_scene *s, float x, float y, float r)
{
    int W = 2 * s->map_w, H = 2 * s->map_h;
    if (!have_terrain)
        return 1;
    float lo = 1e6f, hi = -1e6f;
    for (int k = 0; k < 9; k++) {
        int u = (int)(x + r * (float)(k % 3 - 1)) >> 3, v = (int)(y + r * (float)(k / 3 - 1)) >> 3;
        if (u < 0 || v < 0 || u >= W || v >= H || ter_void[v][u] || ter_art[v][u] != A_GROUND)
            return 0;
        for (int j = 0; j < 4; j++) {
            float h = ter_h[v + (j >> 1)][u + (j & 1)];
            lo = fminf(lo, h), hi = fmaxf(hi, h);
        }
    }
    return hi - lo < 7;
}
int s3d_wood_side(int right)
{
    return wood_side[!!right];
}
