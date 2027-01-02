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
    if (n_bits == MAX_CLUTTER || (sways != 2 && s3d_in_way(now, x, y, 2)))   /* (2: hangs on a wall) */
        return;
    clutter *b = &bits[n_bits++];
    *b = (clutter){x, y, size, seed, {col[0], col[1], col[2]}, (uint8_t)cell, (uint8_t)lies, (uint8_t)sways, (uint8_t)glows};
}

/* How bright what lies there is to be: as its ground is. */
static void as_ground(const ct_scene *s, float u, float v, float amt, float *c)
{
    float g[3];
    ground_mean(s, u, v, g);
    float m = (g[0] + g[1] + g[2]) / 3;
    for (int q = 0; q < 3; q++)
        c[q] = fminf(amt * (0.34f + 1.1f * m) * (0.45f + 0.55f * g[q] / fmaxf(m, 0.05f)), 1);
}
/* Those who were here before: one thing to a cave or two, each told by what
   lies together. */
static void find_story(const ct_scene *s)
{
    static float at[10][2];
    int n = 0;
    uint32_t r = number(s->map_id + 4711u, 3, 5) | 1;
    for (int go = 0; go < 500 && n < 10; go++) {
        r = r * 1664525u + 1013904223u;
        int x = 2 + (int)((r >> 8) % (uint32_t)(s->map_w - 4)), y = 2 + (int)((r >> 19) % (uint32_t)(s->map_h - 4)), ok = blocked(s, x, y - 2) || blocked(s, x, y - 1);
        for (int j = 0; j < 2 && ok; j++)
            for (int i = -1; i <= 1 && ok; i++)
                ok = floor_cell(s, x + i, y + j);
        float u = 16.0f * (float)x + 8, v = 16.0f * (float)y + 8, c[3], e[3], g[3];
        for (int k = 0; k < n && ok; k++)
            ok = fabsf(at[k][0] - u) + fabsf(at[k][1] - v) > 210;
        for (int k = 0; k < s->n_chests && ok; k++)
            ok = abs(s->chest[k].x - (int)u) + abs(s->chest[k].y - (int)v) > 44;
        if (!ok || !level(s, u, v) || !ground_mean(s, u, v, g) || g[0] + g[1] + g[2] < 0.12f || s3d_is_water((int)u, (int)v))
            continue;
        int what = (int)((s->map_id + (uint32_t)n * 2u) % 5);
        at[n][0] = u, at[n++][1] = v;
        as_ground(s, u, v, 1.15f, c);
        memcpy(e, c, sizeof e);
        if (what == 0) {          /* a camp: the fire long out, and what they wrote last */
            bit(u, v, C_COALS, 1, c, 0, 0, 0, 0.3f);
            bit(u + 15, v + 5, C_BOOK, 0.8f, c, 0, 0, 0, 0.7f);
            bit(u - 14, v + 7, C_PICK, 1, c, 0, 0, 0, 0.2f);
            bit(u + 20, v + 10, C_PAPER, 0.8f, c, 1, 0, 0, 0.83f);
        } else if (what == 1) {   /* somebody dug, and didn't get through */
            bit(u - 6, v - 2, C_RUBBLE, 1.2f, c, 0, 0, 0, 0.3f);
            bit(u + 7, v - 1, C_RUBBLE2, 1.1f, c, 0, 0, 0, 0.8f);
            bit(u + 2, v + 6, C_PICK, 1, c, 0, 0, 0, 0.7f);
            bit(u - 13, v + 7, C_BONES, 0.9f, c, 0, 0, 0, 0.3f);
        } else if (what == 2) {   /* ribs to walk between: the far ones first */
            for (int k = 0; k < 5; k++)
                bit(u + 1.2f * (float)k, v - 7 + 5.5f * (float)k, C_RIB, 1.28f - 0.07f * (float)((k - 1) * (k - 1)), c, 0, 0, 0, 0.3f);
            bit(u + 9, v + 21, C_SKULL, 1.1f, c, 0, 0, 0, 0.3f);
        } else if (what == 3) {   /* a hall once */
            bit(u - 15, v - 3, C_PILLAR, 1.25f, c, 0, 0, 0, 0.3f);
            bit(u + 15, v - 2, C_STUMP, 1.25f, c, 0, 0, 0, 0.3f);
            bit(u + 7, v + 8, C_RUBBLE, 1, c, 0, 0, 0, 0.6f);
        } else {                  /* a god nobody knows, up to its chin in the ground */
            bit(u, v, C_HEAD, 1.35f, c, 0, 0, 0, 0.3f);
            bit(u - 16, v + 4, C_CAP, 0.9f, white, 0, 0, 1, 0.4f);
            bit(u + 15, v + 3, C_CAP, 0.8f, white, 0, 0, 1, 0.7f);
        }
    }
}
static void find_walls(const ct_scene *s, uint32_t has)   /* what hangs on its walls, and is drawn there */
{
    int marks = 0;
    for (int y = 3; y < s->map_h - 1; y++)
        for (int x = 1; x < s->map_w - 1; x++) {
            if (!floor_cell(s, x, y) || !blocked(s, x, y - 1) || !blocked(s, x, y - 2))
                continue;
            uint32_t h = number(s->map_id + 991u, (uint32_t)x, (uint32_t)y);
            float own = (float)(h >> 12 & 255) / 255.0f, u = (float)(16 * x + 2 + (int)(h & 7)), v = 16.0f * (float)y - 14, c[3], g[3];
            int roll = (int)(h >> 20 & 1023);
            if (!ground_mean(s, u, v, g) && !ground_mean(s, u, v + 16, g))
                continue;
            as_ground(s, u, v + 18, 1.0f, c);
            if (has & CT_FLORA_ROOTS && roll < 270) {
                bit(u, v - 5 * own, roll & 1 ? C_ROOT : C_ROOT2, 1 + 0.5f * own, c, 0, 2, 0, own);
                if (roll < 90)
                    bit(u + 9, v - 3, C_ROOT2, 0.9f + 0.4f * own, c, 0, 2, 0, 1 - own);
            } else if (has & CT_FLORA_STORY && roll > 985 && marks < 5) {
                for (int q = 0; q < 3; q++)
                    c[q] = 0.55f + 0.25f * c[q];
                marks++;
                bit(u, v - 5, roll & 1 ? C_CHALK : C_CHALK2, 0.9f, c, 0, 2, 0, 0.3f);
            }
        }
}

/* The colors of a place's bare ground: those that many cells of its floor
   have. What the art shows there else is a plant, a stone, a thing: nothing
   is put on top of that. */
static uint8_t bare_[32768];
static void learn_ground(const ct_scene *s)
{
    static uint16_t in_[32768], last[32768];
    int cells = 0;
    memset(in_, 0, sizeof in_), memset(last, 0, sizeof last);
    for (int y = 0; y < s->map_h; y++)
        for (int x = 0; x < s->map_w; x++) {
            if (!floor_cell(s, x, y))
                continue;
            cells++;
            for (int k = 0; k < 64; k++) {
                int p = s3d_color_at(s, 16 * x + 2 * (k & 7) + (k >> 3 & 1), 16 * y + 2 * (k >> 3));
                if (p >= 0 && last[p & 0x7FFF] != cells)
                    last[p & 0x7FFF] = (uint16_t)cells, in_[p & 0x7FFF]++;
            }
        }
    for (int k = 0; k < 32768; k++)
        bare_[k] = in_[k] > 2 && 9 * in_[k] >= cells;
}
/* Whether what stands at (x, y), some px wide and high, has only that under
   and behind it. */
static int on_bare(const ct_scene *s, float x, float y, int half_, int high)
{
    int n = 0, odd = 0;
    for (int j = -high; j <= 2; j += 2)
        for (int i = -half_; i <= half_; i += 2) {
            int p = s3d_color_at(s, (int)x + i, (int)y + j);
            n++, odd += p < 0 || !bare_[p & 0x7FFF];
        }
    return 7 * odd <= n;
}

/* A cave's ways out, and which way is in: a few weeds there, and now and then
   something the wind brings along. */
static struct { float x, y, in[2], col[3]; } mouth[6];
static int n_mouths;
static void find_mouths(const ct_scene *s)
{
    n_mouths = 0;
    for (int y = 1; y < s->map_h - 1; y++)
        for (int x = 1; x < s->map_w - 1 && n_mouths < 6; x++) {
            if (!(s->cells[y * CT_SCENE_MAX_CELLS + x].flags & CT_CELL_EVENT))
                continue;
            float X = 16.0f * (float)x + 8, Y = 16.0f * (float)y + 8, sum[2] = {0, 0};
            int room = 0, apart = 1;
            for (int k = 0; k < n_mouths; k++)
                apart &= fabsf(mouth[k].x - X) + fabsf(mouth[k].y - Y) > 130;
            for (int j = -4; j <= 4 && apart; j++)
                for (int i = -4; i <= 4; i++)
                    if (floor_cell(s, x + i, y + j))
                        sum[0] += (float)i, sum[1] += (float)j, room++;
            float far_ = hypotf(sum[0], sum[1]);
            if (!apart || room < 8 || far_ < 0.9f * (float)room)   /* (an opening has its floor to one side) */
                continue;
            mouth[n_mouths].x = X, mouth[n_mouths].y = Y;
            mouth[n_mouths].in[0] = sum[0] / far_, mouth[n_mouths].in[1] = sum[1] / far_;
            as_ground(s, X + 20 * sum[0] / far_, Y + 20 * sum[1] / far_, 1.25f, mouth[n_mouths].col);
            uint32_t h = number(s->map_id + 313u, (uint32_t)x, (uint32_t)y);
            int grown = 0;
            for (int k = 0; k < 9 && grown < 2 + (int)(h & 1); k++) {   /* (one small patch) */
                h = h * 1664525u + 1013904223u;
                float u = X + 24 * sum[0] / far_ + (float)(h >> 24 & 31) - 16, v = Y + 24 * sum[1] / far_ + (float)(h >> 17 & 31) - 16, own = (float)(h >> 9 & 255) / 255.0f, c[3];
                if (!floor_cell(s, (int)u >> 4, (int)v >> 4) || !level(s, u, v) || s3d_is_water((int)u, (int)v) || !on_bare(s, u, v, 5, 8))
                    continue;
                as_ground(s, u, v, 1.1f, c);
                c[0] = 0.5f * c[0] + 0.20f, c[1] = 0.5f * c[1] + 0.21f, c[2] = 0.35f * c[2] + 0.07f;
                bit(u, v, grown & 1 ? C_TUFT : C_TALL, 0.85f + 0.4f * own, c, 0, 3, 0, own);
                grown++;
            }
            n_mouths++;
        }
}
static void draw_mouths(const ct_scene *s, const s3d_view *v)
{
    for (int k = 0; k < n_mouths; k++) {
        float slot = floorf(clock_ / 9.0f + 0.37f * (float)k), t = 9.0f * (clock_ / 9.0f + 0.37f * (float)k - slot);
        uint32_t h = number(s->map_id + 17u * (uint32_t)k, (uint32_t)(int)slot, 9);
        for (int q = 0; q < 2; q++, h = h * 1664525u + 1013904223u) {
            float own = (float)(h >> 8 & 255) / 255.0f, at = t - 1.3f * (float)q - 2 * own;
            if (h >> 28 > 4 || at < 0 || at > 5)   /* (a third of the time) */
                continue;
            float run = (52 + 40 * own) * (1 - expf(-0.75f * at)), side = 7 * sinf(1.7f * at + 9 * own) + 18 * (own - 0.5f);
            float x = mouth[k].x + mouth[k].in[0] * run - mouth[k].in[1] * side, y = mouth[k].y + mouth[k].in[1] * run + mouth[k].in[0] * side;
            float hop = 9 * fabsf(sinf(2.4f * at + 6 * own)) * expf(-0.55f * at), r = 5.5f * (1 - expf(-0.6f * at)) * (own > 0.5f ? 2.0f : -2.0f), p[3], a[3], c[3], col[3];
            float show = (seen_ ? seen_(x, y) : 1) * fminf(2.5f * at, 1) * fminf(1.2f * (5 - at), 1);
            if (show < 0.02f || !floor_cell(s, (int)x >> 4, (int)y >> 4))
                continue;
            place(s, x, y, 0.6f + hop, p);
            int cell = h >> 20 & 1 ? C_LEAF : C_TUFT2;
            float w = 0.33f * (float)art_w[cell], e = 0.33f * (float)art_h[cell];
            for (int i = 0; i < 3; i++) {
                a[i] = w * (cosf(r) * v->right[i] + sinf(r) * v->up[i]);
                c[i] = e * (cosf(r) * v->up[i] - sinf(r) * v->right[i]);
                col[i] = mouth[k].col[i] * (i == 0 ? 0.95f : i == 1 ? 0.72f : 0.42f);
            }
            p[1] += e;
            picture(cell, p, a, c, show, col);
        }
    }
}

static void find_clutter(const ct_scene *s)
{
    n_mouths = 0;
    uint32_t has = s->flora;
    float leaf[3];
    n_bits = 0;
    if (s->mode != CT_SCENE_FIELD || !has || s->vista)
        return;
    learn_ground(s);
    if (s->sewer)
        find_trash(s);
    if (has & CT_FLORA_STORY && s->map_w > 8 && s->map_h > 8)
        find_story(s);
    if (has & CT_FLORA_ROOTS)
        find_mouths(s);
    if (has & (CT_FLORA_ROOTS | CT_FLORA_STORY))
        find_walls(s, has);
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
                !ground_mean(s, u, v, g) || g[0] + g[1] + g[2] < 0.12f || !on_bare(s, u, v, 5, 8))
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
    draw_mouths(s, v);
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
        float gust = b->sways == 1 ? 0.0045f * wind_x() * (1 + 0.6f * sinf(3.1f * clock_ - 0.05f * b->x)) + 0.07f * lump(1.1f * clock_ + 0.02f * b->x, 0.1f) + 0.06f * sinf(2.7f * clock_ + 0.05f * b->x + 6 * b->seed) : 0;
        if (b->sways == 3)   /* (in the draught of a way out: always a little, by fits more) */
            gust = 0.10f * sinf(3.3f * clock_ + 0.09f * b->x + 2 * b->seed) + 0.14f * lump(0.45f * clock_ + 0.01f * b->x, 0.3f) + 0.05f * sinf(7.9f * clock_ + 9 * b->seed);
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
