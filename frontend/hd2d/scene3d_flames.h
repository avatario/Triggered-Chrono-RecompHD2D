/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d.c: the flames and lamps that are part of the map's
 * picture (ct_scene.lamp). Where each flame is, and how big, is read off
 * the art: what glows about the lamp's middle, in one piece. The renderer
 * takes those pixels out (s3d_flame_map; scene3d.frag, flameless) and
 * burns a fire with depth there instead (s3d_fx_flame). */
#define MAX_FLAMES 160
#define FLAME_BOX 24        /* px to each side of a lamp's middle that are looked at */
#define FLAME_LOOKS 5       /* times: a flame moves */
static struct {
    s3d_flame f;
    int16_t x0, y0, x1, y1;
    uint8_t lamp, layer, hue, stale, looks, half;
    int16_t lx, ly;          /* its lamp */
    float want, w, h, at[3];
} flames[MAX_FLAMES];
static int n_flames, flames_tick, grounded;
static uint8_t flame_looks[CT_SCENE_MAX_LAMPS];
static uint32_t flame_map[S3D_FLAME_WORDS];

/* Of a flame's own colors? 1 warm, 2 blue, 3 green; 0: any, its hottest
   (as in scene3d.frag). */
static int flame_hue(const float *c)
{
    return c[2] > c[0] + 0.15f && c[2] >= c[1] ? 2 : c[1] > c[0] + 0.15f ? 3 : 1;
}
static int flameish(const float *c, int hue)
{
    float lo = fminf(c[0], fminf(c[1], c[2])), hi = fmaxf(c[0], fmaxf(c[1], c[2]));
    if (lo > 0.6f && hi > 0.85f)
        return 1;
    return hue == 1 ? (c[0] > 0.66f && c[0] - c[2] > 0.36f) || (c[0] > 0.36f && c[1] < 0.3f * c[0] && c[2] < 0.3f * c[0]) : hue == 2 ? c[2] > 0.6f && c[2] - c[0] > 0.3f
                                                                     : c[1] > 0.5f && c[1] - c[0] > 0.25f;
}

/* The rim of one: the same color, darker. */
static int rimish(const float *c, int hue)
{
    return hue == 1 ? c[0] > 0.18f && c[1] < 0.62f * c[0] && c[2] < 0.5f * c[0]
         : hue == 2 ? c[2] > 0.25f && c[2] > 1.6f * c[0] : c[1] > 0.14f && c[1] > 1.5f * c[0] && c[1] > 1.2f * c[2];
}

/* The art's flame out, pixel by pixel: what has a flame's color and is joined
   to it, and what of its rim moves or is next to it. What goes there instead
   runs smoothly from the still pixels about it, sooty towards the middle. */
enum { FLAME_PX = 8 * CT_SCENE_STRIDE, FILL_W = 112 };
static uint16_t flame_seen[2][FLAME_PX * FLAME_PX];   /* its color, the last time (bit 15: any) */
static uint8_t flame_px[2][FLAME_PX * FLAME_PX];      /* 1: a flame's */
static int n_patches, changed_px;

static int raw_pixel(const ct_scene *s, const ct_scene_layer *L, int x, int y, float *c)
{
    if (!map_pixel(s, L, x, y, c))
        return c[0] = c[1] = c[2] = 0, 0x8000;
    return 0x8000 | (int)(c[0] * 31 + 0.5f) | (int)(c[1] * 31 + 0.5f) << 5 | (int)(c[2] * 31 + 0.5f) << 10;   /* (black: as none) */
}

static void fill_flame(const ct_scene *s, int coals, float soot, int l, int X0, int Y0, int X1, int Y1)
{
    static float v[FILL_W * FILL_W][3];
    static uint8_t d[FILL_W * FILL_W];   /* how far in, 0: known; 255: nothing there */
    const ct_scene_layer *L = layer_of(s, l), *other = layer_of(s, !l);
    int w = X1 - X0 + 1, h = Y1 - Y0 + 1;
    float avg[3] = {0}, n = 0, c[3];
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int q = y * w + x, X = X0 + x, Y = Y0 + y, m = flame_px[l][Y * FLAME_PX + X];
            int has = !m && map_pixel(s, L, X, Y, c);
            if (!has && !m)
                has = other && other->bpp == 4 && !flame_px[!l][Y * FLAME_PX + X] && map_pixel(s, other, X, Y, c);
            d[q] = m ? 100 : has ? 0 : 255;
            for (int i = 0; i < 3; i++) {
                v[q][i] = has ? c[i] : 0;
                avg[i] += v[q][i];
            }
            n += (float)has;
        }
    for (int q = 0; q < w * h; q++)
        for (int i = 0; i < 3 && d[q]; i++)
            v[q][i] = n > 0 ? avg[i] / n : 0.05f;
    static int todo[FILL_W * FILL_W];
    int n_todo = 0;
    for (int q = 0; q < w * h; q++)
        if (d[q] && d[q] != 255)
            todo[n_todo++] = q;
    for (int t = 0; t < 90; t++)
        for (int k = 0; k < n_todo; k++) {
            int q = todo[t & 1 ? n_todo - 1 - k : k], x = q % w, y = q / w, m = 0, in = 100;
            float sum[3] = {0};
            const int at[4] = {x ? q - 1 : -1, x < w - 1 ? q + 1 : -1, y ? q - w : -1, y < h - 1 ? q + w : -1};
            for (int a = 0; a < 4; a++)
                if (at[a] >= 0 && d[at[a]] != 255) {
                    for (int i = 0; i < 3; i++)
                        sum[i] += v[at[a]][i];
                    m++;
                    in = d[at[a]] < in ? d[at[a]] : in;
                }
            for (int i = 0; i < 3 && m; i++)
                v[q][i] = sum[i] / (float)m;
            d[q] = (uint8_t)(in < 99 ? in + 1 : 100);
        }
    for (int ty = Y0 >> 3; ty <= Y1 >> 3; ty++)
        for (int tx = X0 >> 3; tx <= X1 >> 3; tx++) {
            int any = 0;
            for (int k = 0; k < 100 && !any; k++) {   /* (one more to each side: they blend) */
                int X = 8 * tx - 1 + k % 10, Y = 8 * ty - 1 + k / 10;
                any = X >= X0 && Y >= Y0 && X <= X1 && Y <= Y1 && flame_px[l][Y * FLAME_PX + X];
            }
            if (!any)
                continue;
            uint32_t *e = &flame_map[ty * CT_SCENE_STRIDE + tx];
            int at = (int)(*e >> (10 * l) & 1023);
            if (!at) {
                if (n_patches >= S3D_FLAME_PATCHES - 1)
                    continue;
                at = ++n_patches;
                *e |= (uint32_t)at << (10 * l);
                memset(&flame_map[CT_SCENE_STRIDE * CT_SCENE_STRIDE + 64 * at], 0, 64 * sizeof *flame_map);
            }
            uint32_t *to = &flame_map[CT_SCENE_STRIDE * CT_SCENE_STRIDE + 64 * at];
            for (int k = 0; k < 64; k++) {
                int X = 8 * tx + (k & 7), Y = 8 * ty + (k >> 3);
                if (X < X0 || Y < Y0 || X > X1 || Y > Y1)
                    continue;
                int q = (Y - Y0) * w + X - X0, m = flame_px[l][Y * FLAME_PX + X];
                float in = d[q] == 255 ? 0 : fminf((float)d[q], 5) / 5, dark = 1 - soot * in;
                uint32_t o = 1u << 26 | (uint32_t)m << 24;
                /* (layer 0 gives way to whatever layer 1 has: the same with its flame there or not) */
                if (m && other && other->bpp == 4 && (!l || !flame_px[!l][Y * FLAME_PX + X]) && map_pixel(s, other, X, Y, c))
                    o |= 1u << 25;
                static const float ember[3] = {0.34f, 0.09f, 0.04f};
                for (int i = 0; i < 3; i++)
                    o |= (uint32_t)(255 * fminf(coals ? v[q][i] + (ember[i] - v[q][i]) * fminf(2 * in, 1) : v[q][i] * dark, 1)) << (8 * i);
                to[k] = o;
            }
        }
}

/* 1: something new of it seen, and out. */
static int mark_flame(const ct_scene *s, int j)
{
    int hue = flames[j].hue, small = flames[j].f.kind == CT_LAMP_CANDLES, new_ = 0;
    int mx = small ? 1 : 9, up = small ? 2 : 12, down = small ? 1 : 22;
    int X0 = flames[j].x0 - mx, X1 = flames[j].x1 + mx, Y0 = flames[j].y0 - up, Y1 = flames[j].y1 + down;
    X0 = X0 < 0 ? 0 : X0, Y0 = Y0 < 0 ? 0 : Y0;
    X1 = X1 > FLAME_PX - 1 ? FLAME_PX - 1 : X1, Y1 = Y1 > FLAME_PX - 1 ? FLAME_PX - 1 : Y1;
    if (flames[j].half) {
        int a = flames[j].half;
        X0 = flames[j].lx > 2 * a ? flames[j].lx - 2 * a : 0, X1 = flames[j].lx + 2 * a < FLAME_PX ? flames[j].lx + 2 * a : FLAME_PX - 1;
        Y0 = flames[j].ly > 3 * a ? flames[j].ly - 3 * a : 0, Y1 = Y1 > flames[j].ly + a - 3 ? flames[j].ly + a - 3 : Y1;
    }
    int w = X1 - X0 + 1, h = Y1 - Y0 + 1;
    if (w < 1 || h < 1 || w > FILL_W - 8 || h > FILL_W - 8)
        return 0;
    static uint8_t may[FILL_W * FILL_W];
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        if (!L || L->bpp != 4 || (flames[j].half && l == flames[j].layer))   /* (such a one is known by the light it throws on the ground: that stays) */
            continue;
        int all = 0, other_ = 0;
        float c[3];
        int own = 0, twice = 0;   /* the same flame drawn on both layers? */
        for (int y = Y0; y <= Y1 && l != flames[j].layer; y++)
            for (int x = X0; x <= X1; x++)
                if (flame_px[!l][y * FLAME_PX + x] || (map_pixel(s, layer_of(s, !l), x, y, c) && flameish(c, hue))) {
                    own++;
                    twice += map_pixel(s, L, x, y, c) && flameish(c, hue) && fmaxf(c[1], c[2]) > 0.55f;
                }
        twice = 2 * twice > own;
        for (int y = Y0; y <= Y1; y++)
            for (int x = X0; x <= X1; x++) {
                uint16_t *was = &flame_seen[l][y * FLAME_PX + x];
                int now = raw_pixel(s, L, x, y, c), moved = *was && *was != now, hot = now != 0x8000 && flameish(c, hue);
                int rim = now != 0x8000 && rimish(c, hue);
                if (y > flames[j].y1 + 7 && !moved)
                    hot = rim = 0;
                if (y > flames[j].y1 + 1 && hue == 1 && !small && !moved && !(c[1] < 0.36f * c[0]))
                    hot = rim = 0;   /* (the bowl it burns in stays; the edge of the embers doesn't) */
                int in = x >= flames[j].x0 - 1 && x <= flames[j].x1 + 1 && y >= flames[j].y0 - 1 && y <= flames[j].y1 + 1;
                int out = x < flames[j].x0 - 3 || x > flames[j].x1 + 3 || y < flames[j].y0 - 5 || y > flames[j].y1 + 3;
                all += out, other_ += out && moved;
                /* 3 a flame's, 2 if joined, 1 if next to it */
                if (l != flames[j].layer && !moved && !twice && !(hue == 1 && c[1] < 0.36f * c[0]))
                    hot = 0;   /* (the wall behind a fire, lit by it, stays) */
                rim = rim && (moved || twice || l == flames[j].layer);
                may[(y - Y0) * w + x - X0] = hot ? (moved || (in && (twice || l == flames[j].layer)) ? 3 : 2) : moved ? 3 : rim ? ( hue != 1 || (c[1] < 0.45f * c[0] && c[2] < 0.45f * c[0]) ? 1 : 0) : 0;   /* (what moves here is the flame, whatever its color) */
                if (flames[j].f.kind == CT_LAMP_PIT) {   /* the hole in the coals, all of it; they stay */
                    int dx = x - (flames[j].x0 + 11), dy = y - (flames[j].y0 + 9);
                    may[(y - Y0) * w + x - X0] = l == flames[j].layer && dx * dx + dy * dy <= 110 ? 3 : 0;
                }
                if (flames[j].half && abs(x - flames[j].lx) > flames[j].half && y > flames[j].ly - flames[j].half)
                    may[(y - Y0) * w + x - X0] = 0;   /* (beside it what burns, above it what flies off) */
                *was = (uint16_t)now;
            }
        if (flames[j].f.kind == CT_LAMP_PIT ? 10 * other_ > 9 * all : other_ > all / 3) {   /* the whole place got lighter or darker: that is no flame */
            flames[j].stale = 1;
            continue;
        }
        for (int pass = 0; pass < 24; pass++) {
            int more = 0;
            for (int k = 0; k < w * h; k++) {
                int q = pass & 1 ? w * h - 1 - k : k, x = X0 + q % w, y = Y0 + q / w;
                uint8_t *m = &flame_px[l][y * FLAME_PX + x];
                if (*m || !may[q] || (may[q] == 1 && pass > 2))
                    continue;
                int by = may[q] == 3;
                for (int k2 = 0; k2 < 9 && !by; k2++) {
                    int x2 = x + k2 % 3 - 1, y2 = y + k2 / 3 - 1;
                    by = x2 >= 0 && y2 >= 0 && x2 < FLAME_PX && y2 < FLAME_PX && (flame_px[l][y2 * FLAME_PX + x2] || flame_px[!l][y2 * FLAME_PX + x2]);
                }
                if (by)
                    *m = 1, more++;
            }
            new_ += more;
            if (!more && pass > 2)
                break;
        }
    }
    if (!new_ && !flames[j].stale)
        return 0;
    flames[j].stale = 0;
    X0 = X0 > 2 ? X0 - 2 : 0, Y0 = Y0 > 2 ? Y0 - 2 : 0;
    X1 = X1 < FLAME_PX - 3 ? X1 + 2 : FLAME_PX - 1, Y1 = Y1 < FLAME_PX - 3 ? Y1 + 2 : FLAME_PX - 1;
    for (int l = 0; l < 2; l++)
        if (layer_of(s, l) && layer_of(s, l)->bpp == 4)
            fill_flame(s, flames[j].f.kind == CT_LAMP_PIT, flames[j].half ? 0.12f : 0.72f, l, X0, Y0, X1, Y1);
    return 1;
}

/* What glows about lamp k, piece by piece. */
static int look_at_lamp(const ct_scene *s, const s3d_mesh *map, int k)
{
    enum { W = 2 * FLAME_BOX + 1 };
    const ct_scene_lamp *l = &s->lamp[k];
    const ct_scene_layer *L = layer_of(s, l->layer);
    static uint8_t is[W][W];
    float glow[3], c[3];
    if (!L || L->bpp != 4 || !s->vram || !s->cgram || s3d_glow_at(s, l->layer, l->x, l->y, glow) < 0.8f)
        return 0;
    int hue = flame_hue(glow), found = 0;
    for (int y = 0; y < W; y++)
        for (int x = 0; x < W; x++) {
            is[y][x] = 0;
            if (l->half && (abs(x - FLAME_BOX) > l->half || y < FLAME_BOX - 2 * l->half || y > FLAME_BOX + l->half - 3))
                continue;
            if (!map_pixel(s, L, l->x + x - FLAME_BOX, l->y + y - FLAME_BOX, c) || !flameish(c, hue))
                continue;
            float hi = fmaxf(c[0], fmaxf(c[1], c[2]));
            is[y][x] = hi > 0.9f && (hue != 1 || c[1] > 0.45f) ? 2 : 1;
        }
    if (l->kind == CT_LAMP_PIT) {   /* as big as such a one is */
        if (n_flames == MAX_FLAMES)
            return 0;
        s3d_flame *f = &flames[n_flames].f;
        memset(f, 0, sizeof *f);
        f->kind = l->kind;
        flames[n_flames].w = 20, flames[n_flames].h = 25;
        f->px = l->x, f->py = l->y;
        f->seed = (float)(n_flames * 7 % 31) * 0.37f;
        memcpy(f->col, glow, sizeof f->col);
        f->there = (uint8_t)s3d_find_point(map, f->px, f->py, f->at);
        flames[n_flames].x0 = (int16_t)(l->x - 11), flames[n_flames].x1 = (int16_t)(l->x + 11);
        flames[n_flames].y0 = (int16_t)(l->y - 11), flames[n_flames].y1 = (int16_t)(l->y + 6);
        flames[n_flames].hue = 1;
        memcpy(flames[n_flames].at, f->at, sizeof f->at);
        flames[n_flames].lx = l->x, flames[n_flames].ly = l->y;
        flames[n_flames].half = l->half, flames[n_flames].lamp = (uint8_t)k, flames[n_flames++].layer = l->layer;
        flame_looks[k] = FLAME_LOOKS - 1;
        return 1;
    }
    int near = l->kind == CT_LAMP_CANDLES ? 14 : l->kind == CT_LAMP_GLOW ? 9 : 11;
    for (int Y = 0; Y < W; Y++)
        for (int X = 0; X < W; X++) {
            if (is[Y][X] != 2 || abs(X - FLAME_BOX) > near || abs(Y - FLAME_BOX) > near)
                continue;
            static int16_t st[W * W][2];
            int n = 1, px = 0, x0 = X, x1 = X, y0 = Y, y1 = Y;
            float sum[3] = {0};
            st[0][0] = (int16_t)X, st[0][1] = (int16_t)Y;
            is[Y][X] = 0;
            while (n) {
                int x = st[--n][0], y = st[n][1];
                px++;
                x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
                map_pixel(s, L, l->x + x - FLAME_BOX, l->y + y - FLAME_BOX, c);
                for (int i = 0; i < 3; i++)
                    sum[i] += c[i];
                for (int dy = -1; dy < 2; dy++)
                    for (int dx = -1; dx < 2; dx++) {
                        int u = x + dx, v = y + dy;
                        /* (a candle's flame, not the gold under it) */
                        if (u < 0 || v < 0 || u >= W || v >= W || !is[v][u] || (l->kind == CT_LAMP_CANDLES && v > Y + 6))
                            continue;
                        is[v][u] = 0;
                        st[n][0] = (int16_t)u, st[n++][1] = (int16_t)v;
                    }
            }
            if (px < 4 || (l->kind == CT_LAMP_CANDLES && x1 - x0 > 7))
                continue;
            if (l->kind == CT_LAMP_FIRE && y1 - y0 < 6 && x1 - x0 > 8)   /* the bowl it burns in, all aglow */
                continue;
            x0 += l->x - FLAME_BOX, x1 += l->x - FLAME_BOX, y0 += l->y - FLAME_BOX, y1 += l->y - FLAME_BOX;
            int j = 0;   /* the one it was the last time */
            while (j < n_flames && (flames[j].layer != l->layer || x0 > flames[j].x1 + 1 || x1 < flames[j].x0 - 1 ||
                                    y0 > flames[j].y1 + 1 || y1 < flames[j].y0 - 1))
                j++;
            if (j == MAX_FLAMES)
                break;
            if (j == n_flames) {
                n_flames++;
                memset(&flames[j], 0, sizeof flames[j]);
                flames[j].x0 = (int16_t)x0, flames[j].x1 = (int16_t)x1, flames[j].y0 = (int16_t)y0, flames[j].y1 = (int16_t)y1;
                flames[j].lx = l->x, flames[j].ly = l->y;
                flames[j].half = l->half, flames[j].lamp = (uint8_t)k, flames[j].layer = l->layer;
                flames[j].f.kind = l->kind;
                flames[j].f.seed = (float)(j * 7 % 31) * 0.37f;
            }
            flames[j].x0 = (int16_t)(x0 < flames[j].x0 ? x0 : flames[j].x0);
            flames[j].x1 = (int16_t)(x1 > flames[j].x1 ? x1 : flames[j].x1);
            flames[j].y0 = (int16_t)(y0 < flames[j].y0 ? y0 : flames[j].y0);
            flames[j].y1 = (int16_t)(y1 > flames[j].y1 ? y1 : flames[j].y1);
            s3d_flame *f = &flames[j].f;
            float most = fmaxf(sum[0], fmaxf(sum[1], sum[2]));
            for (int i = 0; i < 3; i++)
                f->col[i] = sum[i] / most;
            flames[j].w = (float)(flames[j].x1 - flames[j].x0 + 1);
            flames[j].h = (float)(flames[j].y1 - flames[j].y0 + 1);
            if (l->half)
                flames[j].w = 1.5f * (float)l->half, flames[j].h = 1.75f * (float)l->half;
            float cx = 0.5f * (float)(flames[j].x0 + flames[j].x1 + 1);
            float row = l->kind == CT_LAMP_GLOW ? 0.5f * (float)(flames[j].y0 + flames[j].y1 + 1) : (float)flames[j].y1 + 0.5f;
            float at[3];
            int there = s3d_find_point(map, cx, row, at);
            f->px = cx, f->py = row;
            if (s->vista) {
                s3d_vista_point(s, cx, row, at);
                there = 1;
            }
            if (there) {
                memcpy(flames[j].at, at, sizeof at);
                if (!f->there)
                    memcpy(f->at, at, sizeof at);
                f->there = 1;
            }
            flames[j].hue = (uint8_t)hue;
            if (l->kind != CT_LAMP_GLOW)
                changed_px |= mark_flame(s, j);
            found = 1;
        }
    return found;
}

int s3d_flames_step(const ct_scene *s, const s3d_mesh *map, int fresh)
{
    int changed = 0;
    /* Built again (the game changes a map's tiles to move some fires): they
       burn on, and are looked at once more. */
    static uint32_t on_map;
    if (fresh && s->map_id == on_map)
        for (int k = 0; k < CT_SCENE_MAX_LAMPS; k++)
            flame_looks[k] = flame_looks[k] > 1 ? FLAME_LOOKS - 1 : flame_looks[k];
    if (fresh && (s->map_id != on_map || !flames_tick)) {
        on_map = s->map_id;
        n_flames = flames_tick = grounded = 0;
        memset(flame_looks, 0, sizeof flame_looks);
        memset(flame_map, 0, sizeof flame_map);
        memset(flame_seen, 0, sizeof flame_seen);
        memset(flame_px, 0, sizeof flame_px);
        n_patches = 0;
        changed = 1;
    }
    int t = flames_tick++;
    for (int k = 0; k < s->n_lamps && k < CT_SCENE_MAX_LAMPS; k++)
        if (s->lamp[k].kind && flame_looks[k] < FLAME_LOOKS && t % 6 == (flame_looks[k] ? k % 6 : 0) && look_at_lamp(s, map, k)) {
            flame_looks[k]++;
            changed = 1;
        }
    for (int j = 0; j < n_flames; j++)   /* all of it, whatever it does: often at first */
        if (flames[j].f.kind != CT_LAMP_GLOW && (flames[j].looks < 60 ? t % 3 == j % 3 : t % 30 == j % 30)) {
            flames[j].looks += flames[j].looks < 60;
            changed_px |= mark_flame(s, j);
        }
    changed |= changed_px;
    changed_px = 0;
    for (int j = 0; j < n_flames; j++)   /* burning now? */
        if (t % 4 == j % 4 || !flames[j].f.seen) {
            float c[3];
            float on = (s3d_glow_at(s, flames[j].layer, flames[j].lx, flames[j].ly, c) - 0.5f) / 0.35f;
            flames[j].want = on < 0 ? 0 : on > 1 ? 1 : on;
            if (!flames[j].f.seen)
                flames[j].f.on = flames[j].want;
            flames[j].f.seen = 1;
        }
    for (int j = 0; j < n_flames; j++) {   /* (it grows to its size, and burns down: no steps) */
        flames[j].f.on += (flames[j].want - flames[j].f.on) * 0.06f;
        for (int i = 0; i < 3; i++)
            flames[j].f.at[i] += (flames[j].at[i] - flames[j].f.at[i]) * 0.05f;
        flames[j].f.w += (flames[j].w - flames[j].f.w) * (flames[j].f.w > 0 ? 0.05f : 1);
        flames[j].f.h += (flames[j].h - flames[j].f.h) * (flames[j].f.h > 0 ? 0.05f : 1);
    }
    if (n_flames > grounded) {   /* the highest floor under each new one */
        for (int j = grounded; j < n_flames; j++)
            flames[j].f.ground = -1e9f;
        for (int q = 0; q + 6 <= map->ni; q += 6) {
            float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
            for (int i = 0; i < 4; i++) {
                const s3d_vertex *p = &map->v[q / 6 * 4 + i];
                const float c[3] = {p->x, p->y, p->z};
                for (int a = 0; a < 3; a++)
                    lo[a] = fminf(lo[a], c[a]), hi[a] = fmaxf(hi[a], c[a]);
            }
            if (hi[1] - lo[1] > 4 || hi[2] - lo[2] < 2)
                continue;
            for (int j = grounded; j < n_flames; j++) {
                s3d_flame *f = &flames[j].f;
                float z = f->at[2] + 6;
                if (f->at[0] >= lo[0] && f->at[0] <= hi[0] && z >= lo[2] && z <= hi[2] && hi[1] < f->at[1] + 1 && hi[1] > f->ground)
                    f->ground = hi[1];
            }
        }
        for (; grounded < n_flames; grounded++)
            if (flames[grounded].f.ground < -1e8f)
                flames[grounded].f.ground = flames[grounded].f.at[1] - 40;
    }
    return changed;
}
const s3d_flame *s3d_flame_at(int k) { return k >= 0 && k < n_flames ? &flames[k].f : NULL; }
const uint32_t *s3d_flame_map(void) { return flame_map; }
