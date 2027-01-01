/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d_life.c: what lies and grows about a place, by what kind of
 * place it is (CT_FLORA_*): tufts, flowers, ferns, mushrooms, stones, bones,
 * a few fallen leaves. Small, sparse, always in the same spots, in the colors
 * of the ground it is on; nobody is stopped by it. */
#define MAX_CLUTTER 900
typedef struct { float x, y, size, seed, col[3]; uint8_t cell, lies, sways, glows; } clutter;
static clutter bits[MAX_CLUTTER];
static int n_bits, bits_age;

static int ground_mean(const ct_scene *s, float x, float y, float *rgb)
{
    int n = 0;
    rgb[0] = rgb[1] = rgb[2] = 0;
    for (int k = 0; k < 9; k++) {
        int c = s3d_color_at(s, (int)x + 3 * (k % 3 - 1), (int)y + 3 * (k / 3 - 1));
        for (int i = 0; i < 3 && c >= 0; i++)
            rgb[i] += (float)(c >> (5 * i) & 31) / 31.0f;
        n += c >= 0;
    }
    for (int i = 0; i < 3 && n; i++)
        rgb[i] /= (float)n;
    return n;
}
static int level(const ct_scene *s, float x, float y)
{
    float g = s3d_floor_at(s, x, y);
    return fabsf(s3d_floor_at(s, x - 6, y) - g) < 2.5f && fabsf(s3d_floor_at(s, x + 6, y) - g) < 2.5f &&
           fabsf(s3d_floor_at(s, x, y - 6) - g) < 2.5f && fabsf(s3d_floor_at(s, x, y + 6) - g) < 2.5f;
}
static void bit(float x, float y, int cell, float size, const float *col, int lies, int sways, int glows, float seed)
{
    if (n_bits == MAX_CLUTTER)
        return;
    clutter *b = &bits[n_bits++];
    *b = (clutter){x, y, size, seed, {col[0], col[1], col[2]}, (uint8_t)cell, (uint8_t)lies, (uint8_t)sways, (uint8_t)glows};
}

static void find_clutter(const ct_scene *s)
{
    uint32_t has = s->flora;
    float leaf[3];
    n_bits = 0;
    if (s->mode != CT_SCENE_FIELD || !has || s->vista)
        return;
    int leafy = has & CT_FLORA_LITTER ? s3d_leaf_color(s, leaf) : 0;
    for (int i = 0; i < s->map_w * s->map_h; i++) {
        int j = (int)((uint32_t)i * 2654435761u % (uint32_t)(s->map_w * s->map_h)), x = j % s->map_w, y = j / s->map_w;
        if (!floor_cell(s, x, y))
            continue;
        int wall = blocked(s, x, y - 1) || blocked(s, x - 1, y) || blocked(s, x + 1, y), green = grassy(s, x, y);
        for (int k = 0; k < 3; k++) {
            uint32_t h = number(s->map_id + 77u * (uint32_t)k, (uint32_t)x, (uint32_t)y);
            float u = (float)(16 * x + 2 + (int)(h & 15) % 13), v = (float)(16 * y + 3 + (int)(h >> 4 & 15) % 12), g[3], c[3], own = (float)(h >> 12 & 255) / 255.0f;
            int roll = (int)(h >> 20 & 1023);
            if (s3d_is_water((int)u, (int)v) || s3d_is_water((int)u - 5, (int)v) || s3d_is_water((int)u + 5, (int)v + 3) || !level(s, u, v) ||
                !ground_mean(s, u, v, g) || g[0] + g[1] + g[2] < 0.12f)
                continue;
            if (green) {
                for (int q = 0; q < 3; q++)   /* its own ground's color, in the light */
                    c[q] = fminf(g[q] * (q == 1 ? 1.22f : 1.08f) + 0.015f, 1);
                if (g[1] < g[2] + 0.06f || g[1] < g[0])
                    continue;
                if (has & CT_FLORA_TUFTS && roll < (wall ? 210 : 80))
                    bit(u, v, roll % 7 == 0 ? C_TALL : roll & 1 ? C_TUFT : C_TUFT2, 0.8f + 0.35f * own, c, 0, 1, 0, own);
                else if (has & CT_FLORA_FLOWERS && roll > 975) {
                    static const float petal[5][3] = {{1, 0.95f, 0.90f}, {1, 0.84f, 0.30f}, {0.98f, 0.52f, 0.58f}, {0.66f, 0.62f, 1}, {1, 0.66f, 0.28f}};
                    int kind = (int)(number(s->map_id, (uint32_t)x >> 2, (uint32_t)y >> 2) % 5);   /* (the same kind grows together) */
                    for (int q = 0; q < 2 + (int)(2.9f * own); q++) {
                        float du = u + 4.5f * (float)(q % 2 * 2 - 1) * (0.5f + own) * (float)(q > 0), dv = v + 3.0f * (float)(q / 2);
                        bit(du, dv, C_TUFT2, 0.8f, c, 0, 1, 0, own + 0.2f * (float)q);
                        bit(du, dv + 0.2f, q & 1 ? C_BLOOM : C_BLOOM2, 1, petal[kind], 2, 1, 0, own + 0.2f * (float)q);
                    }
                } else if (has & CT_FLORA_FERNS && wall && roll > 900)
                    bit(u, v, C_FERN, 0.9f + 0.3f * own, c, 0, 1, 0, own);
            }
            if (has & CT_FLORA_SHROOMS && wall && roll > 560 && roll < (green ? 590 : 578))
                for (int q = 0; q < 2 + (int)(2 * own); q++)
                    bit(u + 4.0f * (float)q - 3, v + 1.5f * (float)(q & 1), q & 1 ? C_SHROOM2 : C_SHROOM, 0.75f + 0.2f * own, white, 0, 0, 0, own);
            if (has & CT_FLORA_GLOWCAPS && wall && roll > 600 && roll < 622)
                for (int q = 0; q < 2 + (int)(2.9f * own); q++)
                    bit(u + 4.5f * (float)q - 5, v + 2.0f * (float)(q & 1), C_CAP, 0.7f + 0.35f * fmodf(own + 0.37f * (float)q, 1), white, 0, 0, 1, own + 0.13f * (float)q);
            if (leafy && roll > 640 && roll < 640 + (wall ? 34 : 10)) {
                for (int q = 0; q < 3; q++)
                    c[q] = leaf[q] * (0.62f + 0.35f * own);
                bit(u, v, C_LEAF, 0.55f + 0.2f * own, c, 1, 0, 0, own);
            }
            if (!green) {
                for (int q = 0; q < 3; q++)   /* stones of the place's own stone */
                    c[q] = fminf(g[q] * 1.35f + 0.05f, 1);
                if (has & CT_FLORA_PEBBLES && roll > 700 && roll < (wall ? 790 : 728))
                    bit(u, v, roll & 1 ? C_PEBBLE : C_PEBBLE2, 0.6f + 0.5f * own, c, 0, 0, 0, own);
                else if (has & CT_FLORA_RUBBLE && wall && roll > 800 && roll < 840)
                    bit(u, v, roll & 1 ? C_RUBBLE : C_RUBBLE2, 0.7f + 0.4f * own, c, 0, 0, 0, own);
                else if (has & CT_FLORA_BONES && wall && roll > 850 && roll < 858)
                    bit(u, v, C_BONES, 0.8f, white, 0, 0, 0, own);
            }
        }
    }
}

static void draw_clutter(const ct_scene *s, const s3d_view *v)
{
    for (int k = 0; k < n_bits; k++) {
        const clutter *b = &bits[k];
        if (fabsf(b->x - look[0]) > reach_ + 30 || fabsf(b->y + look[1] - look[2]) > reach_ + 40)
            continue;
        float show = seen_ ? seen_(b->x, b->y) : 1, p[3], a[3], c[3], q[3];
        if (show < 0.02f)
            continue;
        place(s, b->x, b->y, 0.15f, p);
        float w = 0.5f * b->size * (float)art_w[b->cell], h = 0.5f * b->size * (float)art_h[b->cell];
        if (b->lies == 1) {   /* flat, turned its own way */
            float r = 6.28f * b->seed;
            picture(b->cell, p, (const float[3]){w * cosf(r), 0, w * sinf(r)}, (const float[3]){h * sinf(r), 0, -h * cosf(r)}, show, b->col);
            continue;
        }
        float gust = b->sways ? 0.0045f * wind_x() * (1 + 0.6f * sinf(3.1f * clock_ - 0.05f * b->x)) + 0.07f * lump(1.1f * clock_ + 0.02f * b->x, 0.1f) + 0.06f * sinf(2.7f * clock_ + 0.05f * b->x + 6 * b->seed) : 0;
        float top = b->lies == 2 ? 5.2f : 0;   /* (a flower's head, on its stalk) */
        for (int i = 0; i < 3; i++) {
            a[i] = (b->seed > 0.5f ? -w : w) * v->right[i];
            c[i] = h * (v->up[i] + gust * v->right[i]);
            q[i] = p[i] + c[i] + top * (v->up[i] + 1.3f * gust * v->right[i]);
        }
        if (b->glows) {
            static const float glow[3] = {0.30f, 0.95f, 0.85f};
            float on = 0.75f + 0.25f * sinf(0.9f * clock_ + 20 * b->seed), A[3], C[3];
            for (int i = 0; i < 3; i++)
                A[i] = 11 * v->right[i], C[i] = 11 * v->up[i];
            quad(Q_HALO, q, A, C, 0.20f * on * show, 11, b->seed, glow);
        } else if (!b->sways)
            quad(Q_SHADE + 1, (const float[3]){p[0], p[1] + 0.1f, p[2]}, (const float[3]){w + 0.8f, 0, 0}, (const float[3]){0, 0, -1.3f}, 0.34f * show, 1, 0, white);
        picture(b->cell, q, a, c, show, b->col);
    }
}
