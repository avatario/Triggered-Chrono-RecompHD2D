/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_ice.h. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "scene3d_ice.h"

enum { SIDES = 6, CRYSTALS = 9, FACETS = SIDES * 5, THORNS = 9, SWEEP = 22, FIELD = 30, MAX_SHARDS = 620, MAX_PUFFS = 150,
       MAX_TRIS = (CRYSTALS + THORNS + SWEEP + FIELD) * FACETS + 4 * MAX_SHARDS + 2 * MAX_PUFFS + 8,
       K_SPARK = 4, K_HALO = 5, K_MIST = 23, K_ICE = 40 };
typedef struct { float p[3][3]; int edges; float seed; } facet;   /* edges: a bit per corner whose opposite edge is one of the crystal's */
typedef struct { float x[3], v[3], c[4][3], axis[3], angle, spin, t, life, seed; } shard;
typedef struct { float x[3], v[3], size, t, life, seed; int mist; } puff;

static int phase;             /* 0: none, 1: it stands, 2: broken */
static float age, at_[3], wide, high, flash;
static shard shards[MAX_SHARDS];
static int n_shards;
static puff puffs[MAX_PUFFS];
static int next_puff;
static uint32_t rnd_ = 0x51C3A97Bu, map_;
static float org[3], org_h;   /* what breaks now: about where, how high */
static float floor_;
static float blade[2][3], blade_age, sweep[2][3], sweep_age, frost[3];   /* hilt, tip; the crescent's box */
static float field[FIELD][4], field_at[3], field_age;      /* of each: where, how high */
static int field_on;
static int blade_on, sweep_on, frost_on;      /* frames left to go without news of it */
static const float pale[3] = {0.62f, 0.82f, 1.0f};

static float rnd(void)
{
    rnd_ ^= rnd_ << 13;
    rnd_ ^= rnd_ >> 17;
    rnd_ ^= rnd_ << 5;
    return (float)(rnd_ >> 8) / 16777216.0f;
}
/* A number of its own for (a, b), always the same. */
static float fixed(int a, int b)
{
    float h = sinf((float)a * 127.1f + (float)b * 311.7f) * 43758.547f;
    return h - floorf(h);
}
/* 0 to 1, a little past it and back. */
static float shoot(float u)
{
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    float k = u - 1;
    return 1 + 2.4f * k * k * k + 1.4f * k * k;
}

/* The facets of crystal k as it is now: a six-sided column, each side of a
   width of its own, its point off the middle. 0 is the one around it all. */
static int crystal(int k, facet *out)
{
    float way = 2.39996f * (float)k + 0.5f, grown = (age - (k ? 0.03f + 0.10f * fixed(k, 1) : 0.0f)) / (k ? 0.30f : 0.38f);
    if (grown <= 0)
        return 0;
    float up = shoot(grown), fat = shoot(grown * 1.5f);
    float r = (k ? 0.075f + 0.06f * fixed(k, 2) : 0.56f) * wide * fat, h = (k ? 0.22f + 0.30f * fixed(k, 3) : 1.22f) * high * up;
    float rz = k ? r : 0.62f * r, lean[2] = {k ? 0.34f * cosf(way) : 0.03f, k ? 0.26f * sinf(way) : 0.02f};
    float mid[3] = {at_[0] + (k ? 0.56f * wide * cosf(way) : 0), at_[1] - 2, at_[2] + (k ? 0.30f * wide * sinf(way) : 0)};
    static const float level[3] = {0.0f, 0.30f, 0.74f}, girth[3] = {0.74f, 1.0f, 0.80f};
    float ring[3][SIDES][3], tip[3] = {mid[0] + lean[0] * h + 0.16f * r, mid[1] + h, mid[2] + lean[1] * h};
    for (int i = 0; i < SIDES; i++) {
        float a = 6.28319f * ((float)i + 0.32f * (fixed(k, 10 + i) - 0.5f)) / SIDES + 0.3f + way, own = 0.86f + 0.28f * fixed(k, 20 + i);
        for (int l = 0; l < 3; l++) {
            float y = h * (level[l] + (l ? 0.11f * (fixed(k, 30 + 7 * l + i) - 0.5f) : 0));
            ring[l][i][0] = mid[0] + lean[0] * y + girth[l] * own * r * cosf(a);
            ring[l][i][1] = mid[1] + y;
            ring[l][i][2] = mid[2] + lean[1] * y + girth[l] * own * rz * sinf(a);
        }
    }
    int n = 0;
#define FACET(A, B, C, E) do { \
        memcpy(out[n].p[0], A, 12), memcpy(out[n].p[1], B, 12), memcpy(out[n].p[2], C, 12); \
        out[n].edges = E, out[n].seed = fixed(k, 50 + i * 3 + l), n++; } while (0)
    for (int i = 0; i < SIDES; i++) {
        int j = (i + 1) % SIDES;
        int l = 0;
        for (; l < 2; l++) {
            FACET(ring[l][i], ring[l][j], ring[l + 1][i], 2 | (l ? 4 : 0));
            FACET(ring[l][j], ring[l + 1][j], ring[l + 1][i], 1 | 4);
        }
        FACET(ring[2][i], ring[2][j], tip, 7);
    }
#undef FACET
    return n;
}

/* A spike from a to b, r thick, as crystal() has them. */
static int spike(const float a[3], const float b[3], float r, int k, facet *out)
{
    static const float level[3] = {0.0f, 0.34f, 0.74f}, girth[3] = {0.66f, 1.0f, 0.66f};
    float d[3], p[3], q[3], ring[3][SIDES][3], tip[3], l = 0;
    for (int i = 0; i < 3; i++)
        d[i] = b[i] - a[i], tip[i] = b[i], l += d[i] * d[i];
    l = sqrtf(l) + 1e-4f;
    float up[3] = {fabsf(d[1]) > 0.8f * l, fabsf(d[1]) <= 0.8f * l, 0};
    p[0] = d[1] * up[2] - d[2] * up[1], p[1] = d[2] * up[0] - d[0] * up[2], p[2] = d[0] * up[1] - d[1] * up[0];
    float m = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) + 1e-4f;
    for (int i = 0; i < 3; i++)
        p[i] /= m;
    q[0] = (d[1] * p[2] - d[2] * p[1]) / l, q[1] = (d[2] * p[0] - d[0] * p[2]) / l, q[2] = (d[0] * p[1] - d[1] * p[0]) / l;
    for (int i = 0; i < SIDES; i++) {
        float t = 6.28319f * ((float)i + 0.35f * (fixed(k, 10 + i) - 0.5f)) / SIDES + (float)k, own = 0.84f + 0.32f * fixed(k, 20 + i);
        for (int e = 0; e < 3; e++)
            for (int c = 0; c < 3; c++)
                ring[e][i][c] = a[c] + level[e] * d[c] + r * own * girth[e] * (cosf(t) * p[c] + sinf(t) * q[c]);
    }
    int n = 0;
    for (int i = 0; i < SIDES; i++) {
        int j = (i + 1) % SIDES, e = 0;
#define FACET(A, B, C, E) do { \
        memcpy(out[n].p[0], A, 12), memcpy(out[n].p[1], B, 12), memcpy(out[n].p[2], C, 12); \
        out[n].edges = E, out[n].seed = fixed(k, 50 + i * 3 + e), n++; } while (0)
        for (; e < 2; e++) {
            FACET(ring[e][i], ring[e][j], ring[e + 1][i], 2 | (e ? 4 : 0));
            FACET(ring[e][j], ring[e + 1][j], ring[e + 1][i], 1 | 4);
        }
        FACET(ring[2][i], ring[2][j], tip, 7);
#undef FACET
    }
    return n;
}
/* Ice on a blade: a sheath, and thorns off it. */
static int thorn(int k, facet *out)
{
    float d[3], a[3], b[3], on = shoot((blade_age - 0.05f * (float)k) / 0.28f), l = 0;
    if (blade_age <= 0.05f * (float)k)
        return 0;
    for (int i = 0; i < 3; i++)
        d[i] = blade[1][i] - blade[0][i], l += d[i] * d[i];
    l = sqrtf(l) + 1e-4f;
    if (!k) {
        for (int i = 0; i < 3; i++)
            a[i] = blade[0][i], b[i] = blade[0][i] + d[i] * (1 + 7 / l) * on;
        return spike(a, b, 3.4f, 40, out);
    }
    float t = 0.16f + 0.80f * (float)k / THORNS, way = k & 1 ? 1.0f : -1.0f, len = (4.5f + 5.0f * fixed(k, 71)) * on;
    for (int i = 0; i < 3; i++)
        a[i] = blade[0][i] + t * d[i], b[i] = a[i] + 0.65f * len * d[i] / l;
    b[0] += way * len * d[1] / l, b[1] -= way * len * d[0] / l, b[2] += (fixed(k, 72) - 0.3f) * len;
    return spike(a, b, 1.9f, 40 + k, out);
}
/* The crescent: its body piece by piece, and spikes off its outer side. */
static void bow(float u, float x[3])
{
    const float *a = sweep[0], *b = sweep[1];   /* (left and top, right and bottom) */
    float v = 1 - u;
    x[0] = v * v * (a[0] + 2) + 2 * u * v * (b[0] + 9) + u * u * (b[0] - 15);
    x[1] = v * v * (a[1] - 1) + 2 * u * v * (a[1] + 0.30f * (b[1] - a[1])) + u * u * (b[1] + 4);
    x[2] = v * v * a[2] + 2 * u * v * (a[2] + 0.30f * (b[2] - a[2])) + u * u * b[2] + 5 * sinf(3.14159f * u);
}
static int crescent(int k, facet *out)
{
    enum { BODY = 10 };
    float u = k < BODY ? (float)k / BODY : ((float)(k - BODY) + 0.5f) / (SWEEP - BODY), on = shoot((sweep_age - 0.13f * u) / 0.16f);
    float a[3], b[3], fat = sinf(3.14159f * powf(u, 0.8f));
    if (sweep_age <= 0.13f * u)
        return 0;
    bow(u, a);
    bow(u + 0.17f < 1 ? u + 0.17f : 1, b);
    if (k < BODY)
        return spike(a, b, (1.4f + 5.2f * fat) * on, 60 + k, out);
    float dx = b[0] - a[0], dy = b[1] - a[1], l = sqrtf(dx * dx + dy * dy) + 1e-3f, len = (5 + 13 * fat) * (0.7f + 0.6f * fixed(k, 81)) * on;
    b[0] = a[0] + len * (-dy / l - 0.5f * dx / l), b[1] = a[1] + len * (dx / l - 0.5f * dy / l), b[2] = a[2] + len * (fixed(k, 82) - 0.4f);
    return spike(a, b, 2.5f, 60 + k, out);
}

/* One of a glacier: the nearer to its middle the sooner it is there. */
static int berg(int k, facet *out)
{
    const float *q = field[k];
    float dx = q[0] - field_at[0], dz = q[2] - field_at[2], d = sqrtf(dx * dx + dz * dz) + 1, on = shoot((field_age - 0.0035f * d) / 0.24f);
    if (field_age <= 0.0035f * d || q[3] <= 0)
        return 0;
    float h = q[3] * on, lean = 0.20f + 0.30f * fixed(k, 91), a[3] = {q[0], q[1] - 2, q[2]};
    float b[3] = {q[0] + h * lean * dx / d, q[1] + h, q[2] + h * lean * dz / d};
    return spike(a, b, (4.0f + 0.13f * q[3]) * (0.8f + 0.5f * fixed(k, 92)) * (on < 1 ? on : 1), 90 + k, out);
}
void s3d_ice_field(const ct_scene *s, const float at[3])
{
    if (!field_on) {
        memcpy(field_at, at, sizeof field_at);
        field_age = 0, flash = 0.6f;
        for (int k = 0; k < FIELD; k++) {
            float way = 2.39996f * (float)k + 0.7f * rnd(), r = 24 + 17.0f * sqrtf((float)k) * (0.85f + 0.3f * rnd());
            float *q = field[k];
            q[0] = at[0] + r * cosf(way), q[1] = at[1], q[2] = at[2] + 0.72f * r * sinf(way);
            q[3] = (30 + 52 * rnd() * rnd()) * (q[2] > at[2] + 6 ? 0.55f : 1.15f);     /* (who stands there stays in sight) */
            for (int i = 0; i < s->n_objects && i < 11; i++) {
                float dx = q[0] - (float)s->object[i].x, dz = q[2] - at[1] - (float)s->object[i].y;
                if (!s->object[i].fx && fabsf(dx) < 17 && dz > -9 && dz < 22)
                    q[3] = 0;
            }
        }
    }
    field_on = 42;
}

static void throw_(int mist, const float x[3], float out, float up)
{
    puff *q = &puffs[next_puff++ % MAX_PUFFS];
    float way = 6.28319f * rnd();
    *q = (puff){.x = {x[0], x[1], x[2]}, .v = {out * cosf(way), up, 0.7f * out * sinf(way)}, .mist = mist, .seed = rnd()};
    q->size = mist ? 7 + 9 * rnd() : 1.0f + 1.5f * rnd();
    q->life = mist ? 0.7f + 0.8f * rnd() : 0.5f + 0.9f * rnd();
}

static void add_shard(float p[3][3], float force)
{
    if (n_shards == MAX_SHARDS)
        return;
    shard *s = &shards[n_shards++];
    float m[3], a[3], b[3], n[3], len = 0;
    for (int i = 0; i < 3; i++) {
        m[i] = (p[0][i] + p[1][i] + p[2][i]) / 3;
        a[i] = p[1][i] - p[0][i], b[i] = p[2][i] - p[0][i];
    }
    n[0] = a[1] * b[2] - a[2] * b[1], n[1] = a[2] * b[0] - a[0] * b[2], n[2] = a[0] * b[1] - a[1] * b[0];
    for (int i = 0; i < 3; i++)
        len += n[i] * n[i];
    len = sqrtf(len) + 1e-4f;
    float thick = 0.30f * sqrtf(len), dx = m[0] - org[0], dz = m[2] - org[2], d = sqrtf(dx * dx + dz * dz) + 1;
    thick = (n[0] * dx + n[2] * dz > 0 ? -1.0f : 1.0f) * (thick > 9 ? 9 : thick);
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++)
            s->c[k][i] = (p[k][i] - m[i]) * 0.96f;
        s->c[3][i] = n[i] / len * thick;
        s->x[i] = m[i];
        s->axis[i] = rnd() - 0.5f;
    }
    len = sqrtf(s->axis[0] * s->axis[0] + s->axis[1] * s->axis[1] + s->axis[2] * s->axis[2]) + 1e-3f;
    for (int i = 0; i < 3; i++)
        s->axis[i] /= len;
    float out = force * (26 + 74 * rnd() * rnd());
    s->v[0] = out * dx / d + 16 * (rnd() - 0.5f), s->v[2] = 0.8f * out * dz / d + 16 * (rnd() - 0.5f);
    s->v[1] = force * (14 + 74 * rnd()) * (0.5f + 0.5f * (m[1] - org[1]) / (org_h + 1));
    s->angle = 0, s->spin = (rnd() - 0.5f) * 15, s->t = 0, s->life = 1.1f + 0.9f * rnd(), s->seed = rnd();
}

static void break_up(void)
{
    facet f[FACETS];
    memcpy(org, at_, sizeof org);
    org_h = high;
    for (int k = 0; k < CRYSTALS; k++) {
        int n = crystal(k, f);
        for (int i = 0; i < n; i++) {
            if (k) {
                add_shard(f[i].p, 0.8f);
                continue;
            }
            /* The great one: each facet to pieces about a point in it, and of each edge. */
            float in[3], e[3][3], a = 0.25f + 0.25f * rnd(), b = 0.25f + 0.25f * rnd();
            for (int j = 0; j < 3; j++) {
                in[j] = f[i].p[0][j] * a + f[i].p[1][j] * b + f[i].p[2][j] * (1 - a - b);
                for (int c = 0; c < 3; c++)
                    e[c][j] = f[i].p[c][j] * (0.38f + 0.06f * (float)c) + f[i].p[(c + 1) % 3][j] * (0.62f - 0.06f * (float)c);
            }
            for (int c = 0; c < 3; c++) {
                float t[3][3], u[3][3];
                memcpy(t[0], f[i].p[c], 12), memcpy(t[1], e[c], 12), memcpy(t[2], in, 12);
                memcpy(u[0], e[c], 12), memcpy(u[1], f[i].p[(c + 1) % 3], 12), memcpy(u[2], in, 12);
                add_shard(t, 1);
                add_shard(u, 1);
            }
        }
    }
    for (int k = 0; k < 64; k++) {
        float x[3] = {at_[0] + (rnd() - 0.5f) * wide, at_[1] + rnd() * high, at_[2] + (rnd() - 0.5f) * 0.5f * wide};
        throw_(k < 18, x, k < 18 ? 24 + 20 * rnd() : 30 + 70 * rnd(), k < 18 ? 6 * rnd() : 20 + 60 * rnd());
    }
    flash = 1;
}

/* A small thing of ice breaks. */
static void break_small(int (*piece)(int, facet *), int pieces, const float *about, float force)
{
    facet f[FACETS];
    memcpy(org, about, sizeof org);
    org_h = 30;
    for (int k = 0; k < pieces; k++)
        for (int n = piece(k, f), i = k & 1; i < n; i += 2)
            add_shard(f[i].p, force);
    for (int k = 0; k < 12; k++)
        throw_(0, about, 20 + 40 * rnd(), 10 + 40 * rnd());
}

/* How large the fighter is, from its pieces on the screen. */
static void measure(const ct_scene *s, int who, const s3d_view *v, float stretch)
{
    const ct_scene_object *o = &s->object[who];
    int x0 = 999, x1 = -999, y0 = 999;
    for (int i = 3; i < s->n_objects && s->oam; i++) {   /* (a giant is two, one over the other) */
        const ct_scene_object *p = &s->object[i];
        if (p != o && (abs(p->x - o->x) > 8 || p->y != o->y))
            continue;
      for (int j = 0; j < p->n_pieces; j++) {
        int e = p->piece[j] & 127, hi = s->oam[0x100 + e / 8] >> (2 * (e % 8)), size = s->obj_size[hi >> 1 & 1];
        int x = (int)(s->oam[2 * e] & 0xFF) - (hi & 1 ? 256 : 0), y = (int)(s->oam[2 * e] >> 8);
        if (y >= 224)
            continue;
        x0 = x < x0 ? x : x0, x1 = x + size > x1 ? x + size : x1, y0 = y < y0 ? y : y0;
      }
    }
    float w = x1 > x0 ? (float)(x1 - x0) : 32, h = y0 < 999 ? (float)(o->y - s->camera_y - y0) : 44;
    wide = w < 34 ? 34 : w > 110 ? 110 : w;
    h = h < 40 ? 40 : h > 140 ? 140 : h;
    float g = s3d_ground(s, who);
    at_[0] = (float)(x1 > x0 ? s->camera_x + (x0 + x1) / 2 : o->x), at_[1] = g, at_[2] = (float)o->y + g;
    /* (a sprite's pixel is not the ground's: as tall and wide as it is seen) */
    float top[3], px = s3d_sprite_place(v, stretch, at_, 0, h, 0, top), st = -v->fwd[1], ct = v->up[1], far_ = 1;
    for (int i = 0; i < 3; i++)
        far_ += (at_[i] - v->eye[i]) * v->fwd[i];
    h = (top[0] - at_[0]) * v->up[0] + (top[1] - at_[1]) * v->up[1] + (top[2] - at_[2]) * v->up[2];
    wide *= px;
    high = h / (ct + h * st / far_);
}

void s3d_ice_step(const ct_scene *s, int who, int whole, const s3d_view *v, float stretch)
{
    const float dt = 1.0f / 60;
    if (s->map_id != map_)
        phase = blade_on = sweep_on = frost_on = field_on = 0, n_shards = 0, flash = 0, memset(puffs, 0, sizeof puffs);
    map_ = s->map_id;
    age += dt;
    flash *= 0.90f;
    if (phase != 1 && who >= 0 && who < s->n_objects && whole) {
        phase = 1, age = 0, flash = 0.8f;
        measure(s, who, v, stretch);
        floor_ = at_[1];
        for (int k = 0; k < 14; k++)
            throw_(1, (const float[3]){at_[0] + (rnd() - 0.5f) * wide, at_[1] + 4 + 8 * rnd(), at_[2] + (rnd() - 0.5f) * 0.6f * wide}, 20, 8);
    } else if (phase == 1 && (who < 0 || !whole)) {
        phase = 2;
        break_up();
    }
    if (phase == 1 && rnd() < (age < 0.6f ? 0.6f : 0.14f)) {   /* frost off it */
        float way = 6.28319f * rnd(), x[3] = {at_[0] + 0.55f * wide * cosf(way), at_[1] + high * rnd(), at_[2] + 0.36f * wide * sinf(way)};
        throw_(0, x, 5, -3);
    }
    /* The cold in the air, on a blade, and the crescent it leaves: as deep as
       the enemy they are at. */
    int near_ = -1;
    for (int k = 0; k < s->n_effects; k++) {
        int kind = s->effect[k].kind, x = s->effect[k].x, y = s->effect[k].y, x2 = s->effect[k].x2, y2 = s->effect[k].y2;
        if (kind != CT_EFFECT_FROST && kind != CT_EFFECT_ICED && kind != CT_EFFECT_SWEEP)
            continue;
        for (int j = 3; j < s->n_objects && j < 11; j++)
            if (s->object[j].n_pieces && (near_ < 0 || abs(s->object[j].x - s->camera_x - x) < abs(s->object[near_].x - s->camera_x - x)))
                near_ = j;
        if (near_ < 0)
            break;
        float g = s3d_ground(s, near_), ey = (float)s->object[near_].y, foot = ey - (float)s->camera_y;
        float at[3] = {(float)s->object[near_].x, g, ey + g}, off = at[0] - (float)s->camera_x;
        float a[3], b[3];   /* (as its own sprites are, a little before them) */
        s3d_sprite_place(v, stretch, at, (float)x - off, foot - (float)y, 9, a);
        s3d_sprite_place(v, stretch, at, (float)x2 - off, foot - (float)y2, 9, b);
        floor_ = g;
        if (kind == CT_EFFECT_FROST)
            memcpy(frost, a, sizeof a), frost_on = 5;
        else if (kind == CT_EFFECT_ICED) {
            blade_age = blade_on ? blade_age : 0;
            memcpy(blade[0], a, sizeof a), memcpy(blade[1], b, sizeof b);
            blade_on = 7;
        } else {
            if (!sweep_on) {
                sweep_age = 0, flash = 0.5f;
            }
            memcpy(sweep[0], a, sizeof a), memcpy(sweep[1], b, sizeof b);
            sweep_on = 5;
        }
    }
    field_age += dt;
    if (field_on && !--field_on)
        break_small(berg, FIELD, field_at, 0.9f);
    if (field_on && rnd() < 0.4f) {
        const float *q = field[(int)(rnd() * FIELD * 0.999f)];
        throw_(rnd() < 0.5f, (const float[3]){q[0], q[1] + rnd() * q[3], q[2]}, 8, -3);
    }
    blade_age += dt, sweep_age += dt;
    if (sweep_on && !--sweep_on)
        break_small(crescent, SWEEP, (const float[3]){sweep[1][0] - 20, sweep[1][1], sweep[0][2]}, 0.7f);
    if (blade_on && !--blade_on)
        break_small(thorn, THORNS, blade[1], 0.5f);
    frost_on -= frost_on > 0;
    if ((frost_on || blade_on) && rnd() < 0.55f) {
        float x[3], u = rnd();
        for (int i = 0; i < 3; i++)
            x[i] = blade_on ? blade[0][i] + u * (blade[1][i] - blade[0][i]) + 4 * (rnd() - 0.5f) : frost[i] + 9 * (rnd() - 0.5f);
        throw_(blade_on && rnd() < 0.2f, x, 7, -4);
    }
    int alive = 0;
    for (int k = 0; k < n_shards; k++) {
        shard *q = &shards[k];
        if ((q->t += dt) > q->life)
            continue;
        alive = 1;
        q->v[1] -= 215 * dt;
        for (int i = 0; i < 3; i++)
            q->x[i] += q->v[i] * dt;
        q->angle += q->spin * dt;
        if (q->x[1] < floor_ + 1 && q->v[1] < 0) {   /* it strikes the ground */
            q->x[1] = floor_ + 1;
            q->v[1] *= -0.34f, q->v[0] *= 0.6f, q->v[2] *= 0.6f, q->spin *= 0.55f;
        }
    }
    if (!alive)
        n_shards = 0;
    for (int k = 0; k < MAX_PUFFS; k++) {
        puff *q = &puffs[k];
        if (q->t >= q->life)
            continue;
        q->t += dt;
        for (int i = 0; i < 3; i++)
            q->x[i] += q->v[i] * dt, q->v[i] *= q->mist ? 0.97f : 0.985f;
        q->v[1] -= (q->mist ? 2.0f : 60.0f * (phase == 2 ? 1.0f : 0.15f)) * dt;
    }
}

int s3d_ice_light(int k, float at[3], float col[3], float *amt, float *reach)
{
    if (k == 1 && (blade_on || sweep_on || frost_on)) {
        const float *x = blade_on ? blade[1] : sweep_on ? sweep[1] : frost;
        for (int i = 0; i < 3; i++)
            at[i] = x[i];
        col[0] = 0.40f, col[1] = 0.66f, col[2] = 1.0f;
        *amt = sweep_on ? 0.8f : 0.5f;
        *reach = 95;
        return 1;
    }
    if (k > 1)
        return 0;
    at[0] = at_[0], at[1] = at_[1] + 0.35f * high, at[2] = at_[2];
    col[0] = 0.36f, col[1] = 0.62f, col[2] = 1.0f;
    *amt = 0.0005f + (phase == 1 ? 0.42f * (age < 0.3f ? age / 0.3f : 1) : 0) + 0.9f * flash;
    *reach = 70 + 1.1f * wide;
    return 1;
}

/* ---- drawing ---- */
typedef struct { float far_; int at; } order;
static s3d_drop out_[3 * MAX_TRIS], tris[3 * MAX_TRIS];
static order by[MAX_TRIS];
static int n_tris;

static void tri(const float *a, const float *b, const float *c, float amt, int edges, float seed, float kind, const float *col)
{
    const float *p[3] = {a, b, c};
    if (n_tris == MAX_TRIS)
        return;
    for (int k = 0; k < 3; k++)
        tris[3 * n_tris + k] = (s3d_drop){p[k][0], p[k][1], p[k][2], k == 0, k == 1, amt, (float)edges, seed, kind, col[0], col[1], col[2]};
    n_tris++;
}
static void spot(const s3d_view *v, int kind, const float x[3], float r, float amt, float seed, const float *col)
{
    static const signed char q[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    if (n_tris + 2 > MAX_TRIS || amt < 0.01f)
        return;
    for (int k = 0; k < 6; k++) {
        float a = q[k][0], b = q[k][1];
        tris[3 * n_tris + k] = (s3d_drop){x[0] + r * (a * v->right[0] + b * v->up[0]), x[1] + r * (a * v->right[1] + b * v->up[1]),
                                          x[2] + r * (a * v->right[2] + b * v->up[2]), a, b, amt, r, seed, (float)kind, col[0], col[1], col[2]};
    }
    n_tris += 2;
}
static int nearer(const void *a, const void *b)
{
    float x = ((const order *)a)->far_, y = ((const order *)b)->far_;
    return x > y ? -1 : x < y ? 1 : ((const order *)a)->at - ((const order *)b)->at;
}

const s3d_drop *s3d_ice_draw(const s3d_view *v, int *n)
{
    static const float ice[3] = {0.40f, 0.62f, 1.0f}, white[3] = {0.86f, 0.94f, 1.0f};
    n_tris = 0;
    if (phase == 1)
        for (int k = 0; k < CRYSTALS; k++) {
            facet f[FACETS];
            int m = crystal(k, f);
            for (int i = 0; i < m; i++)
                tri(f[i].p[0], f[i].p[1], f[i].p[2], k ? 0.80f : 0.52f, f[i].edges, f[i].seed, K_ICE, ice);
        }
    for (int k = 0; k < FIELD && field_on; k++) {
        facet f[FACETS];
        int m = berg(k, f);
        for (int i = 0; i < m; i++)
            tri(f[i].p[0], f[i].p[1], f[i].p[2], 0.9f, f[i].edges, f[i].seed, K_ICE, ice);
    }
    for (int k = 0; k < THORNS + SWEEP; k++) {
        facet f[FACETS];
        int m = k < THORNS ? blade_on ? thorn(k, f) : 0 : sweep_on ? crescent(k - THORNS, f) : 0;
        for (int i = 0; i < m; i++)
            tri(f[i].p[0], f[i].p[1], f[i].p[2], 0.9f, f[i].edges, f[i].seed, K_ICE, ice);
    }
    if (frost_on || blade_on) {
        const float *x = blade_on ? blade[1] : frost;
        spot(v, K_SPARK, x, blade_on ? 7 : 11, 0.9f, 0.2f, pale);
        spot(v, K_HALO, x, 20, 0.30f, 0.7f, pale);
    }
    for (int k = 0; k < n_shards; k++) {
        const shard *s = &shards[k];
        if (s->t > s->life)
            continue;
        float p[4][3], c = cosf(s->angle), d = sinf(s->angle), left = (s->life - s->t) / 0.45f, small = left < 1 ? 0.4f + 0.6f * left : 1;
        const float *a = s->axis;
        for (int j = 0; j < 4; j++) {
            const float *q = s->c[j];
            float dot = a[0] * q[0] + a[1] * q[1] + a[2] * q[2];
            float x[3] = {a[1] * q[2] - a[2] * q[1], a[2] * q[0] - a[0] * q[2], a[0] * q[1] - a[1] * q[0]};
            for (int i = 0; i < 3; i++)
                p[j][i] = s->x[i] + small * (q[i] * c + x[i] * d + a[i] * dot * (1 - c));
        }
        float on = 0.84f * (left < 1 ? left : 1);
        tri(p[0], p[1], p[2], on, 7, s->seed, K_ICE, ice);
        tri(p[0], p[1], p[3], on, 7, s->seed, K_ICE, ice);
        tri(p[1], p[2], p[3], on, 7, s->seed, K_ICE, ice);
        tri(p[2], p[0], p[3], on, 7, s->seed, K_ICE, ice);
    }
    for (int k = 0; k < MAX_PUFFS; k++) {
        const puff *q = &puffs[k];
        float u = q->life > 0 ? q->t / q->life : 1;
        if (u >= 1)
            continue;
        if (q->mist)
            spot(v, K_MIST, q->x, q->size * (1 + 1.4f * u), 0.34f * (1 - u) * (u < 0.12f ? u / 0.12f : 1), q->seed, white);
        else {
            float on = (1 - u) * (0.65f + 0.35f * sinf(27 * q->t + 40 * q->seed));
            spot(v, K_SPARK, q->x, 1.5f * q->size, on, q->seed, white);
            spot(v, K_HALO, q->x, 4.5f * q->size, 0.16f * on, q->seed, pale);
        }
    }
    if (phase == 1 || (phase == 2 && flash > 0.02f)) {
        float x[3] = {at_[0], at_[1] + 0.45f * high, at_[2] + 2}, on = (phase == 1 ? 0.10f : 0) + 0.34f * flash;
        spot(v, K_HALO, x, 0.95f * high, on, 0.4f, pale);
    }
    for (int k = 0; k < n_tris; k++) {
        float d = 0;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                d += ((&tris[3 * k + j].x)[i] - v->eye[i]) * v->fwd[i];
        by[k] = (order){d, k};
    }
    qsort(by, (size_t)n_tris, sizeof *by, nearer);
    for (int k = 0; k < n_tris; k++)
        memcpy(&out_[3 * k], &tris[3 * by[k].at], 3 * sizeof *out_);
    *n = 3 * n_tris;
    return out_;
}
