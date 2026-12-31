/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The 3D view's effects (ct_scene_object.fx): what the console shows as a
 * few flat frames, made of things with depth instead. Bursts are little
 * cubes thrown out and falling; a time gate is a ball, a fire a volume,
 * both on one quad that the shader fills in (scene3d.frag, fxSurface).
 * They give light too (s3d_fx_lights). */
#include <math.h>
#include <string.h>
#include "scene3d.h"

#define MAX_BITS 1600
#define MAX_FX_LIGHTS 12

typedef struct {
    float x, y, z, vx, vy, vz, fall, drag, size, floor;
    short age, life;
    unsigned char ramp;
} bit;
static bit bits[MAX_BITS];
static int n_bits;
static float floor_;   /* how high the ground is where bits are thrown */
static struct { unsigned char fx, step; short wait; } was[CT_SCENE_MAX_OBJECTS];
static struct { float at[3], col[3], reach; } glow[MAX_FX_LIGHTS];
static int n_glow;
static struct { float at[3], col[3], reach; int age, life; } flash[8];
static uint32_t on_map, rnd_ = 0x9E3779B9u;

/* From when it is born to when it goes out. */
static const unsigned char ramps[4][5][3] = {
    {{255, 250, 214}, {255, 222, 96}, {255, 146, 32}, {214, 60, 16}, {104, 20, 12}},      /* fire */
    {{255, 255, 255}, {255, 190, 226}, {238, 70, 140}, {110, 60, 214}, {44, 36, 132}},    /* night */
    {{255, 255, 240}, {255, 236, 140}, {248, 186, 48}, {200, 104, 24}, {92, 40, 12}},     /* gold */
    {{255, 255, 255}, {226, 240, 255}, {186, 214, 246}, {132, 170, 222}, {92, 124, 190}}, /* water */
};

enum { MIST = 4 };   /* (no color ramp: soft) */

static float rnd(void)   /* 0-1 */
{
    rnd_ ^= rnd_ << 13;
    rnd_ ^= rnd_ >> 17;
    rnd_ ^= rnd_ << 5;
    return (float)(rnd_ >> 8) / 16777216.0f;
}

static void throw_bit(float x, float y, float z, float vx, float vy, float vz, float fall, float drag,
                      float size, int life, int ramp)
{
    if (n_bits == MAX_BITS)
        return;
    bits[n_bits++] = (bit){x, y, z, vx, vy, vz, fall, drag, size, floor_, 0, (short)life, (unsigned char)ramp};
}

static void add_glow(float x, float y, float z, const unsigned char *c, float amt, float reach)
{
    if (n_glow == MAX_FX_LIGHTS)
        return;
    glow[n_glow].at[0] = x;
    glow[n_glow].at[1] = y;
    glow[n_glow].at[2] = z;
    for (int i = 0; i < 3; i++)
        glow[n_glow].col[i] = (float)c[i] / 255.0f * amt;
    glow[n_glow++].reach = reach;
}

static void add_flash(float x, float y, float z, const unsigned char *c, float reach, int life)
{
    int k = 0;
    for (int j = 1; j < 8; j++)
        if (flash[j].life - flash[j].age < flash[k].life - flash[k].age)
            k = j;
    flash[k].at[0] = x;
    flash[k].at[1] = y;
    flash[k].at[2] = z;
    for (int i = 0; i < 3; i++)
        flash[k].col[i] = (float)c[i] / 255.0f;
    flash[k].reach = reach;
    flash[k].age = 0;
    flash[k].life = life;
}

/* n of them, out from a point all ways alike. */
static void burst(float x, float y, float z, int n, float speed, float fall, float drag, float size,
                  int life, int ramp)
{
    for (int k = 0; k < n; k++) {
        float h = 1.0f - 2.0f * ((float)k + 0.5f) / (float)n, r = sqrtf(1.0f - h * h);
        float a = (float)k * 2.39996f, s = speed * (0.65f + 0.45f * rnd());
        throw_bit(x, y, z, s * r * cosf(a), s * h, s * r * sinf(a), fall, drag,
                  size * (0.7f + 0.6f * rnd()), (int)((float)life * (0.6f + 0.5f * rnd())), ramp);
    }
}

static uint32_t fx_tile(int kind, unsigned what)
{
    return (what & 0x7FFFu) | (uint32_t)kind << S3D_PAL_SHIFT | S3D_OBJ |
           (uint32_t)S3D_N_WATER << S3D_NORMAL_SHIFT;
}

/* A quad from its top left corner and its two edges. */
static void quad(s3d_mesh *m, const float *tl, const float *u, const float *v, uint32_t tile)
{
    const float U[3] = {u[0] / 8, u[1] / 8, u[2] / 8}, V[3] = {v[0] / 8, v[1] / 8, v[2] / 8};
    s3d_emit(m, tl, U, V, tile, 0, 0);
}

/* A quad about a point, facing the camera's usual look down. */
static void face(s3d_mesh *m, float x, float y, float z, float r, uint32_t tile)
{
    const float up[2] = {0.766f, -0.643f};   /* y, z of the picture's up */
    const float tl[3] = {x - r, y + up[0] * r, z + up[1] * r};
    const float U[3] = {2 * r, 0, 0}, V[3] = {0, -2 * r * up[0], -2 * r * up[1]};
    quad(m, tl, U, V, tile);
}

static void cube(s3d_mesh *m, const bit *b, float s, const unsigned char *c)
{
    float x = b->x - 0.5f * s, y = b->y - 0.5f * s, z = b->z - 0.5f * s;
    for (int f = 0; f < 3; f++) {   /* top, front, the side towards the light */
        static const float shade[3] = {1.0f, 0.86f, 0.7f};
        unsigned col = 0;
        for (int i = 0; i < 3; i++)
            col |= (unsigned)((float)c[i] * shade[f] / 8.0f) << (5 * i);
        const float tl[3] = {x, y + s, f == 0 ? z : z + s};
        const float tl2[3] = {x, y + s, z};
        const float U[3] = {f == 2 ? 0 : s, 0, f == 2 ? s : 0};
        const float V[3] = {0, f == 0 ? 0 : -s, f == 0 ? s : 0};
        quad(m, f == 2 ? tl2 : tl, U, V, fx_tile(S3D_FX_CUBE, col));
    }
}

void s3d_fx_begin(const ct_scene *s)
{
    n_glow = 0;
    if (s->map_id != on_map) {
        on_map = s->map_id;
        n_bits = 0;
        memset(was, 0, sizeof was);
        memset(flash, 0, sizeof flash);
    }
}

int s3d_fx_object(const ct_scene *s, int k, float z, float y, float stretch, s3d_mesh *m)
{
    const ct_scene_object *o = &s->object[k];
    float x = (float)o->x;
    floor_ = y;
    int fresh = was[k].fx != o->fx || o->fx_step < was[k].step;
    was[k].fx = o->fx;
    was[k].step = o->fx_step;
    if (was[k].wait > 0)
        was[k].wait--;
    if (fresh && was[k].wait > 0)
        fresh = 0;
    static const unsigned char blue[3] = {96, 170, 255};
    switch (o->fx) {
    case CT_FX_ORB:   /* a time gate, waiting */
        face(m, x, y + 11, z, 9, fx_tile(S3D_FX_ORB, 0));
        add_glow(x, y + 14, z + 4, blue, 0.75f, 72);
        return 1;
    case CT_FX_GATE: {   /* its upper half has all of it, as far as it is open */
        float open = (float)(s->iris < 31 ? s->iris : 31);
        if (open < 2)
            return 1;
        face(m, x, y + 33, z + 8, open, fx_tile(S3D_FX_GATE, 0));
        add_glow(x, y + 33, z + 16, blue, open / 31, 40 + 3.5f * open);
        if (open > 24 && rnd() < 0.5f) {   /* what it draws in */
            float a = rnd() * 6.2832f, r = 46;
            throw_bit(x + r * cosf(a), y + 33 + r * 0.7f * sinf(a), z + 8 + 12 * (rnd() - 0.5f),
                      -1.3f * cosf(a), -0.9f * sinf(a), 0, 0, 1, 1.4f, 26, 3);
        }
        return 1;
    }
    case CT_FX_GATE_LOW:
        return 1;
    case CT_FX_FIRE:
    case CT_FX_FLAME: {
        int big = o->fx == CT_FX_FIRE, w = big ? 26 : 12, h = big ? 38 : 19;
        const float tl[3] = {x - 0.5f * (float)w, y + (float)h * stretch, z};
        const float U[3] = {(float)w, 0, 0}, V[3] = {0, -(float)h * stretch, 0};
        quad(m, tl, U, V, fx_tile(S3D_FX_FIRE, (unsigned)w | (unsigned)h << 5 | (unsigned)(k & 15) << 11));
        add_glow(x, y + 0.45f * (float)h, z + 5, ramps[0][2], big ? 1.0f : 0.6f, big ? 120 : 64);
        if (rnd() < (big ? 0.22f : 0.07f))
            throw_bit(x + (rnd() - 0.5f) * 0.6f * (float)w, y + 0.6f * (float)h, z + (rnd() - 0.5f) * 8,
                      (rnd() - 0.5f) * 0.25f, 0.45f + 0.4f * rnd(), (rnd() - 0.5f) * 0.2f, -0.002f, 0.99f,
                      1.1f, 34 + (int)(26 * rnd()), 0);
        return 1;
    }
    case CT_FX_BLAST:
    case CT_FX_BLAST_BIG: {
        int big = o->fx == CT_FX_BLAST_BIG;
        if (fresh) {
            float h = y + (big ? 17.0f : 9.0f);
            burst(x, h, z + 3, big ? 90 : 34, big ? 2.1f : 1.15f, 0.012f, 0.9f, big ? 4.4f : 2.8f, big ? 34 : 26, 0);
            burst(x, h, z + 3, big ? 40 : 12, big ? 1.0f : 0.6f, -0.01f, 0.93f, big ? 6.0f : 3.6f, big ? 24 : 18, 0);
            burst(x, h, z + 3, big ? 26 : 8, big ? 3.0f : 1.9f, 0.09f, 0.985f, 1.5f, 46, 2);
            add_flash(x, h, z + 8, ramps[0][1], big ? 170 : 90, big ? 26 : 18);
            was[k].wait = 12;
        }
        return 1;
    }
    case CT_FX_ROCKET:
    case CT_FX_ROCKET_GOLD:
        if (fresh) {   /* up in the air, where it looks the same from here */
            int ramp = o->fx == CT_FX_ROCKET ? 1 : 2;
            float h = 74 + 16 * rnd(), zz = z + 48;
            burst(x, h, zz, 70, 2.0f, 0.03f, 0.95f, 2.2f, 62, ramp);
            burst(x, h, zz, 24, 1.0f, 0.03f, 0.95f, 2.0f, 44, 3 - ramp);
            for (int j = 0; j < 12; j++)   /* its trail */
                throw_bit(x + 0.6f * (rnd() - 0.5f), h - 4.0f * (float)j, zz, 0, 0.25f, 0, 0.004f, 0.97f, 1.3f,
                          26 - j, 2);
            add_flash(x, h - 20, zz, ramps[ramp][1], 190, 30);
            was[k].wait = 50;
        }
        return 1;
    case CT_FX_SPLASH:
        if (fresh) {
            for (int j = 0; j < 46; j++) {
                float a = (float)j * 2.39996f, v = 0.35f + 0.75f * rnd();
                throw_bit(x + 3 * cosf(a), y + 1, z + 3 * sinf(a), v * cosf(a), 1.3f + 1.5f * rnd(),
                          0.7f * v * sinf(a), 0.11f, 0.995f, 1.5f + 0.8f * rnd(), 44, 3);
            }
            was[k].wait = 12;
        }
        return 1;
    default:
        return 0;
    }
}

void s3d_fx_ember(float x, float y, float z, float how_often)
{
    floor_ = y - 200;
    if (rnd() < how_often)
        throw_bit(x + 5 * (rnd() - 0.5f), y + 3 * rnd(), z + 2 * rnd(), 0.22f * (rnd() - 0.5f),
                  0.3f + 0.3f * rnd(), 0.12f * rnd(), -0.001f, 0.99f, 0.9f, 30 + (int)(30 * rnd()), 0);
}

/* The foot of a fall, 8 px of it from x: spray thrown up and forward, and
   mist that rolls out. */
void s3d_fx_spray(float x, float y, float z, float high)
{
    floor_ = y - 1.5f;   /* (it goes back into the water) */
    float amt = high > 48 ? 1.0f : 0.35f + 0.65f * high / 48;
    if (n_bits < MAX_BITS - 500 && rnd() < 0.3f * amt)
        throw_bit(x + 8 * rnd(), y + 0.5f, z + 3 * rnd(), 0.7f * (rnd() - 0.5f), amt * (0.5f + 1.1f * rnd()),
                  0.1f + 0.45f * rnd(), 0.065f, 0.99f, 0.7f + 0.7f * rnd(), 24 + (int)(16 * rnd()), 3);
    if (n_bits < MAX_BITS - 500 && rnd() < 0.028f * amt)
        throw_bit(x + 8 * rnd(), y + 3, z + 2 + 4 * rnd(), 0.16f * (rnd() - 0.5f), 0.07f + 0.09f * rnd(),
                  0.05f + 0.12f * rnd(), 0, 1, amt * (8 + 6 * rnd()), 70 + (int)(50 * rnd()), MIST);
}

/* An attack's own light, eased: its pictures come and go every few frames. */
static struct { float at[3], col[3], reach, amt, want; } shine[8];

void s3d_fx_shine(float x, float y, float z, const float col[3], float amt, float reach)
{
    int k = -1, dim = 0;
    float best = 44.0f * 44.0f;
    for (int j = 0; j < 8; j++) {
        float dx = shine[j].at[0] - x, dy = shine[j].at[1] - y, dz = shine[j].at[2] - z;
        float d = dx * dx + dy * dy + dz * dz;
        if (shine[j].amt > 0.01f && d < best) {
            best = d;
            k = j;
        }
        dim = shine[j].amt < shine[dim].amt ? j : dim;
    }
    float e = 0.45f;
    if (k < 0) {
        k = dim;
        shine[k].amt = 0.02f;
        e = 1.0f;
    }
    float to[3] = {x, y, z};
    for (int i = 0; i < 3; i++) {
        shine[k].at[i] += (to[i] - shine[k].at[i]) * e;
        shine[k].col[i] += (col[i] - shine[k].col[i]) * e;
    }
    shine[k].reach += (reach - shine[k].reach) * e;
    shine[k].want = amt > shine[k].want ? amt : shine[k].want;
}

void s3d_fx_end(s3d_mesh *m)
{
    for (int k = 0; k < 8; k++) {
        shine[k].amt += (shine[k].want - shine[k].amt) * (shine[k].want > shine[k].amt ? 0.4f : 0.14f);
        shine[k].want = 0;
        if (shine[k].amt < 0.015f) {
            shine[k].amt = 0;
            continue;
        }
        unsigned char c[3];
        for (int i = 0; i < 3; i++)
            c[i] = (unsigned char)(shine[k].col[i] * 255.0f);
        add_glow(shine[k].at[0], shine[k].at[1], shine[k].at[2], c, shine[k].amt, shine[k].reach);
    }
    for (int k = 0; k < n_bits; k++) {
        bit *b = &bits[k];
        if (++b->age >= b->life) {
            *b = bits[--n_bits];
            k--;
            continue;
        }
        b->x += b->vx;
        b->y += b->vy;
        b->z += b->vz;
        b->vx *= b->drag;
        b->vy = b->vy * b->drag - b->fall;
        b->vz *= b->drag;
        if (b->y < b->floor + 0.6f && b->vy < 0) {   /* on the floor: a small hop, then still */
            b->y = b->floor + 0.6f;
            b->vy *= -0.3f;
            b->vx *= 0.6f;
            b->vz *= 0.6f;
        }
        float t = (float)b->age / (float)b->life, q = t * 4.99f;
        if (b->ramp == MIST) {
            face(m, b->x, b->y, b->z, b->size * (0.6f + 0.7f * t),
                 fx_tile(S3D_FX_MIST, (unsigned)(t * 63.0f) | (unsigned)(b->life & 31) << 6));
            continue;
        }
        cube(m, b, b->size * (t < 0.55f ? 1.0f : 1.0f - 0.85f * (t - 0.55f) / 0.45f), ramps[b->ramp][(int)q]);
    }
    for (int k = 0; k < 8; k++)
        if (flash[k].age < flash[k].life) {
            float t = 1.0f - (float)flash[k].age++ / (float)flash[k].life;
            unsigned char c[3];
            for (int i = 0; i < 3; i++)
                c[i] = (unsigned char)(flash[k].col[i] * 255.0f);
            add_glow(flash[k].at[0], flash[k].at[1], flash[k].at[2], c, 1.1f * t, flash[k].reach);
        }
}

int s3d_fx_light(int k, float at[3], float col[3], float *reach)
{
    if (k < 0 || k >= n_glow)
        return 0;
    memcpy(at, glow[k].at, sizeof glow[k].at);
    memcpy(col, glow[k].col, sizeof glow[k].col);
    *reach = glow[k].reach;
    return 1;
}
