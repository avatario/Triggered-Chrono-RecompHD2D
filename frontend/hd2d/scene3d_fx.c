/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The 3D view's effects (ct_scene_object.fx): what the console shows as a
 * few flat frames, made of things with depth instead. Bursts are sparks and
 * puffs of fire thrown out and falling; a time gate is a ball, a fire a
 * volume, each on one quad that the shader fills in. All of it is light in
 * the air, laid over the lit picture (drops.frag). They give light too
 * (s3d_fx_light). */
#include <math.h>
#include <string.h>
#include "scene3d.h"

#define MAX_BITS 4000
#define MAX_FX_LIGHTS 12

typedef struct {
    float x, y, z, vx, vy, vz, fall, drag, size, floor, seed;
    short age, life;
    unsigned char ramp, ember;   /* ember: 1 thrown off a fire, 2 so light that the air carries it */
} bit;
static bit bits[MAX_BITS];
static int n_bits;
static float floor_;   /* how high the ground is where bits are thrown */
static struct { unsigned char fx, step; short wait; } was[CT_SCENE_MAX_OBJECTS];
static struct { float at[3], col[3], reach;  float paint, aim[3]; } glow[MAX_FX_LIGHTS];
static int n_glow;
static struct { float at[3], col[3], reach; int age, life; } flash[8];
static uint32_t on_map, rnd_ = 0x9E3779B9u;

/* From when it is born to when it goes out. */
static const unsigned char ramps[6][5][3] = {
    {{255, 250, 214}, {255, 222, 96}, {255, 146, 32}, {214, 60, 16}, {104, 20, 12}},      /* fire */
    {{255, 255, 255}, {255, 190, 226}, {238, 70, 140}, {110, 60, 214}, {44, 36, 132}},    /* night */
    {{255, 255, 240}, {255, 236, 140}, {248, 186, 48}, {200, 104, 24}, {92, 40, 12}},     /* gold */
    {{255, 255, 255}, {226, 240, 255}, {186, 214, 246}, {132, 170, 222}, {92, 124, 190}}, /* water */
    {{235, 250, 255}, {150, 215, 255}, {70, 150, 255}, {30, 70, 190}, {12, 24, 80}},      /* a blue fire */
    {{240, 255, 225}, {170, 255, 150}, {70, 220, 90}, {24, 120, 50}, {8, 44, 22}},        /* a green one */
};

enum { DROP = 6, SPRAY, MIST, RING };   /* (no color ramp: water, s3d_fx_drops) */
enum { K_DROP, K_CLOUD, K_RING, K_FIRE, K_SPARK, K_HALO, K_ORB, K_GATE, K_LAMP, K_PUFF };   /* drops.frag's */

/* What burns or glows this frame, one quad each, about its middle: upright
   ones stand, the rest face the camera. */
#define MAX_GLOWING 3000
static struct { float at[3], w, h, amt, seed, col[3], go[3]; unsigned char kind, upright; } glowing   /* upright 2: on the ground; go: where it flies */[MAX_GLOWING];
static int n_glowing;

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
    bits[n_bits++] = (bit){x, y, z, vx, vy, vz, fall, drag, size, floor_, rnd(), 0, (short)life, (unsigned char)ramp, 0};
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
    glow[n_glow].paint = 0;
    memset(glow[n_glow].aim, 0, sizeof glow[n_glow].aim);
    glow[n_glow++].reach = reach;
}

/* A gate's: it paints what it falls on, whatever color that is. */
static int gates;
static void add_gate_glow(float x, float y, float z, float amt, float reach)
{
    static const unsigned char blue[3] = {70, 150, 255};
    int k = n_glow;
    add_glow(x, y, z, blue, amt, reach);
    if (n_glow > k)
        glow[k].paint = 1;
    gates++;
}
int s3d_fx_gates(void) { return gates; }
float s3d_fx_paint(int k) { return k >= 0 && k < n_glow ? glow[k].paint : 0; }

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

static void put(int kind, float x, float y, float z, float w, float h, float amt, float seed, const float *col, int upright)
{
    if (n_glowing == MAX_GLOWING || amt <= 0.004f)
        return;
    glowing[n_glowing].at[0] = x;
    glowing[n_glowing].at[1] = y;
    glowing[n_glowing].at[2] = z;
    glowing[n_glowing].w = w;
    glowing[n_glowing].h = h;
    glowing[n_glowing].amt = amt;
    glowing[n_glowing].seed = seed;
    memcpy(glowing[n_glowing].col, col, sizeof glowing[n_glowing].col);
    memset(glowing[n_glowing].go, 0, sizeof glowing[n_glowing].go);
    glowing[n_glowing].kind = (unsigned char)kind;
    glowing[n_glowing++].upright = (unsigned char)upright;
}

/* The air: a breeze that comes and goes, and turns over in little eddies
   (px a frame). Out of doors there is more of it. */
static float clock_, airy = 0.4f;
static void wind(float x, float y, float z, float seed, float v[3])
{
    float t = clock_, gust = 0.55f + 0.3f * sinf(0.43f * t + 0.006f * x) + 0.25f * sinf(1.07f * t + 0.011f * z + 1.3f);
    v[0] = airy * (0.42f * gust + 0.16f * sinf(1.9f * t + 0.07f * y + 6.3f * seed) + 0.09f * sinf(4.3f * t + 0.13f * z + 11 * seed));
    v[1] = 0.17f + airy * 0.13f * sinf(1.5f * t + 0.05f * x + 9 * seed);
    v[2] = airy * (0.10f * sinf(0.9f * t + 0.05f * x) + 0.13f * sinf(2.3f * t + 0.08f * y + 17 * seed));
}

/* What a fire w x h throws off: now and then it cracks, and a few sparks jump
   out, fall as they cool and lie glowing; the light ones go up with the
   smoke and away on the wind. hue: 0 warm, 1 blue, 2 green. */
static void embers(float x, float y, float z, float w, float h, float ground, float on, int hue)
{
    float size = w * h / 400;
    size = (size > 1.6f ? 1.6f : size) * on;
    if (size < 0.08f || n_bits > MAX_BITS - 800)
        return;
    int ramp = hue ? 3 + hue : 0;
    floor_ = ground;
    /* Each fire has its own quiet spells and livelier ones, never in step. */
    float t = clock_ + 13.7f * x + 7.3f * z, stir = 0.5f + 0.27f * sinf(0.37f * t) + 0.23f * sinf(0.83f * t + 1.9f);
    size *= 2.4f * stir * stir * stir;
    if (rnd() < 0.0035f * size) {
        float r = rnd();
        for (int k = 1 + (int)(4.6f * r * r * r + 0.5f * rnd()); k > 0; k--) {   /* mostly one, now and then a few */
            float a = 6.2832f * rnd(), v = 0.12f + 0.8f * rnd() * rnd();
            throw_bit(x + 0.3f * w * (rnd() - 0.5f), y + (0.15f + 0.25f * rnd()) * h, z + 2 * rnd(), v * cosf(a), 0.45f + 1.05f * rnd(),
                      0.25f + 0.6f * v * sinf(a), 0.034f, 0.992f, 0.34f + 0.3f * rnd(), 55 + (int)(120 * rnd()), ramp);
            bits[n_bits - 1].ember = 1;
        }
    }
    if (rnd() < 0.0085f * size) {
        throw_bit(x + 0.5f * w * (rnd() - 0.5f), y + (0.35f + 0.5f * rnd()) * h, z + 3 * (rnd() - 0.3f), 0.2f * (rnd() - 0.5f),
                  0.35f + 0.3f * rnd(), 0.15f * (rnd() - 0.5f), 0, 1, 0.2f + 0.3f * rnd() * rnd(), 90 + (int)(230 * rnd()), ramp);
        bits[n_bits - 1].ember = 2;
    }
}

/* A fire w x h on its foot, and the glow in the air about it. */
static void fire(float x, float y, float z, float w, float h, float on, float seed, const float *col)
{
    float r = 0.75f * w + 0.45f * h + 5;
    put(K_HALO, x, y + 0.42f * h, z + 1, r, r, (w < 7 ? 0.14f : 0.26f) * on, seed, col, 0);
    put(K_FIRE, x, y + 0.5f * h - 0.5f, z, 0.62f * w + 0.6f, 0.58f * h, on, seed, col, 1);
}

void s3d_fx_flame(const s3d_flame *f, float on, float stretch)
{
    if (!f->there || on <= 0)
        return;
    if (f->kind == CT_LAMP_GLOW) {
        float r = 0.5f * (f->w > f->h ? f->w : f->h);
        if (r < 8)   /* (a big one's picture is better than a blot) */
            put(K_LAMP, f->at[0], f->at[1], f->at[2] + 1.5f, 0.5f * f->w + 1.2f, 0.5f * f->h + 1.2f, on, f->seed, f->col, 0);
        put(K_HALO, f->at[0], f->at[1], f->at[2] + 2, 2.2f * r + 5, 2.2f * r + 5, 0.32f * on, f->seed, f->col, 0);
        return;
    }
    int small = f->w < 7 && f->h < 10;
    if (!small)
        embers(f->at[0], f->at[1], f->at[2] + 3, f->w, f->h * stretch, f->ground, on,
               f->col[2] > f->col[0] + 0.15f && f->col[2] >= f->col[1] ? 1 : f->col[1] > f->col[0] + 0.15f ? 2 : 0);
    fire(f->at[0], f->at[1], f->at[2] + (small ? 1.0f : 3.0f), f->w < 3 ? 3 : f->w, (f->h < 5 ? 5 : f->h * 1.12f) * stretch, on, f->seed, f->col);
}

void s3d_fx_begin(const ct_scene *s)
{
    n_glow = n_glowing = gates = 0;
    clock_ += 1.0f / 60;
    clock_ = clock_ > 3000 ? 0 : clock_;
    airy = s->sky ? 1.0f : 0.4f;
    if (s->map_id != on_map) {
        on_map = s->map_id;
        n_bits = 0;
        memset(was, 0, sizeof was);
        memset(flash, 0, sizeof flash);
    }
}

int s3d_fx_object(const ct_scene *s, int k, float z, float y, float stretch)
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
    switch (o->fx) {
    case CT_FX_ORB:   /* a time gate, waiting */
        put(K_HALO, x, y + 11, z + 1, 26, 26, 0.4f, 0, (const float[3]){0.3f, 0.6f, 1.0f}, 0);
        put(K_ORB, x, y + 11, z + 1, 9.5f, 9.5f, 1, 0, (const float[3]){1, 1, 1}, 0);
        add_gate_glow(x, y + 14, z + 6, 0.8f, 84);
        return 1;
    case CT_FX_GATE: {   /* its upper half has all of it, as far as it is open */
        float open = (float)(s->iris < 31 ? s->iris : 31);
        if (open < 2)
            return 1;
        put(K_HALO, x, y + 33, z + 8, 1.9f * open, 1.9f * open, 0.45f * open / 31, 0, (const float[3]){0.3f, 0.6f, 1.0f}, 0);
        put(K_GATE, x, y + 33, z + 8, open, open, 1, 0, (const float[3]){1, 1, 1}, 0);
        add_gate_glow(x, y + 33, z + 18, 1.25f * open / 31, 50 + 4.0f * open);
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
        fire(x, y, z, (float)w, (float)h * stretch, 1, (float)(k & 15) * 0.73f, (const float[3]){1.0f, 0.62f, 0.2f});
        add_glow(x, y + 0.45f * (float)h, z + 5, ramps[0][2], big ? 1.0f : 0.6f, big ? 120 : 64);
        embers(x, y, z, (float)w, (float)h, y, 1, 0);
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
                          0.7f * v * sinf(a), 0.11f, 0.995f, 0.5f + 0.6f * rnd(), 60, DROP);
            }
            was[k].wait = 12;
        }
        return 1;
    case CT_FX_SPARKS:
        if (fresh) {   /* low and wide off the floor, and they spring up again */
            for (int j = 0; j < 44; j++) {
                float a = (float)j * 2.39996f, v = 0.7f + 1.5f * rnd();
                throw_bit(x + 5 * cosf(a), y + 2, z + 4 + 2 * sinf(a), v * cosf(a), 0.5f + 1.5f * rnd() * rnd(), 0.7f * v * sinf(a),
                          0.075f, 0.985f, 0.8f + 0.6f * rnd(), 24 + (int)(26 * rnd()), j % 3 ? 2 : 0);
            }
            add_flash(x, y + 6, z + 8, ramps[2][1], 100, 12);
            was[k].wait = 20;
        }
        return 0;
    default:
        return 0;
    }
}

/* The foot of a fall, 8 px of it from x: drops thrown up and forward, that
   fall back; the spray they come out of; mist that rolls out; and rings
   over the water. */
void s3d_fx_spray(float x, float y, float z, float high)
{
    floor_ = y - 1.5f;   /* (it goes back into the water) */
    float amt = high > 64 ? 1.0f : 0.3f + 0.7f * high / 64;
    if (n_bits > MAX_BITS - 600)
        return;
    if (rnd() < 0.55f * amt) {
        float hard = rnd();
        throw_bit(x + 8 * rnd(), y + 0.5f, z + 3 * rnd(), 0.8f * (rnd() - 0.5f), amt * (0.45f + 1.45f * hard * hard),
                  0.08f + 0.5f * rnd(), 0.06f, 0.99f, 0.32f + 0.45f * rnd() * rnd(), 60, DROP);
    }
    if (rnd() < 0.10f * amt)
        throw_bit(x + 8 * rnd(), y + 1, z + 1 + 3 * rnd(), 0.3f * (rnd() - 0.5f), amt * (0.25f + 0.3f * rnd()),
                  0.08f + 0.2f * rnd(), 0.004f, 0.965f, amt * (3.5f + 4.5f * rnd()), 40 + (int)(30 * rnd()), SPRAY);
    if (rnd() < 0.022f * amt)
        throw_bit(x + 8 * rnd(), y + 5, z + 4 + 6 * rnd(), 0.14f * (rnd() - 0.5f), 0.05f + 0.07f * rnd(),
                  0.05f + 0.10f * rnd(), 0, 1, amt * (11 + 9 * rnd()), 110 + (int)(60 * rnd()), MIST);
    if (rnd() < 0.03f * amt)
        throw_bit(x + 8 * rnd(), y + 0.25f, z + 5 + 14 * rnd(), 0, 0, 0.06f, 0, 1, 4 + 5 * rnd(), 60 + (int)(30 * rnd()), RING);
}

void s3d_fx_land(float x, float y, float z, float half)
{
    static const unsigned char hot[3] = {255, 196, 120};
    floor_ = y;
    for (int k = 0; k < 46; k++) {   /* dust rolls out along the floor, all round */
        float a = 6.28319f * ((float)k + rnd()) / 46, c = cosf(a), s = sinf(a), v = 0.9f + 1.1f * rnd();
        throw_bit(x + 0.55f * half * c, y + 2 + 3 * rnd(), z + 0.35f * half * s, v * c, 0.10f + 0.25f * rnd(), 0.7f * v * s,
                  0.002f, 0.955f, 6 + 7 * rnd(), 50 + (int)(40 * rnd()), k % 3 ? SPRAY : MIST);
    }
    for (int k = 0; k < 70; k++) {   /* metal on metal */
        float a = 6.28319f * rnd(), v = 0.8f + 2.4f * rnd();
        throw_bit(x + 0.3f * half * cosf(a), y + 1, z + 4 * sinf(a), v * cosf(a), 0.7f + 2.1f * rnd(), 0.7f * v * sinf(a),
                  0.075f, 0.985f, 0.5f + 0.5f * rnd(), 34 + (int)(30 * rnd()), rnd() < 0.5f ? 0 : 2);
    }
    add_flash(x, y + 14, z + 12, hot, 230, 26);
}

static void drop_quad(s3d_drop *q, const bit *b, const float *a, const float *c, float amt, float size, int kind)
{
    static const signed char at[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    for (int k = 0; k < 6; k++) {
        float u = at[k][0], v = at[k][1];
        q[k] = (s3d_drop){b->x + u * a[0] + v * c[0], b->y + u * a[1] + v * c[1], b->z + u * a[2] + v * c[2],
                          u, v, amt, size, b->seed, (float)kind, 1, 1, 1};
    }
}

const s3d_drop *s3d_fx_drops(const float right[3], const float up[3], int *n)
{
    static s3d_drop q[6 * (MAX_BITS + MAX_GLOWING)];
    int m = 0;
    /* rings on the water, then what is soft, then the drops */
    for (int kind = RING; kind >= DROP; kind--)
        for (int k = 0; k < n_bits; k++) {
            const bit *b = &bits[k];
            if (b->ramp != kind)
                continue;
            float t = (float)b->age / (float)b->life, a[3], c[3];
            if (kind == RING) {
                float r = b->size * (0.25f + 0.95f * sqrtf(t));
                const float A[3] = {r, 0, 0}, C[3] = {0, 0, -r};
                drop_quad(q + 6 * m++, b, A, C, 0.5f * (1 - t), r, 2);
                continue;
            }
            if (kind != DROP) {
                float r = b->size * (kind == MIST ? 0.7f + 0.6f * t : 0.55f + 0.95f * t);
                for (int i = 0; i < 3; i++)
                    a[i] = r * right[i], c[i] = r * up[i];
                float in_ = t < 0.18f ? t / 0.18f : 1.0f - (t - 0.18f) / 0.82f;
                drop_quad(q + 6 * m++, b, a, c, (kind == MIST ? 0.15f : 0.34f) * in_, r, 1);
                continue;
            }
            /* drawn out the way it flies */
            const float v[3] = {b->vx, b->vy, b->vz};
            float x = 0, y = 0;
            for (int i = 0; i < 3; i++)
                x += v[i] * right[i], y += v[i] * up[i];
            float s = sqrtf(x * x + y * y), dx = s > 0.02f ? x / s : 0, dy = s > 0.02f ? y / s : 1;
            float r = b->size, l = r + 0.9f * s;
            for (int i = 0; i < 3; i++) {
                c[i] = l * (dx * right[i] + dy * up[i]);
                a[i] = r * (dy * right[i] - dx * up[i]);
            }
            drop_quad(q + 6 * m++, b, a, c, 0.85f * (t > 0.8f ? (1 - t) / 0.2f : 1.0f), r, 0);
        }
    /* then what glows: what covers what is behind it before what only adds to it */
    for (int adds = 0; adds < 2; adds++)
        for (int k = 0; k < n_glowing; k++) {
            int kind = glowing[k].kind;
            if ((kind == K_SPARK || kind == K_HALO) != adds)
                continue;
            float a[3], c[3];
            for (int i = 0; i < 3; i++) {
                a[i] = glowing[k].w * right[i];
                c[i] = glowing[k].h * (glowing[k].upright ? i == 1 : up[i]);
            }
            if (glowing[k].upright == 2)
                c[1] = 0, c[2] = -glowing[k].h;
            if (kind == K_FIRE) {   /* it gives with the wind */
                float v[3];
                wind(glowing[k].at[0], 0, glowing[k].at[2], 0, v);
                c[0] += 0.35f * v[0] * glowing[k].h;
            }
            const float *go = glowing[k].go;
            float sx = 0, sy = 0;
            for (int i = 0; i < 3; i++)
                sx += go[i] * right[i], sy += go[i] * up[i];
            float fast = sqrtf(sx * sx + sy * sy);
            if (fast > 0.02f)   /* drawn out the way it flies */
                for (int i = 0; i < 3; i++) {
                    c[i] = (glowing[k].h + 0.9f * fast) * (sx * right[i] + sy * up[i]) / fast;
                    a[i] = glowing[k].w * (sy * right[i] - sx * up[i]) / fast;
                }
            const bit at = {.x = glowing[k].at[0], .y = glowing[k].at[1], .z = glowing[k].at[2], .seed = glowing[k].seed};
            drop_quad(q + 6 * m, &at, a, c, glowing[k].amt, glowing[k].h / glowing[k].w, kind);
            for (int j = 0; j < 6; j++) {
                q[6 * m + j].r = glowing[k].col[0];
                q[6 * m + j].g = glowing[k].col[1];
                q[6 * m + j].b = glowing[k].col[2];
            }
            m++;
        }
    *n = 6 * m;
    return q;
}

/* An attack's own light, eased: its pictures come and go every few frames. */
static struct { float at[3], col[3], reach, amt, want; } shine[8];

void s3d_fx_gaze(int k, float x, float y, float z, float dx, float dz, const float col[3], float amt)
{
    static float was[64][2];   /* (a head turns, it doesn't jump) */
    float *w = was[k & 63], d = sqrtf(dx * dx + dz * dz);
    unsigned char c[3];
    if (d > 0.01f)
        w[0] += 0.30f * (dx / d - w[0]), w[1] += 0.30f * (dz / d - w[1]);
    else
        w[0] *= 0.7f, w[1] *= 0.7f;
    float l = sqrtf(w[0] * w[0] + w[1] * w[1]);
    if (l < 0.2f)
        return;
    for (int i = 0; i < 3; i++)
        c[i] = (unsigned char)(255 * col[i]);
    int n = n_glow;
    add_glow(x + 5 * w[0] / l, y, z + 5 * w[1] / l, c, amt * (1 + 0.033f * sinf(2.3f * clock_)), 85);
    if (n_glow == n)
        return;
    glow[n].aim[0] = 0.72f * w[0] / l, glow[n].aim[1] = -0.694f, glow[n].aim[2] = 0.72f * w[1] / l;
}
int s3d_fx_aim(int k, float dir[3])
{
    if (k < 0 || k >= n_glow || (glow[k].aim[0] == 0 && glow[k].aim[2] == 0))
        return 0;
    memcpy(dir, glow[k].aim, sizeof glow[k].aim);
    return 1;
}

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

void s3d_fx_end(void)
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
        if (b->ember) {
            float v[3];
            wind(b->x, b->y, b->z, b->seed, v);
            float e = b->ember == 2 ? 0.035f : 0.006f;
            b->vx += (v[0] - b->vx) * e;
            b->vz += (v[2] - b->vz) * e;
            if (b->ember == 2)
                b->vy += (v[1] - b->vy) * e;
        }
        b->x += b->vx;
        b->y += b->vy;
        b->z += b->vz;
        b->vx *= b->drag;
        b->vy = b->vy * b->drag - b->fall;
        b->vz *= b->drag;
        if (b->ramp == DROP && b->y < b->floor && b->vy < 0) {   /* back in the water */
            *b = bits[--n_bits];
            k--;
            continue;
        }
        if (b->ramp < DROP && b->y < b->floor + 0.6f && b->vy < 0) {   /* on the floor: a small hop, then still */
            b->y = b->floor + 0.6f;
            b->vy *= -0.3f;
            b->vx *= 0.6f;
            b->vz *= 0.6f;
        }
        if (b->ramp >= DROP)
            continue;
        float t = (float)b->age / (float)b->life, q = t * 3.99f, col[3];   /* its color runs down the ramp */
        for (int i = 0; i < 3; i++) {
            const unsigned char *c = &ramps[b->ramp][(int)q][i];
            col[i] = ((float)c[0] + ((float)c[3] - (float)c[0]) * (q - floorf(q))) / 255.0f;
        }
        if (b->ember) {   /* itself, the little glow about it, and its light on the ground */
            float beat = 0.86f + 0.14f * sinf(17 * t * (1 + b->seed) + 50 * b->seed), lit = (t > 0.55f ? (1 - t) / 0.45f : 1.0f) * beat;
            float in_ = b->age < 8 ? (float)b->age / 8 : 1.0f, high = b->y - b->floor, r = 1.0f + 1.3f * b->size;
            put(K_SPARK, b->x, b->y, b->z, r, r, 1.15f * lit * in_, b->seed, col, 0);
            glowing[n_glowing - (n_glowing > 0)].go[0] = b->vx, glowing[n_glowing - (n_glowing > 0)].go[1] = b->vy;
            glowing[n_glowing - (n_glowing > 0)].go[2] = b->vz;
            put(K_HALO, b->x, b->y, b->z + 0.5f, 4 + 6 * b->size, 4 + 6 * b->size, 0.20f * lit * in_, b->seed, col, 0);
            if (high > -1 && high < 14)
                put(K_HALO, b->x, b->floor + 0.4f, b->z, 5 + 0.5f * high, 5 + 0.5f * high, 0.55f * lit * in_ * (1 - high / 14) * (1 - high / 14), b->seed, col, 2);
            continue;
        }
        float out = t > 0.6f ? (1 - t) / 0.4f : 1.0f;
        out *= b->age < 10 ? 0.12f + 0.088f * (float)b->age : 1.0f;   /* (still all in one place) */
        if (b->size > 2.6f && b->ramp == 0)   /* a ball of fire, that opens as it goes */
            put(K_PUFF, b->x, b->y, b->z, b->size * (1.3f + 1.2f * t), b->size * (1.3f + 1.2f * t), 0.5f * out, b->seed, col, 0);
        else
            put(K_SPARK, b->x, b->y, b->z, 1.0f + 1.5f * b->size, 1.0f + 1.5f * b->size, out * (0.8f + 0.2f * sinf(40 * t + 50 * b->seed)), b->seed, col, 0);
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
