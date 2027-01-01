/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_pits.h. Which cells of a map hold slime is the module's to say
 * (CT_CELL_BUBBLES); lava is told by its color, as scene3d.frag does. */
#include <math.h>
#include <string.h>
#include "scene3d_pits.h"

#define MAX_SPOTS 3000
#define MAX_BUBBLES 48
#define MAX_BITS 700
#define MAX_Q (MAX_BITS * 2 + MAX_BUBBLES * 2 + 2 * S3D_MAX_VENTS)
typedef struct { int16_t x, y; uint8_t lava; } spot;
typedef struct { float x, y, z, r, t, life, seed, col[3]; uint8_t on, lava; } bubble;
enum { B_SPLASH, B_RING, B_EMBER, B_SMOKE };
typedef struct { float x, y, z, vx, vy, vz, size, t, life, floor, seed, col[3]; uint8_t on, kind, lava; } bit;
static spot spots[MAX_SPOTS];
static int n_spots, next_bit;
static bubble bubbles[MAX_BUBBLES];
static bit bits[MAX_BITS];
static struct { float wait, t, last; } vents[S3D_MAX_VENTS];
/* A burst's light: it goes up with what flies, and dies as that comes down. */
#define MAX_FLARES 4
static struct { float x, y, z, t, life, big; } flares[MAX_FLARES];
/* Where the game itself has fire break out (ct_scene.erupt_*). */
static float fire_at[3], fire_w, fire_on, view_r[3] = {1, 0, 0}, view_u[3] = {0, 0.7f, -0.7f};
static uint32_t pit_map = ~0u, pit_gen, rnd_ = 0x7A3D19C5u;
static int pit_mode, again;
static float wait_pop, clock_, look[3], reach_;
static const ct_scene *now;

static float rnd(void)
{
    rnd_ ^= rnd_ << 13;
    rnd_ ^= rnd_ >> 17;
    rnd_ ^= rnd_ << 5;
    return (float)(rnd_ >> 8) / 16777216.0f;
}
static int color(const ct_scene *s, int x, int y, float c[3])
{
    int v = s3d_color_at(s, x, y);
    if (v < 0)
        return 0;
    for (int k = 0; k < 3; k++)
        c[k] = (float)(v >> 5 * k & 31) / 31.0f;
    return 1;
}
static int molten(const ct_scene *s, int x, int y)
{
    float c[3];
    return s->lava && color(s, x, y, c) && c[0] > 0.5f && c[1] < 0.5f * c[0] && c[2] < 0.1f;
}
static int slime(const ct_scene *s, int x, int y)
{
    return x >= 0 && y >= 0 && x < 16 * s->map_w && y < 16 * s->map_h &&
           s->cells[(y >> 4) * CT_SCENE_MAX_CELLS + (x >> 4)].flags & CT_CELL_BUBBLES;
}

static void find_spots(const ct_scene *s)
{
    n_spots = 0;
    for (int y = 4; y < 16 * s->map_h; y += 8)
        for (int x = 4; x < 16 * s->map_w && n_spots < MAX_SPOTS; x += 8) {
            int best = 5;   /* where most about it is molten, if it is at all */
            spot l = {.lava = 1};
            for (int k = 0; s->lava && k < 16; k++) {
                int px = x - 3 + 2 * (k & 3), py = y - 3 + 2 * (k >> 2), n = 0;
                for (int j = 0; j < 9 && (j == 0 || n); j++)
                    n += molten(s, px + (j + 1) % 3 - 1, py + (j / 3 + 1) % 3 - 1);
                if (n > best)
                    best = n, l.x = (int16_t)px, l.y = (int16_t)py;
            }
            if (best > 5)
                spots[n_spots++] = l;
            else if ((slime(s, x - 7, y - 7) && slime(s, x + 7, y - 7) && slime(s, x - 7, y + 7) && slime(s, x + 7, y + 7)))
                spots[n_spots++] = (spot){(int16_t)x, (int16_t)y, 0};
        }
}

static bit *more(int kind, float x, float y, float z, const float col[3])
{
    bit *b = &bits[next_bit++ % MAX_BITS];
    *b = (bit){.on = 1, .kind = (uint8_t)kind, .x = x, .y = y, .z = z, .floor = y, .seed = rnd(), .col = {col[0], col[1], col[2]}};
    return b;
}

/* A bubble's end: a ring, and specks of it thrown up. */
static void pop(const bubble *b)
{
    float small = now->mode == CT_SCENE_WORLD ? 0.28f : 1.0f;
    bit *q = more(B_RING, b->x, b->y + 0.4f, b->z, b->col);
    q->size = b->r, q->life = 0.55f, q->lava = b->lava;
    if (b->lava) {
        int old = 0;
        for (int k = 1; k < MAX_FLARES; k++)
            if (flares[k].life - flares[k].t < flares[old].life - flares[old].t)
                old = k;
        flares[old].x = b->x, flares[old].y = b->y, flares[old].z = b->z;
        flares[old].t = 0, flares[old].life = 0.85f, flares[old].big = b->r / 5.0f;
    }
    int n = 4 + (int)(5 * rnd() + b->r * 0.5f);
    for (int k = 0; k < n; k++) {
        float way = 6.2832f * rnd(), out = small * (8 + 22 * rnd()) * (0.5f + 0.12f * b->r);
        q = more(B_SPLASH, b->x + 0.5f * b->r * cosf(way), b->y + 0.6f * b->r, b->z + 0.4f * b->r * sinf(way), b->col);
        q->vx = out * cosf(way), q->vz = 0.8f * out * sinf(way), q->vy = (small < 1 ? 0.36f : 1.0f) * (34 + 46 * rnd()) * (0.6f + 0.08f * b->r);
        q->size = small * (0.5f + 0.5f * (1 - small)) + 0.16f * b->r * rnd(), q->life = 3, q->floor = b->y, q->lava = b->lava;
    }
}

static const float ember_col[3] = {1, 0.50f, 0.12f}, smoke_col[3] = {0.27f, 0.23f, 0.23f};

static void volcanoes(float dt)
{
    float at[3], size;
    for (int k = 0; k < S3D_MAX_VENTS && s3d_world_vent(k, look, at, &size); k++) {
        vents[k].wait -= dt;
        vents[k].t += dt;
        if (vents[k].wait < 0) {   /* it goes off */
            vents[k].last = 2.5f + 3 * rnd();
            vents[k].t = 0;
            vents[k].wait = vents[k].last + 5 + 11 * rnd();
        }
        if (fabsf(at[0] - look[0]) > reach_ + 40 || fabsf(at[2] - look[2]) > reach_ + 40)
            continue;
        float u = vents[k].last > 0 ? vents[k].t / vents[k].last : 1, force = u < 1 ? sinf(3.1416f * sqrtf(u)) : 0;
        float beat = 0.55f + 0.45f * sinf(9 * vents[k].t) * sinf(3.7f * vents[k].t);   /* in bursts */
        float r = 1.5f + 1.2f * sqrtf(size);
        r = r > 9 ? 9 : r;
        for (float want = 0.06f + 1.5f * force * beat; want > 0; want -= 1)
            if (rnd() < want) {
                float way = 6.2832f * rnd(), out = (4 + 22 * rnd() * rnd()) * (0.5f + 0.8f * force);
                bit *b = more(B_EMBER, at[0] + 0.5f * r * cosf(way) * rnd(), at[1] - 1, at[2] + 0.4f * r * sinf(way) * rnd(), ember_col);
                b->vx = out * cosf(way) + 3, b->vz = out * sinf(way), b->vy = 18 + 14 * rnd() + force * (22 + 42 * rnd());
                b->size = 0.6f + 0.7f * rnd() * (0.6f + 0.6f * force), b->life = 1.2f + 1.5f * rnd(), b->floor = -99;
                if (rnd() < 0.10f * force) {   /* and a gob of it */
                    b->kind = B_SPLASH, b->lava = 1, b->size = 0.9f + 0.7f * rnd(), b->life = 3, b->floor = at[1] - 30, b->vy *= 1.8f;
                    b->col[1] = 0.42f;
                }
            }
        if (rnd() < 0.05f + 0.22f * force) {
            bit *b = more(B_SMOKE, at[0] + (rnd() - 0.5f) * r, at[1] + 3, at[2] + (rnd() - 0.5f) * 0.6f * r, smoke_col);
            b->vx = 4 + 4 * rnd(), b->vy = 9 + 7 * rnd() + 8 * force, b->vz = 1 - 2 * rnd();
            b->size = 3.5f + 0.5f * r + 3 * rnd(), b->life = 3.6f + 2.4f * rnd();
        }
    }
}

static void thrown_at(const ct_scene *s, int k, float p[3])
{
    for (int i = 0; i < 3; i++)
        p[i] = fire_at[i] + view_r[i] * (float)s->thrown[k].x + view_u[i] * (float)s->thrown[k].up;
}
static void breakout(const ct_scene *s, float dt)
{
    int is = s->mode == CT_SCENE_WORLD && s->erupt_w > 0;
    if (is) {
        float mw = 8.0f * (float)s->map_w, mh = 8.0f * (float)s->map_h, x = s->erupt_x, z = s->erupt_y;
        x += mw * roundf((look[0] - x) / mw), z += mh * roundf((look[2] - z) / mh);
        fire_at[0] = x, fire_at[1] = s3d_world_height(x, z) + 1, fire_at[2] = z;
        fire_w = s->erupt_w;
    }
    fire_on += ((is ? 1.0f : 0.0f) - fire_on) * (is ? 0.035f : 0.12f);
    if (!is)
        return;
    float beat = 0.62f + 0.38f * sinf(5.3f * clock_) * sinf(2.1f * clock_ + 1), r = 0.42f * fire_w;
    for (float want = 2.4f * fire_on * beat; want > 0; want -= 1)
        if (rnd() < want) {
            float from = 2 * rnd() - 1, out = 4 + 26 * rnd() * rnd(), way = 6.2832f * rnd();
            bit *b = more(B_EMBER, fire_at[0] + from * r, fire_at[1] + 2, fire_at[2] + 3 - 6 * rnd(), ember_col);
            b->vx = out * cosf(way) + 14 * from + 3, b->vz = 0.7f * out * sinf(way), b->vy = 20 + 46 * rnd() * beat;
            b->size = 0.8f + 0.9f * rnd() * rnd(), b->life = 1.1f + 1.7f * rnd(), b->floor = -99, b->lava = 1;
            if (rnd() < 0.09f) {   /* and a gob of it */
                b->kind = B_SPLASH, b->lava = 1, b->size = 0.9f + 0.8f * rnd(), b->life = 3, b->floor = fire_at[1], b->vy = 1.5f * b->vy + 12;
                b->col[1] = 0.42f;
            }
        }
    if (rnd() < 0.20f * fire_on) {
        bit *b = more(B_SMOKE, fire_at[0] + 1.6f * (rnd() - 0.5f) * r, fire_at[1] + 16 + 10 * rnd(), fire_at[2] - 4, smoke_col);
        b->vx = 4 + 5 * rnd(), b->vy = 13 + 9 * rnd(), b->vz = 1 - 2 * rnd();
        b->size = 6 + 5 * rnd(), b->life = 3.2f + 2.2f * rnd(), b->lava = 1;
    }
    for (int k = 0; k < s->n_thrown; k++)   /* each leaves a trail */
        if (rnd() < (s->thrown[k].size > 4 ? 0.22f : 0.10f)) {
            float p[3];
            thrown_at(s, k, p);
            bit *b = more(B_EMBER, p[0] + 3 * (rnd() - 0.5f), p[1], p[2] + 3 * (rnd() - 0.5f), ember_col);
            b->vx = 6 * (rnd() - 0.5f), b->vy = 4 * rnd(), b->lava = 1, b->size = 0.5f + 0.4f * rnd(), b->life = 0.6f + 0.7f * rnd(), b->floor = -99;
        }
}
float s3d_pits_fire(float at[3])
{
    at[0] = fire_at[0], at[1] = fire_at[1] + 12, at[2] = fire_at[2] + 6;
    return fire_on < 0.01f ? 0 : fire_on * (0.84f + 0.07f * sinf(11.3f * clock_) + 0.05f * sinf(23 * clock_ + 1.7f) + 0.06f * sinf(4.1f * clock_));
}

void s3d_pits_step(const ct_scene *s, const s3d_mesh *map, const float at[3], float reach, float (*seen)(float, float))
{
    const float dt = 1.0f / 60;
    now = s;
    memcpy(look, at, sizeof look);
    reach_ = reach;
    clock_ += dt;
    int world = s->mode == CT_SCENE_WORLD;
    if (s->map_id != pit_map || (int)s->mode != pit_mode) {
        memset(bubbles, 0, sizeof bubbles);
        memset(bits, 0, sizeof bits);
        memset(flares, 0, sizeof flares);
        fire_on = 0;
        for (int k = 0; k < S3D_MAX_VENTS; k++)
            vents[k].wait = 1 + 9 * rnd(), vents[k].last = 0, vents[k].t = 0;
        pit_gen = s->map_generation + 1;
    }
    if (!world && pit_gen != s->map_generation)
        find_spots(s), again = s->lava ? 90 : 0;
    else if (!world && again && --again == 0) {   /* (lava is told by its color, which a fade hides) */
        int was = n_spots;
        find_spots(s);
        again = n_spots && n_spots == was ? 0 : 90;
    }
    pit_map = s->map_id;
    pit_mode = (int)s->mode;
    pit_gen = s->map_generation;
    if (world)
        volcanoes(dt);
    breakout(s, dt);
    for (int k = 0; k < MAX_FLARES; k++)
        flares[k].t += dt;
    /* One here, one there, some seconds apart, now and then two together. */
    int due = 0;
    if ((world || n_spots) && (wait_pop -= dt) < 0) {
        due = rnd() < 0.2f ? 2 : 1;
        wait_pop = (now->lava ? 2.0f : 0.5f) - (world ? 1.2f : now->lava ? 4.5f : 2.4f) * logf(rnd() + 0.02f);
    }
    for (int k = 0; k < MAX_BUBBLES; k++) {
        bubble *b = &bubbles[k];
        if (b->on) {
            b->t += dt;
            if (b->t > b->life) {
                pop(b);
                b->on = 0;
            }
            continue;
        }
        if (!due)
            continue;
        if (world) {   /* (seen from far up: tiny) */
            due--;
            for (int tries = 0; tries < 40; tries++) {
                float x = look[0] + 1.6f * (rnd() - 0.5f) * reach_, z = look[2] + 1.2f * (rnd() - 0.5f) * reach_;
                if (!s3d_world_lava(x, z))
                    continue;
                *b = (bubble){.on = 1, .lava = 1, .x = x, .y = s3d_world_height(x, z) + 0.2f, .z = z, .r = 0.55f + 0.65f * rnd() * rnd(),
                              .life = 0.7f + 0.9f * rnd(), .seed = rnd(), .col = {1, 0.60f, 0.16f}};
                break;
            }
            continue;
        }
        const spot *p = NULL;
        for (int tries = 0; tries < 60 && !p; tries++) {   /* somewhere one can see */
            p = &spots[(int)(rnd() * (float)n_spots) % n_spots];
            if (fabsf((float)p->x - look[0]) > 0.8f * reach_ || fabsf((float)p->y - (look[2] - look[1])) > 0.6f * reach_ ||
                (seen && seen(p->x, p->y) < 0.9f))
                p = NULL;
        }
        due--;
        if (!p)
            continue;
        float x = (float)p->x + 6 * (rnd() - 0.5f), y = (float)p->y + 6 * (rnd() - 0.5f), c[3], best[3] = {0}, top = -1;
        for (int i = 0; i < 49; i++)   /* the brightest of its colors: the art's light on it */
            if (color(s, p->x - 6 + 2 * (i % 7), p->y - 6 + 2 * (i / 7), c) && c[0] + c[1] + c[2] > top)
                top = c[0] + c[1] + c[2], memcpy(best, c, sizeof best);
        if (top <= 0)
            continue;
        float on[3];   /* (as high as it is drawn) */
        if (!s3d_find_point(map, x, y, on))
            continue;
        float g = on[1];
        if (p->lava && rnd() < 0.25f) {   /* or a spark off it */
            bit *q = more(B_EMBER, x, g + 1, y + g, ember_col);
            q->vx = 8 * (rnd() - 0.3f), q->vy = 16 + 26 * rnd(), q->vz = 6 * (rnd() - 0.5f);
            q->size = 0.7f + 0.6f * rnd(), q->life = 1.4f + 1.6f * rnd(), q->floor = -999;
            continue;
        }
        *b = (bubble){.on = 1, .lava = p->lava, .x = x, .y = g, .z = y + g, .r = 1.8f + 3.6f * rnd() * rnd() + (p->lava ? 1.0f : 0.4f),
                      .life = 0.9f + 1.3f * rnd(), .seed = rnd(), .col = {best[0], best[1], best[2]}};
    }
    for (int k = 0; k < MAX_BITS; k++) {
        bit *b = &bits[k];
        if (!b->on)
            continue;
        b->t += dt;
        if (b->t > b->life) {
            b->on = 0;
            continue;
        }
        b->x += b->vx * dt, b->y += b->vy * dt, b->z += b->vz * dt;
        if (b->kind == B_SPLASH) {
            b->vy -= (world ? 90 : 190) * dt;
            if (b->vy < 0 && b->y < b->floor + 0.3f) {   /* it lands: a small ring, if in the pool */
                b->on = 0;
                int mx = (int)b->x, my = (int)(b->z - b->floor);
                if (b->lava ? molten(s, mx, my) : slime(s, mx, my)) {
                    bit *q = more(B_RING, b->x, b->floor + 0.4f, b->z, b->col);
                    q->size = 1.1f * b->size, q->life = 0.35f, q->lava = b->lava;
                }
            }
        } else if (b->kind == B_EMBER)
            b->vy -= (world ? 34.0f : 15.0f) * dt, b->vx *= 1 - 0.4f * dt, b->vz *= 1 - 0.4f * dt;
        else if (b->kind == B_SMOKE)
            b->vy *= 1 - 0.35f * dt;
    }
}

int s3d_pits_light(int k, float at[3], float col[3], float *amt, float *reach)
{
    if (k >= MAX_FLARES)
        return 0;
    float t = flares[k].t, u = flares[k].life > 0 ? t / flares[k].life : 1, big = flares[k].big;
    at[0] = flares[k].x, at[1] = flares[k].y + 6 + 46 * t - 52 * t * t, at[2] = flares[k].z + 2;
    col[0] = 1, col[1] = 0.46f, col[2] = 0.13f;
    *amt = u < 1 ? (t < 0.06f ? t / 0.06f : (1 - u) * (1 - 0.4f * u)) * (0.55f + 0.45f * big) : 0;
    *reach = 62 + 46 * big;
    return 1;
}

/* ---- drawing ---- */
static s3d_drop quads[6 * MAX_Q];
static int nq;
enum { Q_SPARK = 4, Q_HALO = 5, Q_BUBBLE = 20, Q_SPLASH = 21, Q_RING = 22, Q_SMOKE = 23, Q_LAVA = 10 /* more: it has its own light */ };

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
static void facing(const s3d_view *v, int kind, const float p[3], float w, float h, float amt, float seed, const float *col)
{
    float a[3], c[3];
    for (int i = 0; i < 3; i++)
        a[i] = w * v->right[i], c[i] = h * v->up[i];
    quad(kind, p, a, c, amt, w, seed, col);
}

const s3d_drop *s3d_pits_draw(const s3d_view *v, int *n)
{
    static const float lava_glow[3] = {1, 0.40f, 0.10f};
    nq = 0;
    memcpy(view_r, v->right, sizeof view_r), memcpy(view_u, v->up, sizeof view_u);
    int world = now && now->mode == CT_SCENE_WORLD;
    for (int k = 0; k < MAX_BITS; k++) {   /* smoke behind all */
        const bit *b = &bits[k];
        float u = b->on ? b->t / b->life : 1;
        if (b->on && b->kind == B_SMOKE) {
            float s = b->size * (1 + 2.2f * u);
            float c[3];   /* (over a fire it is lit from below, until it is up) */
            for (int i = 0; i < 3; i++)
                c[i] = b->col[i] + (b->lava && u < 0.5f ? (0.5f - u) * lava_glow[i] : 0);
            facing(v, Q_SMOKE, &b->x, s, s, 0.50f * (1 - u) * (u < 0.15f ? u / 0.15f : 1), b->seed, c);
        }
    }
    float at[3], size;
    for (int k = 0; world && k < S3D_MAX_VENTS && s3d_world_vent(k, look, at, &size); k++) {
        float u = vents[k].last > 0 ? vents[k].t / vents[k].last : 1, force = u < 1 ? sinf(3.1416f * sqrtf(u)) : 0;
        float r = 9 + 2.2f * sqrtf(size) + 12 * force;
        at[1] += 2;
        facing(v, Q_HALO, at, r, r, 0.20f + 0.05f * sinf(1.3f * clock_ + (float)k) + 0.22f * force, (float)k * 0.37f, lava_glow);
    }
    if (fire_on > 0.01f && now) {   /* the fire's own glow, and of each thing it throws */
        float f[3], on = s3d_pits_fire(f);
        facing(v, Q_HALO, f, 0.95f * fire_w, 0.62f * fire_w, 0.30f * on, 0.3f, lava_glow);
        facing(v, Q_HALO, f, 1.9f * fire_w, 1.3f * fire_w, 0.12f * on, 0.7f, lava_glow);
        for (int k = 0; now->erupt_w > 0 && k < now->n_thrown; k++) {
            thrown_at(now, k, f);
            float r = 2.3f * (float)now->thrown[k].size;
            facing(v, Q_HALO, f, r, r, 0.55f * fire_on, 0.1f * (float)k, lava_glow);
        }
    }
    for (int k = 0; k < MAX_BUBBLES; k++) {
        const bubble *b = &bubbles[k];
        if (!b->on)
            continue;
        float u = b->t / b->life, r = b->r * sqrtf(u < 1 ? u : 1) * (1 + 0.05f * sinf(23 * b->t)), p[3] = {b->x, b->y + 0.30f * r, b->z};
        facing(v, Q_BUBBLE + (b->lava ? Q_LAVA : 0), p, r, 0.92f * r, u < 0.12f ? u / 0.12f : 1, b->seed, b->col);
        if (b->lava)
            facing(v, Q_HALO, p, 4 * r, 4 * r, 0.22f * u, b->seed, lava_glow);
    }
    for (int k = 0; k < MAX_BITS; k++) {
        const bit *b = &bits[k];
        if (!b->on)
            continue;
        float u = b->t / b->life;
        if (b->kind == B_SPLASH) {
            facing(v, Q_SPLASH + (b->lava ? Q_LAVA : 0), &b->x, b->size, b->size, 1, b->seed, b->col);
            if (b->lava)
                facing(v, Q_HALO, &b->x, (world ? 1 : 5) + 3 * b->size, (world ? 1 : 5) + 3 * b->size, world ? 0.12f : 0.17f, b->seed, lava_glow);
        }
        else if (b->kind == B_RING) {
            float r = b->size * (1.0f + 1.7f * sqrtf(u));
            quad(Q_RING + (b->lava ? Q_LAVA : 0), &b->x, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -r}, 0.9f * (1 - u), r, b->seed, b->col);
        } else if (b->kind == B_EMBER) {   /* yellow, then red, then out */
            float c[3] = {1, 0.62f - 0.44f * u, 0.18f - 0.17f * u}, on = (1 - u * u) * (0.8f + 0.2f * sinf(31 * b->t + 40 * b->seed));
            facing(v, Q_SPARK, &b->x, 2.1f * b->size, 2.1f * b->size, (world && !b->lava ? 0.62f : 1.0f) * on, b->seed, c);
            facing(v, Q_HALO, &b->x, 6 * b->size, 6 * b->size, (world && !b->lava ? 0.035f : 0.16f) * on, b->seed, c);
        }
    }
    *n = 6 * nq;
    return quads;
}
