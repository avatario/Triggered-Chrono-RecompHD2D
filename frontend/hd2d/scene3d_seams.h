/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d.c: straight seams in the art of a landscape, where rock in
 * the light is set tile to tile against rock in the shade. (Not the ground:
 * its patches are meant.)
 * In the flat picture they pass for a fold; on real rock they are a line
 * drawn with a ruler. Found as a map is shown, each evened out over a few
 * tiles to both sides: for every tile how much brighter it gets at its left,
 * right, top and bottom edge (the shader goes from one to the other). */

enum { SEAM_REACH = 3, SEAM_T = S3D_ROOM_TILES };
typedef struct { float rgb[4][3], in[2]; uint8_t is, ok; } seam_tile;   /* its left, right, top, bottom strip; how it changes across, down */

static float seam_lum(const float *c) { return 0.3f * c[0] + 0.55f * c[1] + 0.15f * c[2] + 0.02f; }

static const seam_tile *seam_of(const ct_scene *s, int l, int x, int y)
{
    static seam_tile all[2][0x2000];
    if (x < 0) {
        memset(all, 0, sizeof all);
        return NULL;
    }
    const ct_scene_layer *L = layer_of(s, l);
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    seam_tile *t = &all[l][e & 0x1FFF];   /* (turned round: as it lies) */
    static uint16_t word[2][0x2000];
    if (t->is && word[l][e & 0x1FFF] == e)
        return t;
    word[l][e & 0x1FFF] = e;
    memset(t, 0, sizeof *t);
    t->is = 1;
    int n[4] = {0};
    for (int k = 0; k < 64; k++) {
        uint32_t a = tile_addr(L, e) + (uint32_t)(k >> 3);
        unsigned b = 7u - (k & 7), w0 = s->vram[a & S3D_ADDR_MASK] >> b, w1 = s->vram[(a + 8) & S3D_ADDR_MASK] >> b;
        unsigned c = (w0 & 1) | (w0 >> 8 & 1) << 1 | (w1 & 1) << 2 | (w1 >> 8 & 1) << 3;
        if (!c)
            return t;   /* (not whole) */
        uint16_t p = s->cgram[(L->pal_base + (e >> 10 & 7) * 16 + c) & 0xFF];
        int px = e & 0x4000 ? 7 - (k & 7) : k & 7, py = e & 0x8000 ? 7 - (k >> 3) : k >> 3;
        int in[4] = {px < 3, px > 4, py < 3, py > 4};
        for (int g = 0; g < 4; g++)
            if (in[g]) {
                t->rgb[g][0] += (float)(p & 31) / 31, t->rgb[g][1] += (float)(p >> 5 & 31) / 31, t->rgb[g][2] += (float)(p >> 10 & 31) / 31;
                n[g]++;
            }
    }
    for (int g = 0; g < 4; g++)
        for (int k = 0; k < 3; k++)
            t->rgb[g][k] /= (float)n[g];
    for (int k = 0; k < 2; k++)
        t->in[k] = log2f(seam_lum(t->rgb[2 * k + 1]) / seam_lum(t->rgb[2 * k]));
    t->ok = 1;
    return t;
}

/* What lies at (x, y) for this: the tile seen there, if it is rock. */
static const seam_tile *seam_at(const ct_scene *s, int x, int y, char *kind)
{
    *kind = 0;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        if (!L || L->bpp != 4 || !L->shapes || (l == 0 && goes_over(s, x, y)))
            continue;
        const seam_tile *t = seam_of(s, l, x, y);
        if (!t->ok) {
            if (!tile_empty(s, L, L->tiles[y * CT_SCENE_STRIDE + x]))
                return NULL;
            continue;
        }
        char k = L->shapes[y * CT_SCENE_STRIDE + x];
        *kind = k;
        return k == CT_SHAPE_ROCK ? t : NULL;
    }
    return NULL;
}

/* out: SEAM_T * SEAM_T * 4, 128: as drawn, 32 to twice as bright. Returns how many seams. */
int s3d_seams(const ct_scene *s, uint8_t *out)
{
    static const seam_tile *at[SEAM_T][SEAM_T];
    static char kind[SEAM_T][SEAM_T];
    static float add[SEAM_T][SEAM_T][4];
    memset(out, 128, SEAM_T * SEAM_T * 4);
    int W = s->map_w * 2 < SEAM_T ? s->map_w * 2 : SEAM_T, H = s->map_h * 2 < SEAM_T ? s->map_h * 2 : SEAM_T, rock = 0, found = 0;
    seam_of(s, 0, -1, 0);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            at[y][x] = seam_at(s, x, y, &kind[y][x]);
            rock += kind[y][x] == CT_SHAPE_ROCK;
        }
    if (rock < 40)   /* (no landscape) */
        return 0;
    memset(add, 0, sizeof add);
    for (int down = 0; down < 2; down++) {   /* seams that run down, then across */
        int A = down ? H : W, B = down ? W : H;
#define AT_(a, b) (down ? at[a][b] : at[b][a])
#define KIND_(a, b) (down ? kind[a][b] : kind[b][a])
        for (int a = 1; a < A; a++) {
            static float j[SEAM_T];
            static uint8_t known[SEAM_T];
            float sum = 0, in = 0;
            int from = 0, n = 0, gap = 0, sign = 0;
            for (int b = 0; b <= B; b++) {
                const seam_tile *p = b < B ? AT_(a - 1, b) : NULL, *q = b < B ? AT_(a, b) : NULL;
                int stop = b == B || KIND_(a - 1, b) == CT_SHAPE_FLOOR || KIND_(a, b) == CT_SHAPE_FLOOR;
                if (b < B)
                    known[b] = 0;
                if (!stop && p && q) {
                    const float *c = p->rgb[2 * down + 1], *d = q->rgb[2 * down];
                    float lc = seam_lum(c), ld = seam_lum(d), far = 0;
                    for (int k = 0; k < 3; k++)
                        far = fmaxf(far, fabsf(c[k] / lc - d[k] / ld));
                    j[b] = log2f(ld / lc);
                    int is = far > 0.5f || fabsf(j[b]) < 0.05f ? 0 : j[b] > 0 ? 1 : -1;
                    if (is && (!n || is == sign)) {
                        if (!n)
                            from = b;
                        known[b] = 1;
                        sign = is;
                        sum += fabsf(j[b]);
                        in += (float)is * 0.5f * (p->in[down] + q->in[down]);
                        n++;
                        gap = 0;
                        continue;
                    }
                    stop = 1;
                    b -= n > 0;   /* (it may begin another) */
                } else if (!stop && n && ++gap <= 2)   /* (something on it, half over it) */
                    continue;
                float mean = n ? sum / (float)n : 0;
                int to = b < B ? b : B;
                while (n && to > from && !known[to - 1])
                    to--;
                if (n >= 3 && mean > 0.33f && mean > 1.4f * in / (float)n)
                    for (int i = from, til = from; i < to; i++) {
                        if (i >= til) {   /* as far as there is room for it: where it cannot run out it would end in a line of its own */
                            for (from = i, til = i; til < to; til++) {
                                int room = 1;
                                for (int k = -SEAM_REACH; k < SEAM_REACH && room; k++)
                                    room = a + k >= 0 && a + k < A && (!KIND_(a + k, til) || KIND_(a + k, til) == CT_SHAPE_ROCK);
                                if (!room)
                                    break;
                            }
                            if (til < from + 3) {
                                i = til > i ? til - 1 : i;
                                til = i + 1;
                                continue;
                            }
                        }
                        float g = (float)sign * mean;
                        if (known[i])
                            g = 0.5f * (g + j[i]);
                        int end = i - from < til - 1 - i ? i - from : til - 1 - i;
                        g = (g > 1.8f ? 1.8f : g < -1.8f ? -1.8f : g) * (end ? 0.5f : 0.3f);   /* (weaker towards the seam's own ends) */
                        for (int side = 0; side < 2; side++)
                            for (int k = 0; k < SEAM_REACH; k++) {
                                int u = side ? a + k : a - 1 - k;
                                if (u < 0 || u >= A || (KIND_(u, i) && KIND_(u, i) != CT_SHAPE_ROCK))
                                    break;
                                float *v = down ? add[u][i] : add[i][u], amt = side ? -g : g;
                                v[2 * down + !side] += amt * (float)(SEAM_REACH - k) / SEAM_REACH;
                                v[2 * down + side] += amt * (float)(SEAM_REACH - 1 - k) / SEAM_REACH;
                            }
                        found++;
                    }
                sum = in = 0;
                n = gap = sign = 0;
            }
        }
#undef AT_
#undef KIND_
    }
    for (int y = 0; y < H && found; y++)
        for (int x = 0; x < W; x++)
            for (int k = 0; k < 4; k++) {
                float v = 128.0f + 64.0f * add[y][x][k];
                out[(y * SEAM_T + x) * 4 + k] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
            }
    return found;
}
