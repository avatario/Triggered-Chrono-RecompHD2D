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
    uint8_t lamp, layer;
    int16_t lx, ly;          /* its lamp */
    float want, w, h, at[3];
} flames[MAX_FLAMES];
static int n_flames, flames_tick, grounded;
static uint8_t flame_looks[CT_SCENE_MAX_LAMPS];
static uint32_t flame_map[CT_SCENE_STRIDE * CT_SCENE_STRIDE];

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

static void mark_flame(const ct_scene *s, const ct_scene_layer *L, int k, int hue)
{
    const ct_scene_layer *other = layer_of(s, !flames[k].layer);
    float sum[3] = {0}, n = 0, c[3], clear = 0, all = 0;
    for (int y = flames[k].y0 - 6; y <= flames[k].y1 + 6; y++)
        for (int x = flames[k].x0 - 8; x <= flames[k].x1 + 8; x++) {
            int has = map_pixel(s, L, x, y, c);
            all++;
            if (!has && other && other->bpp == 4 && map_pixel(s, other, x, y, c)) {
                clear++;
                has = 1;
            }
            if (has && !flameish(c, hue)) {
                for (int i = 0; i < 3; i++)
                    sum[i] += c[i];
                n++;
            }
        }
    uint32_t col = clear > 0.3f * all ? 1u << 30 : 0;   /* it stands before the other layer: that shows */
    for (int i = 0; i < 3; i++)
        col |= (uint32_t)(n > 0 ? 235.0f * sum[i] / n : 20.0f) << (8 * i);
    int own = 0, too = 0;   /* drawn on both layers? */
    for (int y = flames[k].y0; y <= flames[k].y1; y++)
        for (int x = flames[k].x0; x <= flames[k].x1; x++) {
            own += map_pixel(s, L, x, y, c) && flameish(c, hue);
            too += other && other->bpp == 4 && map_pixel(s, other, x, y, c) && flameish(c, hue) && fmaxf(c[1], c[2]) > 0.6f;
        }
    col = (col & ~1u) | (own > 0 && too > own / 3 ? 1u : 0);
    col |= (uint32_t)(flames[k].layer & 1) << 31;
    int end = flames[k].y1 + 2;
    for (int y = (flames[k].y0 - 7) >> 3; y <= (end - 1) >> 3; y++)
        for (int x = (flames[k].x0 - 3) >> 3; x <= (flames[k].x1 + 3) >> 3; x++)
            if (x >= 0 && y >= 0 && x < CT_SCENE_STRIDE && y < CT_SCENE_STRIDE) {
                uint32_t *m = &flame_map[y * CT_SCENE_STRIDE + x];
                int rows = end - 8 * y < 8 ? end - 8 * y : 8, had = (int)(*m >> 24 & 15);
                *m = col | (uint32_t)(rows > had ? rows : had) << 24 | (uint32_t)hue << 28;
            }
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
        flames[n_flames].x0 = flames[n_flames].x1 = flames[n_flames].y0 = flames[n_flames].y1 = -99;
        memcpy(flames[n_flames].at, f->at, sizeof f->at);
        flames[n_flames].lx = l->x, flames[n_flames].ly = l->y;
        flames[n_flames].lamp = (uint8_t)k, flames[n_flames++].layer = l->layer;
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
                flames[j].lamp = (uint8_t)k, flames[j].layer = l->layer;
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
            if (l->kind != CT_LAMP_GLOW)
                mark_flame(s, L, j, hue);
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
        changed = 1;
    }
    int t = flames_tick++;
    for (int k = 0; k < s->n_lamps && k < CT_SCENE_MAX_LAMPS; k++)
        if (s->lamp[k].kind && flame_looks[k] < FLAME_LOOKS && t % 6 == (flame_looks[k] ? k % 6 : 0) && look_at_lamp(s, map, k)) {
            flame_looks[k]++;
            changed = 1;
        }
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
            for (int i = 0; i < 6; i++) {
                const s3d_vertex *p = &map->v[map->idx[q + i]];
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
