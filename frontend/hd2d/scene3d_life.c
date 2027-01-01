/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_life.h. Which kinds a place has is the module's to say
 * (ct_scene.life). Most have a home: a tile that suits them, picked by its
 * number, so that the same spider is there whenever one comes back. What
 * flies over comes at times of its own. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "scene3d_life.h"

/* ---- pictures: 16 x 16 cells, 8 a row ---- */
enum { C_GULL_WING, C_GULL, C_DARK_WING, C_DARK, C_BAT_WING, C_BAT, C_MOTH_WING, C_MOTH,
       C_MOUSE, C_MOUSE2, C_BIRD, C_BIRD_PECK, C_SPIDER, C_SPIDER2, C_WEB, C_THREAD,
       C_FISH, C_FISH2, C_LEAPER, C_PTERO_WING, C_PTERO, C_CRAWL, C_CRAWL2, C_COUNT };
static const struct { const char *row[16]; } art[C_COUNT] = {
    [C_GULL_WING] = {{"wwwlll..", "wwwwwllk", "llwwwlk.", "..lll..."}},
    [C_GULL] = {{".o.", "www", "www", "lwl", "lwl", ".l.", "lll"}},
    [C_DARK_WING] = {{"bbbbb...", "bBBbbbbk", "bbBbbbk.", ".bbbb..."}},
    [C_DARK] = {{".o.", "bBb", "bBb", "bBb", ".b.", "bbb"}},
    [C_BAT_WING] = {{"ddkk....", "dddddkk.", "pdddddkk", "ppdppd.k", "kp.kp...", "k..k...."}},
    [C_BAT] = {{"k.k", "ddd", "ydy", "ddd", "kdk", ".k."}},
    [C_MOTH_WING] = {{".331", "3113", "3113", "332.", ".33."}},
    [C_MOTH] = {{"k", "k", "d", "k"}},
    [C_MOUSE] = {{".......kk..", "..kkkkgggk.", ".kgggggkggk", "kgggggggggt", "kkglgglggk.", "k.tk..tk..."}},
    [C_MOUSE2] = {{".......kk..", "..kkkkgggk.", "kkgggggkggk", "k.ggggggggt", "..glgglggk.", "..k.tk.t..."}},
    [C_BIRD] = {{"...kkk.", "..kBBko", "kkBBBk.", "kBbBtk.", ".kktk..", "..o.o.."}},
    [C_BIRD_PECK] = {{".......", "k..kk..", "kkBBBk.", ".kbBBBk", "..kttko", "..o.oo."}},
    [C_SPIDER] = {{"k.k..k.k", ".k.kk.k.", "..krrk..", "kkkkkkkk", "..kkkk..", ".k.kk.k.", "k..k.k.k"}},
    [C_SPIDER2] = {{".k.kk.k.", "k..kk..k", ".kkrrkk.", "..kkkk..", "kkkkkkkk", ".k.kk.k.", ".k....k."}},
    [C_WEB] = {{"cccccccccccccccc", "cc..c....c....c.", "c.c.c....c...c..", "c..cc...cc..c...", "ccccc.cc.c.c....", "c...cc...ccc....",
                "c...ccc..cc.....", "c..c.c.cc.......", "c.cc..cc.c......", "cc.cccc...c.....", "c...cc..........", "c..c..c.........",
                "c.c....c........", "cc..............", "c...............", "c..............."}},
    [C_THREAD] = {{"c"}},
    [C_FISH] = {{"...kkkk...", "k.kkkkkkk.", "kkkkkkkkkk", "k.kkkkkkk.", "...kkkk..."}},
    [C_FISH2] = {{"k..kkkk...", "kkkkkkkkk.", ".kkkkkkkkk", "..kkkkkkk.", "...kkkk..."}},
    [C_LEAPER] = {{"......kk......", "...kkkggkkk...", "k.kggggggggkk.", "kkgggggggggkgk", "k.klllllllllk.", "...kkkkllkkk..", ".......kk....."}},
    [C_PTERO_WING] = {{"ttttttttbbk.", "tBBBBBBttttk", "tBBBBBbbk...", ".tBBbk......", "..bk........"}},
    [C_PTERO] = {{"..t..", "..t..", ".tBt.", "btBtb", ".tBt.", ".tBt.", "..b..", "..b.."}},
    [C_CRAWL] = {{"k.k.k...", ".kbbkkk.", "kbBbbkk.", ".kbbkkk.", "k.k.k..."}},
    [C_CRAWL2] = {{".k.k.k..", ".kbbkkk.", "kbBbbkk.", ".kbbkkk.", ".k.k.k.."}},
};
static int art_w[C_COUNT], art_h[C_COUNT];
static uint8_t atlas[64][128][4];

const uint8_t *s3d_life_atlas(int *w, int *h)
{
    static const struct { char c; uint8_t rgb[3]; } inks[] = {
        {'k', {26, 22, 30}},    {'d', {58, 48, 62}},    {'p', {96, 70, 92}},   {'g', {112, 106, 108}}, {'l', {184, 188, 198}},
        {'w', {236, 236, 238}}, {'b', {84, 58, 42}},    {'B', {138, 98, 64}},  {'t', {202, 166, 124}}, {'o', {226, 142, 52}},
        {'r', {176, 48, 40}},   {'y', {232, 190, 80}},  {'c', {206, 210, 220}}, {'1', {250, 250, 250}}, {'2', {190, 190, 190}},
        {'3', {112, 104, 110}},
    };
    *w = 128;
    *h = 64;
    for (int k = 0; k < C_COUNT && !art_w[C_COUNT - 1]; k++)
        for (int y = 0; y < 16 && art[k].row[y]; y++) {
            art_h[k] = y + 1;
            for (int x = 0; art[k].row[y][x]; x++) {
                art_w[k] = x + 1 > art_w[k] ? x + 1 : art_w[k];
                for (size_t j = 0; j < sizeof inks / sizeof *inks; j++)
                    if (inks[j].c == art[k].row[y][x]) {
                        memcpy(atlas[16 * (k / 8) + y][16 * (k % 8) + x], inks[j].rgb, 3);
                        atlas[16 * (k / 8) + y][16 * (k % 8) + x][3] = 255;
                    }
            }
        }
    return &atlas[0][0][0];
}

/* ---- what there is ---- */
enum { H_BUTTERFLY, H_BIRD, H_MOUSE, H_SPIDER, H_FIREFLY, H_DRIP, H_FISH, H_CRAWLER, H_KINDS };
#define MAX_HOMES 400
typedef struct {
    uint8_t kind, state;
    int16_t x, y, to;     /* map px; a mouse's other end */
    float at[3];          /* a web's corner */
    float seed, t, amt;   /* amt: how much of it shows */
    float away[2];
} home;
static home homes[MAX_HOMES];
static int n_homes;

typedef struct { float x, y, z, hx, hz, speed, t, seed; uint8_t on, kind, n; } flock;
enum { F_GULLS, F_DARK, F_BATS, F_PTERO };
static flock flocks[3];
static struct { float x, z, t, hx; uint8_t on; } leap;
static float wait_flock, wait_bats, wait_leap;

static uint32_t life_map = ~0u, life_mode, rnd_ = 0x2545F491u;
static float dry = 1, clock_, look[3], reach_, calm;   /* calm 0: a fight */
static const ct_scene *now;
static float (*seen_)(float, float);

static float rnd(void)
{
    rnd_ ^= rnd_ << 13;
    rnd_ ^= rnd_ >> 17;
    rnd_ ^= rnd_ << 5;
    return (float)(rnd_ >> 8) / 16777216.0f;
}
static uint32_t number(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    return h ^ h >> 15;
}
static float lump(float t, float seed)   /* wanders, -1 to 1 */
{
    return 0.5f * sinf(t + 6.28f * seed) + 0.3f * sinf(2.3f * t + 17 * seed) + 0.2f * sinf(4.1f * t + 41 * seed);
}
static float ease(float v) { v = v < 0 ? 0 : v > 1 ? 1 : v; return v * v * (3 - 2 * v); }

static int floor_cell(const ct_scene *s, int x, int y)
{
    if (x < 1 || y < 1 || x >= s->map_w - 1 || y >= s->map_h - 1)
        return 0;
    const ct_scene_cell *c = &s->cells[y * CT_SCENE_MAX_CELLS + x];
    return c->cls == CT_CELL_FLOOR && !(c->flags & (CT_CELL_OVERHEAD | CT_CELL_EVENT));
}
static int blocked(const ct_scene *s, int x, int y)
{
    int c = y < 0 ? CT_CELL_SOLID : s->cells[y * CT_SCENE_MAX_CELLS + x].cls;
    return c == CT_CELL_SOLID || c == CT_CELL_WALLISH;
}
static int grassy(const ct_scene *s, int x, int y)
{
    int n = 0;
    for (int k = 0; k < 9; k++) {
        int c = s3d_color_at(s, 16 * x + 3 + 5 * (k % 3), 16 * y + 3 + 5 * (k / 3));
        int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
        n += c >= 0 && g >= r - 1 && g > b + 3;
    }
    return n >= 6;
}

static home *settle(int kind, int x, int y, float apart)
{
    static const int most[H_KINDS] = {40, 24, 14, 16, 130, 30, 30, 20};
    int n = 0;
    for (int k = 0; k < n_homes; k++)
        if (homes[k].kind == kind) {
            float dx = (float)(homes[k].x - x), dy = (float)(homes[k].y - y);
            n++;
            if (dx * dx + dy * dy < apart * apart)
                return NULL;
        }
    if (n_homes == MAX_HOMES || n >= most[kind])
        return NULL;
    home *h = &homes[n_homes++];
    memset(h, 0, sizeof *h);
    h->kind = (uint8_t)kind;
    h->x = (int16_t)x;
    h->y = (int16_t)y;
    h->seed = (float)(number((uint32_t)x, (uint32_t)y, 77) >> 8) / 16777216.0f;
    h->t = 20 * h->seed;
    return h;
}

static void find_homes(const ct_scene *s)
{
    uint32_t has = s->life;
    n_homes = 0;
    if (s->mode != CT_SCENE_FIELD || !has || s->vista)
        return;
    for (int i = 0; i < s->map_w * s->map_h; i++) {   /* not row by row: they'd crowd at the top */
        int j = (int)((uint32_t)i * 2654435761u % (uint32_t)(s->map_w * s->map_h));
        int x = j % s->map_w, y = j / s->map_w, px = 16 * x + 8, py = 16 * y + 8;
        uint32_t h = number(s->map_id, (uint32_t)x, (uint32_t)y);
        if (has & CT_LIFE_FISH && s->water && h % 5 == 0) {
            int wet = 1;
            for (int k = 0; k < 9 && wet; k++)
                wet = s3d_is_water(px + 14 * (k % 3 - 1), py + 14 * (k / 3 - 1));
            if (wet)
                settle(H_FISH, px, py, 60);
        }
        if (!floor_cell(s, x, y) || s3d_is_water(px, py) || s3d_is_water(px - 14, py + 14) || s3d_is_water(px + 14, py + 14))
            continue;
        int wall = blocked(s, x, y - 1);
        if (has & (CT_LIFE_BUTTERFLIES | CT_LIFE_FIREFLIES | CT_LIFE_BIRDS) && !wall) {
            int green = grassy(s, x, y);
            if (has & CT_LIFE_BUTTERFLIES && green && h % 7 == 0)
                settle(H_BUTTERFLY, px, py, 75);
            if (has & CT_LIFE_FIREFLIES && green && h % 3 == 0)
                settle(H_FIREFLY, px, py, 30);
            int room = floor_cell(s, x - 1, y) && floor_cell(s, x + 1, y) && floor_cell(s, x, y + 1);
            if (has & CT_LIFE_BIRDS && room && h % 11 == 0) {
                home *b = settle(H_BIRD, px, py, 170);
                for (int k = 1 + (int)(h >> 9 & 1); b && k > 0; k--)   /* they come in twos and threes */
                    settle(H_BIRD, px + (k & 1 ? 13 : -11), py + (k & 1 ? 6 : 8), 5);
            }
        }
        if (has & CT_LIFE_DRIPS && h % 9 == 0)
            settle(H_DRIP, px, py, 90);
        if (has & (CT_LIFE_MICE | CT_LIFE_CRAWLERS) && wall) {
            int e = x;
            while (e + 1 < s->map_w && e < x + 8 && floor_cell(s, e + 1, y) && blocked(s, e + 1, y - 1))
                e++;
            if (e >= x + 3) {
                home *m = settle(has & CT_LIFE_MICE && (!(has & CT_LIFE_CRAWLERS) || h & 64) ? H_MOUSE : H_CRAWLER, px - 4, py - 5, 150);
                if (m)
                    m->to = (int16_t)(16 * e + 12);
            }
        }
    }
    float c[3];
    int side;
    if (has & CT_LIFE_SPIDERS)
        for (int k = 0; (side = s3d_wall_corner(s, k, c)) != 0; k++) {
            int x = (int)c[0], y = (int)(c[2] - c[1]);
            if (number(s->map_id, (uint32_t)x, (uint32_t)y) % 3 == 0)
                continue;
            home *w = settle(H_SPIDER, x, y, 120);
            if (w) {
                memcpy(w->at, c, sizeof c);
                w->to = (int16_t)side;
            }
        }
}

/* The nearest of those who walk about, from map px (x, y). */
static float nearest(const ct_scene *s, float x, float y, float *dx, float *dy)
{
    float best = 1e9f;
    for (int k = 0; k < s->n_objects; k++) {
        float u = x - (float)s->object[k].x, v = y - (float)s->object[k].y, d = u * u + v * v;
        if (s->object[k].fx || (!s->object[k].n_pieces && !s->object[k].n_parts) || d >= best)
            continue;
        best = d;
        *dx = u;
        *dy = v;
    }
    return sqrtf(best);
}

static void start(flock *f, int kind, int n, float high, float speed)
{
    float a = 0.5f * (rnd() - 0.5f) + (rnd() < 0.5f ? 0 : 3.14159f), off = (rnd() - 0.5f) * 0.9f * reach_;
    *f = (flock){.on = 1, .kind = (uint8_t)kind, .n = (uint8_t)n, .speed = speed, .hx = cosf(a), .hz = 0.6f * sinf(a) + 0.12f * (rnd() - 0.5f), .seed = rnd()};
    f->x = look[0] - f->hx * (reach_ + 70) - f->hz * off;
    f->z = look[2] - f->hz * (reach_ + 70) + off * 0.6f;
    f->y = high;
}

void s3d_life_step(const ct_scene *s, const float at[3], float reach, float rain, float (*seen)(float, float))
{
    dry = 1 - rain;
    const float dt = 1.0f / 60;
    now = s;
    seen_ = seen;
    memcpy(look, at, sizeof look);
    reach_ = reach;
    clock_ += dt;
    if (s->map_id != life_map || s->mode != life_mode) {
        life_map = s->map_id;
        life_mode = s->mode;
        memset(flocks, 0, sizeof flocks);
        leap.on = 0;
        wait_flock = 4 + 8 * rnd();
        wait_bats = 3 + 6 * rnd();
        wait_leap = 3 + 5 * rnd();
        calm = s->battle ? 0.0f : 1.0f;
        find_homes(s);
    }
    calm += ((s->battle ? 0.0f : 1.0f) - calm) * 0.05f;
    int world = s->mode == CT_SCENE_WORLD;
    uint32_t has = s->life;
    if (has & (CT_LIFE_FLOCKS | CT_LIFE_PTEROS) && !flocks[0].on && (wait_flock -= dt) < 0) {
        int big = has & CT_LIFE_PTEROS;
        start(&flocks[0], big ? F_PTERO : rnd() < 0.5f ? F_GULLS : F_DARK, big ? 1 + (int)(2.4f * rnd()) : 4 + (int)(4.9f * rnd()),
              world ? 62.0f : 88.0f + at[1], (world ? 0.75f : 1.5f) * (big ? 0.8f : 1.0f));
        wait_flock = (world ? 9.0f : 30.0f) + (world ? 14.0f : 40.0f) * rnd();
    }
    if (has & CT_LIFE_BATS && !flocks[1].on && (wait_bats -= dt) < 0) {
        start(&flocks[1], F_BATS, 1 + (int)(2.6f * rnd() * rnd()), 44 + at[1] + 14 * rnd(), 1.25f);
        wait_bats = 9 + 20 * rnd();
    }
    for (int k = 0; k < 3; k++) {
        flock *f = &flocks[k];
        if (!f->on)
            continue;
        f->t += dt;
        f->x += f->hx * f->speed;
        f->z += f->hz * f->speed;
        float dx = f->x - look[0], dz = f->z - look[2];
        if (dx * f->hx + dz * f->hz > reach_ + 120 || dx * dx + dz * dz > 4 * (reach_ + 120) * (reach_ + 120))
            f->on = 0;
    }
    if (world && has & CT_LIFE_LEAPERS) {
        if (leap.on) {
            leap.t += dt;
            leap.on = leap.t < 2.1f;
        } else if ((wait_leap -= dt) < 0) {   /* only out at sea */
            float x = look[0] + (rnd() - 0.5f) * 1.7f * reach_, z = look[2] + (rnd() - 0.6f) * 0.9f * reach_;
            int sea = 1, W = s->map_w, H = s->map_h, cx = (int)floorf(x / 8), cz = (int)floorf(z / 8);
            for (int k = 0; k < 49 && sea; k++)
                sea = s3d_world_class(((cx + 2 * (k % 7 - 3)) % W + W) % W, ((cz + 2 * (k / 7 - 3)) % H + H) % H) == S3D_W_WATER;
            wait_leap = 0.1f;
            if (sea) {
                leap.x = x, leap.z = z, leap.t = 0, leap.on = 1, leap.hx = rnd() < 0.5f ? 1 : -1;
                wait_leap = 5 + 9 * rnd();
            }
        }
    }
    for (int k = 0; k < n_homes; k++) {
        home *h = &homes[k];
        h->t += dt;
        if (fabsf((float)h->x - look[0]) > reach_ + 90 || fabsf((float)h->y + look[1] - look[2]) > reach_ + 90)
            continue;
        float dx = 1, dy = 0, d = nearest(s, (float)h->x, (float)h->y, &dx, &dy);
        if (h->kind == H_BIRD) {   /* 0 about, 1 off, 2 gone, 3 back */
            if (h->state == 0 && (d < 38 || s->battle)) {
                h->state = 1;
                h->t = 0;
                h->away[0] = dx / (d + 1) + 0.5f * (h->seed - 0.5f);
                h->away[1] = -fabsf(dy / (d + 1)) - 0.25f;
            } else if (h->state == 1 && h->t > 2.6f) {
                h->state = 2;
                h->t = 0;
            } else if (h->state == 2 && h->t > 14 + 20 * h->seed && d > 110 && !s->battle) {
                h->state = 3;
                h->t = 0;
            } else if (h->state == 3 && h->t > 2.2f) {
                h->state = 0;
                h->t = 10 * h->seed;
            }
        } else if (h->kind == H_MOUSE || h->kind == H_CRAWLER) {   /* 0 hidden, 1 on its way */
            float mx = (float)h->x + ((float)h->to - (float)h->x) * h->away[0];
            d = nearest(s, mx, (float)h->y, &dx, &dy);
            if (h->state == 0) {
                if (h->t > 6 + 14 * h->seed && d > 26 && !s->battle) {
                    h->state = 1;
                    h->t = 0;
                    h->away[1] = h->away[0] > 0.5f ? -1.0f : 1.0f;
                }
            } else {
                int stop = d > 46 && sinf(2.1f * clock_ + 20 * h->seed) + 0.6f * sinf(3.7f * clock_) > 0.45f;
                float v = (h->kind == H_MOUSE ? 46.0f : 30.0f) * (d < 46 ? 1.9f : 1.0f);
                if (!stop)
                    h->away[0] += h->away[1] * v * dt / (float)(h->to - h->x);
                h->amt = stop ? 0.0f : 1.0f;
                if (h->away[0] <= 0 || h->away[0] >= 1) {
                    h->away[0] = h->away[0] <= 0 ? 0.0f : 1.0f;
                    h->state = 0;
                    h->t = -4 * rnd();
                }
            }
        }
    }
}

/* ---- drawing ---- */
#define MAX_Q 2600
static s3d_drop quads[6 * MAX_Q];
static int nq;
enum { Q_DROP = 0, Q_RING = 2, Q_SPARK = 4, Q_HALO = 5, Q_BEAST = 10, Q_SHADE = 11 };
static const float white[3] = {1, 1, 1};

static void quad(int kind, const float p[3], const float a[3], const float c[3], float amt, float size, float seed, const float *col)
{
    static const signed char at[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    if (nq == MAX_Q || amt < 0.01f)
        return;
    for (int k = 0; k < 6; k++) {
        float u = at[k][0], v = at[k][1];
        quads[6 * nq + k] = (s3d_drop){p[0] + u * a[0] + v * c[0], p[1] + u * a[1] + v * c[1], p[2] + u * a[2] + v * c[2],
                                       u, v, amt, size, seed, (float)kind, col[0], col[1], col[2]};
    }
    nq++;
}
static void picture(int cell, const float p[3], const float a[3], const float c[3], float amt, const float *col)
{
    quad(Q_BEAST, p, a, c, amt, (float)(art_w[cell] + 32 * art_h[cell]), (float)cell, col);
}
/* Upright, towards the south; its feet at p. */
static void stand(const s3d_view *v, int cell, const float p[3], int flip, float amt, const float *col)
{
    float w = 0.5f * (float)art_w[cell], h = 0.5f * (float)art_h[cell], a[3], c[3], q[3];
    for (int i = 0; i < 3; i++) {
        a[i] = (flip ? -w : w) * v->right[i];
        c[i] = h * v->up[i];
        q[i] = p[i] + c[i];
    }
    picture(cell, q, a, c, amt, col);
}
/* On the wing: a body, and two wings that beat (beat: how far up, radians). */
static void fly(int wing, int body, const float p[3], const float go[3], float beat, float size, float amt, const float *col, float bank)
{
    float l = sqrtf(go[0] * go[0] + go[1] * go[1] + go[2] * go[2]) + 1e-5f, f[3] = {go[0] / l, go[1] / l, go[2] / l};
    float flat = sqrtf(f[0] * f[0] + f[2] * f[2]) + 1e-5f, side[3] = {-f[2] / flat, bank, f[0] / flat};
    float up[3] = {side[1] * f[2] - side[2] * f[1], side[2] * f[0] - side[0] * f[2], side[0] * f[1] - side[1] * f[0]};
    if (up[1] < 0)
        for (int i = 0; i < 3; i++)
            up[i] = -up[i];
    for (int s = -1; s <= 1; s += 2) {
        float a[3], c[3], q[3], w = 0.5f * size * (float)art_w[wing], h = 0.5f * size * (float)art_h[wing];
        for (int i = 0; i < 3; i++) {
            a[i] = w * ((float)s * side[i] * cosf(beat) + up[i] * sinf(beat));
            c[i] = h * f[i];
            q[i] = p[i] + a[i] + (float)s * side[i] * 0.4f * size;
        }
        picture(wing, q, a, c, amt, col);
    }
    float a[3], c[3], q[3];
    for (int i = 0; i < 3; i++) {
        a[i] = 0.5f * size * (float)art_w[body] * side[i];
        c[i] = 0.5f * size * (float)art_h[body] * f[i];
        q[i] = p[i] + 0.3f * up[i];
    }
    picture(body, q, a, c, amt, col);
}
/* Its shade on whatever lies below it (the shader finds where), r wide. */
static void shade(const s3d_view *v, const float light[3], const float p[3], const float go[3], float r, float ground, float amt)
{
    float d = (p[1] - ground) / light[1], q[3], a[3], c[3], R = r + 46;
    for (int i = 0; i < 3; i++) {
        q[i] = p[i] - light[i] * d;
        a[i] = R * v->right[i];
        c[i] = R * v->up[i];
    }
    quad(Q_SHADE, q, a, c, amt, r, atan2f(go[2], go[0]), p);
}
/* Where map px (x, y) is, h over the ground. */
static void place(const ct_scene *s, float x, float y, float h, float p[3])
{
    float g = s3d_floor_at(s, x, y);
    p[0] = x;
    p[1] = g + h;
    p[2] = y + g;
}
static float near_of(const home *h)
{
    return seen_ ? seen_((float)h->x, (float)h->y) : 1.0f;
}

static void draw_home(const ct_scene *s, const s3d_view *v, const home *h)
{
    float p[3], t = h->t, show = near_of(h) * (h->kind == H_SPIDER || h->kind == H_DRIP || h->kind == H_FISH ? 1 : calm);
    show *= h->kind == H_BUTTERFLY || h->kind == H_BIRD || h->kind == H_FIREFLY ? dry : 1;   /* (they shelter) */
    if (show < 0.02f)
        return;
    switch (h->kind) {
    case H_BUTTERFLY: {
        static const float cols[5][3] = {{1, 0.95f, 0.55f}, {1, 1, 1}, {0.55f, 0.75f, 1}, {1, 0.66f, 0.34f}, {0.98f, 0.72f, 0.86f}};
        float x = (float)h->x + 24 * lump(0.42f * t, h->seed), y = (float)h->y + 15 * lump(0.37f * t, h->seed + 0.3f);
        float go[3] = {24 * (lump(0.42f * t + 0.05f, h->seed) - lump(0.42f * t, h->seed)), 0.02f,
                       15 * (lump(0.37f * t + 0.05f, h->seed + 0.3f) - lump(0.37f * t, h->seed + 0.3f))};
        float rest = ease(3 * sinf(0.21f * t + 30 * h->seed) - 1.9f);   /* now and then it sits */
        float beat = rest > 0.5f ? 0.9f + 0.35f * sinf(1.6f * t) : 0.25f + 1.0f * sinf(21 * t + 9 * h->seed);
        place(s, x, y, 1.5f + (1 - rest) * (11 + 5 * lump(1.7f * t, h->seed) + 1.2f * sinf(21 * t)), p);
        fly(C_MOTH_WING, C_MOTH, p, go, beat, 0.8f, show, cols[(int)(h->seed * 4.99f)], 0);
        float g[3] = {p[0], s3d_floor_at(s, x, y) + 0.3f, p[2]};
        quad(Q_SHADE + 1, g, (const float[3]){2.4f, 0, 0}, (const float[3]){0, 0, -1.6f}, 0.28f * show, 1, 0, white);
        break;
    }
    case H_BIRD: {
        if (h->state == 2)
            break;
        float x = (float)h->x, y = (float)h->y;
        if (h->state == 0) {   /* it hops and pecks */
            float hop = floorf(t * 0.7f + h->seed * 5), in_ = t * 0.7f + h->seed * 5 - hop, step = ease(in_ * 5);
            uint32_t a = number((uint32_t)hop, (uint32_t)h->x, (uint32_t)h->y), b = number((uint32_t)hop + 1, (uint32_t)h->x, (uint32_t)h->y);
            float ax = (float)(a & 15) - 7.5f, bx = (float)(b & 15) - 7.5f, ay = (float)(a >> 4 & 7) - 3.5f, by = (float)(b >> 4 & 7) - 3.5f;
            place(s, x + ax + (bx - ax) * step, y + ay + (by - ay) * step, 2.2f * sinf(3.14159f * (in_ < 0.2f ? 5 * in_ : 0)), p);
            int peck = in_ > 0.3f && (a & 256 ? sinf(18 * t) > 0.1f : 0);
            stand(v, peck ? C_BIRD_PECK : C_BIRD, p, bx < ax, show, white);
            float g[3] = {p[0], s3d_floor_at(s, x, y) + 0.3f, p[2] - 0.5f};
            quad(Q_SHADE + 1, g, (const float[3]){3.4f, 0, 0}, (const float[3]){0, 0, -1.7f}, 0.35f * show, 1, 0, white);
        } else {
            float u = h->state == 1 ? t : 2.2f - t, e = u * u * 0.5f + 0.35f * u;
            place(s, x, y, 2 + 42 * e, p);
            p[0] += 52 * h->away[0] * e;
            p[2] += 52 * h->away[1] * e;
            float d = h->state == 1 ? 1.0f : -1.0f, go[3] = {d * h->away[0], 0.35f, d * h->away[1]};
            float out = h->state == 1 ? 1 - ease((t - 1.7f) / 0.8f) : ease(t / 0.6f);
            fly(C_DARK_WING, C_DARK, p, go, 0.15f + 0.85f * sinf(34 * t + 7 * h->seed), 0.62f, show * out, white, 0);
        }
        break;
    }
    case H_MOUSE:
    case H_CRAWLER: {
        if (!h->state)
            break;
        float e = h->away[0], len = (float)(h->to - h->x), edge = (e < 0.5f ? e : 1 - e) * len / 9;
        place(s, (float)h->x + len * e, (float)h->y, 0, p);
        int step = h->amt > 0 && (int)(clock_ * 15) & 1;
        if (h->kind == H_MOUSE)
            stand(v, step ? C_MOUSE2 : C_MOUSE, p, h->away[1] < 0, show * ease(edge), white);
        else {
            p[1] += 0.4f;
            float w = 0.32f * (float)art_w[C_CRAWL], d = 0.32f * (float)art_h[C_CRAWL];
            picture(step ? C_CRAWL2 : C_CRAWL, p, (const float[3]){h->away[1] < 0 ? -w : w, 0, 0}, (const float[3]){0, 0, -d}, show * ease(edge), white);
        }
        if (h->kind == H_MOUSE) {
            p[1] += 0.3f;
            p[2] -= 0.5f;
            quad(Q_SHADE + 1, p, (const float[3]){5.5f, 0, 0}, (const float[3]){0, 0, -2}, 0.38f * show * ease(edge), 1, 0, white);
        }
        break;
    }
    case H_SPIDER: {   /* its web in the corner; it goes up and down on a thread */
        float side = (float)h->to, a[3] = {side * 6.5f, 0, 0}, c[3] = {0, 6.5f, 0};
        float q[3] = {h->at[0] + side * 6.5f, h->at[1] - 6.5f, h->at[2] + 0.7f};
        picture(C_WEB, q, a, c, 0.30f * show, white);
        float down = 7 + 7 * ease(1.6f * lump(0.23f * t, h->seed) + 0.5f) + 0.6f * sinf(1.9f * t);
        float x = h->at[0] + side * (9 + 1.1f * sinf(0.9f * t)), top = h->at[1] - 4;
        float th[3] = {x, top - 0.5f * down, h->at[2] + 1.4f};
        picture(C_THREAD, th, (const float[3]){0.22f, 0, 0}, (const float[3]){0, 0.5f * down, 0}, 0.45f * show, white);
        float moves = fabsf(lump(0.23f * t + 0.02f, h->seed) - lump(0.23f * t, h->seed)) > 0.008f;
        float sp[3] = {x, top - down, h->at[2] + 1.6f};
        picture(moves > 0 && (int)(t * 7) & 1 ? C_SPIDER2 : C_SPIDER, sp, (const float[3]){2.4f, 0, 0}, (const float[3]){0, 2.1f, 0}, show, white);
        break;
    }
    case H_FIREFLY: {
        const float col[3] = {0.78f, 1, 0.36f};
        float pulse = ease(1.7f * sinf((0.9f + 0.5f * h->seed) * t + 40 * h->seed) - 0.3f);
        place(s, (float)h->x + 20 * lump(0.23f * t, h->seed), (float)h->y + 13 * lump(0.19f * t, h->seed + 0.4f), 9 + 7 * lump(0.31f * t, h->seed + 0.7f), p);
        float a[3], c[3], A[3], B[3];
        for (int i = 0; i < 3; i++)
            a[i] = 1.5f * v->right[i], c[i] = 1.5f * v->up[i], A[i] = 7 * v->right[i], B[i] = 7 * v->up[i];
        quad(Q_HALO, p, A, B, 0.20f * pulse * show, 7, h->seed, col);
        quad(Q_SPARK, p, a, c, 0.85f * pulse * show, 1.5f, h->seed, col);
        break;
    }
    case H_DRIP: {
        float every = 3.5f + 4 * h->seed, u = fmodf(t, every), fall = 0.62f;
        place(s, (float)h->x, (float)h->y, 0, p);
        if (u < fall) {
            p[1] += 92 * (1 - (u / fall) * (u / fall));
            quad(Q_DROP, p, (const float[3]){0.45f, 0, 0}, (const float[3]){0, 2.2f, 0}, 0.6f * show * ease(4 * u), 0.5f, h->seed, white);
        } else if (u < fall + 0.8f) {
            float w = (u - fall) / 0.8f, r = 1.5f + 6 * w;
            p[1] += 0.5f;
            quad(Q_RING, p, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -r}, 0.5f * (1 - w) * show, r, h->seed, white);
            for (int k = 0; k < 3; k++) {
                float a = 2.1f * (float)k + 6 * h->seed, q[3] = {p[0] + 7 * w * cosf(a), p[1] + 17 * w * (0.55f - w), p[2] + 5 * w * sinf(a)};
                if (q[1] > p[1])
                    quad(Q_DROP, q, (const float[3]){0.4f, 0, 0}, (const float[3]){0, 0.5f, 0}, 0.6f * show, 0.4f, h->seed, white);
            }
        }
        break;
    }
    case H_FISH: {   /* a shape under the water, that turns */
        float w = 0.28f * t + 6.28f * h->seed, x = (float)h->x + 11 * lump(w, h->seed), y = (float)h->y + 8 * lump(0.8f * w, h->seed + 0.5f);
        float gx = 11 * (lump(w + 0.04f, h->seed) - lump(w, h->seed)), gy = 8 * (lump(0.8f * w + 0.032f, h->seed + 0.5f) - lump(0.8f * w, h->seed + 0.5f));
        float l = sqrtf(gx * gx + gy * gy) + 1e-4f;
        if (!s3d_is_water((int)x, (int)y))
            break;
        place(s, x, y, 0.4f, p);
        gx /= l, gy /= l;
        picture((int)(t * 3) & 1 ? C_FISH2 : C_FISH, p, (const float[3]){4 * gx, 0, 4 * gy}, (const float[3]){1.9f * gy, 0, -1.9f * gx}, 0.34f * show,
                (const float[3]){0.5f, 0.8f, 0.9f});
        float ring = fmodf(t + 9 * h->seed, 11);
        if (ring < 1.4f) {
            float r = 2 + 6 * ring;
            quad(Q_RING, p, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -r}, 0.35f * (1 - ring / 1.4f) * show, r, h->seed, white);
        }
        break;
    }
    }
}

const s3d_drop *s3d_life_draw(const s3d_view *v, const float light[3], int *n)
{
    const ct_scene *s = now;
    nq = 0;
    *n = 0;
    if (!s)
        return quads;
    int world = s->mode == CT_SCENE_WORLD;
    for (int k = 0; k < n_homes && !world; k++)
        if (fabsf((float)homes[k].x - look[0]) < reach_ + 60 && fabsf((float)homes[k].y + look[1] - look[2]) < reach_ + 60)
            draw_home(s, v, &homes[k]);
    for (int k = 0; k < 3; k++) {
        const flock *f = &flocks[k];
        for (int j = 0; f->on && j < f->n; j++) {
            float own = fmodf(f->seed * 13 + 0.37f * (float)j, 1), t = f->t + 9 * own;
            float back = 11 * (float)((j + 1) / 2), out = (j & 1 ? 9.0f : -9.0f) * (float)((j + 1) / 2);
            float big = f->kind == F_PTERO ? 2.4f : 1.0f, p[3], go[3] = {f->hx, 0, f->hz}, beat, size, bank = 0;
            int wing = C_DARK_WING, body = C_DARK;
            p[0] = f->x - f->hx * back * big - f->hz * out * big + 2.5f * lump(0.9f * t, own);
            p[2] = f->z - f->hz * back * big + f->hx * out * big + 2.5f * lump(0.8f * t, own + 0.5f);
            p[1] = f->y + 2.5f * lump(0.7f * t, own + 0.2f);
            size = world ? 0.55f : 1.0f;
            if (f->kind == F_BATS) {   /* never straight */
                p[0] += 26 * lump(1.3f * t, own);
                p[2] += 24 * lump(1.7f * t, own + 0.4f);
                p[1] += 12 * lump(2.1f * t, own + 0.1f);
                go[0] += 1.3f * (lump(1.3f * t + 0.1f, own) - lump(1.3f * t, own)) * 2;
                go[2] += 1.7f * (lump(1.7f * t + 0.1f, own + 0.4f) - lump(1.7f * t, own + 0.4f)) * 2;
                wing = C_BAT_WING, body = C_BAT;
                beat = 0.1f + 0.95f * sinf(26 * t);
                size = world ? 0.5f : 0.9f;
            } else {   /* some beats, then they glide */
                float on = ease(1.5f + 2.5f * sinf(0.8f * t + 5 * own));
                float fast = f->kind == F_PTERO ? 5.0f : f->kind == F_GULLS ? 8.0f : 12.0f;
                beat = 0.16f + on * 0.62f * sinf(fast * t);
                bank = 0.12f * lump(0.5f * f->t, f->seed);
                if (f->kind == F_GULLS)
                    wing = C_GULL_WING, body = C_GULL;
                else if (f->kind == F_PTERO)
                    wing = C_PTERO_WING, body = C_PTERO, size *= 1.35f;
            }
            float ground = world ? s3d_world_height(p[0], p[2]) : look[1];
            shade(v, light, p, go, size * (float)art_w[wing] * (0.35f + 0.65f * cosf(beat)), ground, world ? 0.70f : 0.36f);
            fly(wing, body, p, go, beat, size, 1, white, bank);
        }
    }
    if (world && leap.on) {   /* out of the water, over, and in again */
        float y = s3d_world_height(leap.x, leap.z), u = leap.t / 1.1f;
        for (int k = 0; k < 2; k++) {
            float w = leap.t - (k ? 1.05f : 0.0f), r = 2 + 9 * w, p[3] = {leap.x + leap.hx * (k ? 13.0f : -13.0f), y + 0.6f, leap.z};
            if (w < 0 || w > 1)
                continue;
            quad(Q_RING, p, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -r}, 0.75f * (1 - w), r, 0.3f + (float)k, white);
            for (int j = 0; j < 7 && w < 0.5f; j++) {
                float a = 0.9f * (float)j, q[3] = {p[0] + 9 * w * cosf(a), p[1] + 34 * w * (0.5f - w), p[2] + 7 * w * sinf(a)};
                quad(Q_DROP, q, (const float[3]){0.5f, 0, 0}, (const float[3]){0, 0.7f, 0}, 0.8f, 0.6f, 0, white);
            }
        }
        if (u < 1) {
            float a = 1.15f * cosf(3.14159f * u), p[3] = {leap.x + leap.hx * (26 * u - 13), y + 9 * sinf(3.14159f * u) - 1.5f, leap.z};
            float w = 0.36f * (float)art_w[C_LEAPER], h = 0.36f * (float)art_h[C_LEAPER];
            picture(C_LEAPER, p, (const float[3]){leap.hx * w * cosf(a), w * sinf(a), 0}, (const float[3]){-leap.hx * h * sinf(a), h * cosf(a), 0},
                    ease(8 * u) * ease(8 * (1 - u)), white);
        }
    }
    *n = 6 * nq;
    return quads;
}
