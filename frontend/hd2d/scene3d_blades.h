/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d.c: where light grass meets dark grass on a landscape the
 * art has a clean line, two carpets side by side. Here blades of the lighter
 * one, each a pixel wide, reach over the darker. */
enum { BLADE_W = 8 * T, BLADE_R = 3, MAX_BLADES = 9000 };

static void emit_blades(build_ctx *c)
{
    static float sum[BLADE_W + 1][BLADE_W + 1], tone[BLADE_W][BLADE_W], raw[BLADE_W][BLADE_W];
    static uint16_t cnt[BLADE_W][BLADE_W];
    const ct_scene *s = c->s;
    int W = 16 * s->map_w, H = 16 * s->map_h, n = 0, any = 0;
    if (!have_terrain || W > BLADE_W || H > BLADE_W)
        return;
    /* How light the grass is about each pixel (0: no grass there). */
    for (int ty = 0; ty < H / 8; ty++)
        for (int tx = 0; tx < W / 8; tx++) {
            uint16_t px[64];
            int is = ter_art[ty][tx] == A_GROUND;
            if (is)
                ground_colors(s, tx, ty, px);
            for (int k = 0; k < 64; k++) {
                int p = is ? px[k] : 0xFFFF, r = p & 31, g = p >> 5 & 31, b = p >> 10 & 31;
                int ok = p != 0xFFFF && g >= 5 && 4 * r <= 5 * g && 4 * b <= 3 * g;
                tone[8 * ty + (k >> 3)][8 * tx + (k & 7)] = ok ? 0.3f * (float)r + 0.55f * (float)g + 0.15f * (float)b : 0;
                raw[8 * ty + (k >> 3)][8 * tx + (k & 7)] = 2 * b <= g ? tone[8 * ty + (k >> 3)][8 * tx + (k & 7)] : 0;   /* (stones are greyer) */
                any += ok;
            }
        }
    if (any < 2000)
        return;
    /* (a mean of 7 x 7, by running sums) */
    enum { D = 2 * BLADE_R + 1 };
    for (int y = 0; y < H; y++) {
        float t = 0;
        int m = 0;
        for (int x = 0; x < W + BLADE_R; x++) {
            if (x < W)
                t += tone[y][x], m += tone[y][x] > 0;
            if (x >= D)
                t -= tone[y][x - D], m -= tone[y][x - D] > 0;
            if (x >= BLADE_R)
                sum[y][x - BLADE_R] = t, cnt[y][x - BLADE_R] = (uint16_t)m;
        }
    }
    for (int x = 0; x < W; x++) {
        float t = 0;
        int m = 0;
        for (int y = 0; y < H + BLADE_R; y++) {
            if (y < H)
                t += sum[y][x], m += cnt[y][x];
            if (y >= D)
                t -= sum[y - D][x], m -= cnt[y - D][x];
            if (y >= BLADE_R)
                tone[y - BLADE_R][x] = m >= D * D - 2 ? t / (float)m : 0;
        }
    }
    static const int8_t dir[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};   /* to the lighter */
    for (int y = 6; y < H - 6; y++)
        for (int x = 6; x < W - 6; x++)
            for (int k = 0; k < 4 && tone[y][x] > 0 && n < MAX_BLADES; k++) {
                int dx = dir[k][0], dy = dir[k][1];
                float lo = tone[y - 5 * dy][x - 5 * dx], hi = tone[y + 5 * dy][x + 5 * dx];
                if (lo <= 0 || hi < 1.18f * lo || hi > 1.75f * lo)   /* (more than that: a stone) */
                    continue;
                float mid = 0.5f * (lo + hi);
                if (tone[y][x] >= mid || tone[y + dy][x + dx] < mid)
                    continue;
                float a = tree_rand(x, y, 51 + k), b = tree_rand(dx ? y / 3 : x / 3, dx ? x / 8 : y / 8, 55);
                int len = (int)(1 + 4.5f * a * a + 4.0f * b * tree_rand(x, y, 61)), from = 1 + (int)(3.99f * tree_rand(x, y, 71));
                len = dx && len > 3 ? 3 : len;   /* (grass stands: short to the sides) */
                int u = x + from * dx, v = y + from * dy, l = goes_over(s, u >> 3, v >> 3) ? 1 : 0;
                if (raw[v][u] < 0.8f * hi || raw[v][u] > 1.3f * hi)
                    continue;
                if (!layer_of(s, l) || map_color(s, layer_of(s, l), u, v) < 0)
                    l = !l;
                const ct_scene_layer *L = layer_of(s, l);
                if (!L || L->bpp != 4 || map_color(s, L, u, v) < 0)
                    continue;
                int x0 = dx > 0 ? x - len + 1 : x, y0 = dy > 0 ? y - len + 1 : y, w = dx ? len : 1, h = dx ? 1 : len;
                float p[4][3];
                for (int j = 0; j < 4; j++) {
                    float X = (float)(x0 + (j & 1) * w), Y = (float)(y0 + (j >> 1) * h), up = ground_at(s, X, Y) + 0.16f;
                    p[j][0] = X, p[j][1] = up, p[j][2] = Y + up;
                }
                uint16_t e = L->tiles[(v >> 3) * CT_SCENE_STRIDE + (u >> 3)];
                if (s3d_emit_corners(c->m, p, pack(L, e, S3D_N_TERRAIN, 0), 0, 0))
                    return;
                s3d_vertex *q = &c->m->v[c->m->nv - 4];
                for (int j = 0; j < 4; j++) {   /* (one pixel's color, all of it) */
                    float tu = (float)(u & 7) + (j & 1 ? 0.6f : 0.4f), tv = (float)(v & 7) + (j >> 1 ? 0.6f : 0.4f);
                    q[j].u = e & 0x4000 ? 8 - tu : tu;
                    q[j].v = e & 0x8000 ? 8 - tv : tv;
                    q[j].side = 0;
                    q[j].up = 4;
                    q[j].cell = 0;
                }
                n++;
            }
}
