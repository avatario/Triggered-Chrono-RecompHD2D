/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_bolt.h. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "scene3d_bolt.h"

enum { MAX_POINTS = 65, MAX_ARCS = 7, MAX_BITS = 260, MAX_FIRES = 6, MAX_TRIS = 3200,
       K_SPARK = 4, K_HALO = 5, K_BOLT = 41, K_BLAST = 42 };
typedef struct { float a[3], b[3], arch, t, life, r; uint32_t form; } arc;
enum { SPARK, EMBER, BLAST };
typedef struct { float x[3], v[3], size, t, life, seed; int what; } bit;
typedef struct { float x[3], t; int sx, sy, on; } fire_;   /* an explosion: since when, where on the screen */

static arc arcs[MAX_ARCS];
static bit bits[MAX_BITS];
static int next_bit;
static fire_ fires[MAX_FIRES];
static float flash, flash_hot, body[2][3], floor_, foot_z;   /* hot: how much of it is fire's */
static int striking, frame_;
static uint32_t map_, rnd_ = 0x2F6E2B1u;
static const float blue[3] = {0.45f, 0.70f, 1.0f}, warm[3] = {1.0f, 0.55f, 0.18f};
static s3d_drop out_[3 * MAX_TRIS];
static int n_tris;

static float roll(uint32_t *r)
{
    *r ^= *r << 13;
    *r ^= *r >> 17;
    *r ^= *r << 5;
    return (float)(*r >> 8) / 16777216.0f;
}
static float rnd(void) { return roll(&rnd_); }

static void throw_(int what, const float x[3], float out, float up, float size, float life)
{
    bit *q = &bits[next_bit++ % MAX_BITS];
    float way = 6.28319f * rnd();
    *q = (bit){.x = {x[0], x[1], x[2]}, .v = {out * cosf(way), up, 0.6f * out * sinf(way)}, .size = size, .life = life, .seed = rnd(), .what = what};
}

/* One more stroke: from somewhere on the machine, over, and down to the bridge. */
static void new_arc(arc *q)
{
    float u = rnd(), v = rnd(), out = (rnd() < 0.62f ? 1.0f : -1.0f) * (26 + 62 * rnd());
    *q = (arc){.life = 0.07f + 0.13f * rnd(), .arch = 8 + 24 * rnd(), .r = 1.9f + 1.5f * rnd(), .form = rnd_ | 1};
    for (int i = 0; i < 3; i++)
        q->a[i] = body[0][i] + (i == 1 ? v : u) * (body[1][i] - body[0][i]);
    q->b[0] = q->a[0] + out, q->b[1] = floor_ + 1, q->b[2] = foot_z + 9 * (rnd() - 0.4f);
    for (int k = 0; k < 4; k++)
        throw_(SPARK, q->b, 12 + 45 * rnd(), 20 + 60 * rnd(), 0.6f + 0.8f * rnd(), 0.25f + 0.4f * rnd());
    if (rnd() < 0.4f && flash < 0.3f)
        flash = 0.22f + 0.2f * rnd(), flash_hot = 0;
}

static void blow(const float x[3])
{
    flash = 0.55f, flash_hot = 1;
    for (int k = 0; k < 24; k++)
        throw_(BLAST, (const float[3]){x[0] + 9 * (rnd() - 0.5f), x[1] + 9 * (rnd() - 0.5f), x[2] + 4 * rnd()}, 8 + 30 * rnd(), 6 + 34 * rnd(), 7 + 9 * rnd(), 0.45f + 0.65f * rnd());
    for (int k = 0; k < 34; k++)
        throw_(EMBER, x, 25 + 95 * rnd(), 20 + 105 * rnd(), 0.6f + 1.1f * rnd(), 0.5f + 0.9f * rnd());
}

void s3d_bolt_step(const ct_scene *s, const s3d_view *v, float stretch)
{
    const float dt = 1.0f / 60;
    if (s->map_id != map_) {
        memset(arcs, 0, sizeof arcs);
        memset(bits, 0, sizeof bits);
        memset(fires, 0, sizeof fires);
        flash = 0, striking = 0;
    }
    map_ = s->map_id;
    frame_++;
    flash *= 0.86f;
    striking -= striking > 0;
    for (int k = 0; k < MAX_FIRES; k++)
        fires[k].t += dt, fires[k].on -= fires[k].on > 0;
    for (int k = 0; k < s->n_effects; k++) {
        int kind = s->effect[k].kind, who = s->effect[k].who;
        if ((kind != CT_EFFECT_BOLTS && kind != CT_EFFECT_BURST) || who >= s->n_objects)
            continue;
        const ct_scene_object *o = &s->object[who];
        float g = s3d_ground(s, who), foot = (float)(o->y - s->camera_y), z = (float)o->y + g + 6;
        float at[3] = {(float)o->x, g, (float)o->y + g};
        floor_ = g, foot_z = z;
        if (kind == CT_EFFECT_BOLTS) {
            int x0 = 999, x1 = -999, y0 = 999;
            for (int j = 0; j < o->n_pieces && s->oam; j++) {
                int e = o->piece[j] & 127, x = (int)(s->oam[2 * e] & 0xFF), y = (int)(s->oam[2 * e] >> 8);
                x0 = x < x0 ? x : x0, x1 = x + 16 > x1 ? x + 16 : x1, y0 = y < y0 ? y : y0;
            }
            if (x1 <= x0)
                continue;
            float w = (float)(x1 - x0), h = foot - (float)y0;
            for (int i = 0; i < 2; i++)
                s3d_sprite_place(v, stretch, at, (i ? (float)x1 - 0.18f * w : (float)x0 + 0.25f * w) + (float)s->camera_x - at[0], (i ? 0.62f : 0.22f) * h, 6, body[i]);
            striking = 4;
            continue;
        }
        float x[3];
        s3d_sprite_place(v, stretch, at, (float)(s->camera_x + s->effect[k].x) - at[0], foot - (float)s->effect[k].y, 8, x);
        int is = -1, old = 0;
        for (int j = 0; j < MAX_FIRES; j++) {
            if (fires[j].on && abs(fires[j].sx - s->effect[k].x) + abs(fires[j].sy - s->effect[k].y) < 10)
                is = j;
            if (!fires[j].on && (fires[old].on || fires[j].t > fires[old].t))
                old = j;
        }
        if (is < 0) {
            is = old;
            fires[is] = (fire_){.sx = s->effect[k].x, .sy = s->effect[k].y};
            memcpy(fires[is].x, x, sizeof x);
            blow(x);
        }
        fires[is].on = 6;
        if (rnd() < 0.45f)      /* it goes on burning */
            throw_(BLAST, (const float[3]){x[0] + 14 * (rnd() - 0.5f), x[1] + 8 * (rnd() - 0.6f), x[2]}, 5, 16 + 22 * rnd(), 5 + 7 * rnd(), 0.4f + 0.5f * rnd());
        if (rnd() < 0.3f)
            throw_(EMBER, x, 10 + 40 * rnd(), 30 + 60 * rnd(), 0.5f + 0.8f * rnd(), 0.6f + 0.8f * rnd());
    }
    for (int k = 0; k < MAX_ARCS; k++) {
        arc *q = &arcs[k];
        if (q->t < q->life) {
            q->t += dt;
            if (frame_ % 3 == k % 3)
                q->form = q->form * 1664525u + 1013904223u;
        } else if (striking && rnd() < 0.09f)
            new_arc(q);
    }
    for (int k = 0; k < MAX_BITS; k++) {
        bit *q = &bits[k];
        if (q->t >= q->life)
            continue;
        q->t += dt;
        float slow = q->what == BLAST ? 0.93f : 0.985f;
        q->v[1] += (q->what == BLAST ? 26.0f : q->what == EMBER ? -95.0f : -190.0f) * dt;
        for (int i = 0; i < 3; i++)
            q->x[i] += q->v[i] * dt, q->v[i] *= slow;
        if (q->what != BLAST && q->x[1] < floor_ + 0.8f && q->v[1] < 0)
            q->x[1] = floor_ + 0.8f, q->v[1] *= -0.35f, q->v[0] *= 0.6f;
    }
}

int s3d_bolt_light(int k, float at[3], float col[3], float *amt, float *reach)
{
    /* (the newest strokes', each where it strikes; then the fires') */
    for (int j = 0; j < MAX_ARCS; j++) {
        const arc *q = &arcs[j];
        if (q->t >= q->life || k--)
            continue;
        for (int i = 0; i < 3; i++)
            at[i] = q->b[i];
        at[1] += 7, at[2] += 6;
        memcpy(col, blue, sizeof blue);
        *amt = 0.40f + 0.30f * (float)(q->form >> 24 & 3) / 3;
        *reach = 75;
        return 1;
    }
    for (int j = 0; j < MAX_FIRES; j++) {
        const fire_ *q = &fires[j];
        float on = 1.5f * expf(-4.5f * q->t) + (q->on ? 0.45f + 0.1f * sinf(31 * q->t + (float)j) : 0);
        if (on < 0.02f || !q->x[2] || k--)
            continue;
        for (int i = 0; i < 3; i++)
            at[i] = q->x[i];
        at[2] += 12;
        memcpy(col, warm, sizeof warm);
        *amt = on;
        *reach = 130;
        return 1;
    }
    return 0;
}

float s3d_bolt_flash(float from[3], float col[3])
{
    from[0] = 0.42f, from[1] = 0.74f, from[2] = 0.52f;
    for (int i = 0; i < 3; i++)
        col[i] = flash_hot * warm[i] + (1 - flash_hot) * (const float[3]){0.62f, 0.78f, 1.02f}[i];
    return flash > 0.02f ? flash : 0;
}

/* ---- drawing ---- */
static void side(const s3d_view *v, const float *d, float *s)
{
    s[0] = d[1] * v->fwd[2] - d[2] * v->fwd[1], s[1] = d[2] * v->fwd[0] - d[0] * v->fwd[2], s[2] = d[0] * v->fwd[1] - d[1] * v->fwd[0];
    float l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]) + 1e-4f;
    for (int i = 0; i < 3; i++)
        s[i] /= l;
}
/* A stroke from a to b, r wide with its glow, rough by so much of its length;
   forks: how many leave it. */
static void stroke(const s3d_view *v, const float *a, const float *b, float r, float rough, float amt, int depth, int forks, float arch, uint32_t *seed)
{
    float p[MAX_POINTS][3], l = 0;
    int n = 1 << depth;
    memcpy(p[0], a, 12), memcpy(p[n], b, 12);
    for (int i = 0; i < 3; i++)
        l += (b[i] - a[i]) * (b[i] - a[i]);
    l = sqrtf(l) * rough;
    for (int step = n; step > 1; step /= 2, l *= 0.54f)
        for (int k = step / 2; k < n; k += step)
            for (int i = 0; i < 3; i++)
                p[k][i] = 0.5f * (p[k - step / 2][i] + p[k + step / 2][i]) + l * (roll(seed) - 0.5f) * (i == 1 ? 0.5f : 1.0f);
    for (int k = 1; k < n; k++)
        p[k][1] += arch * 4 * (float)k * (float)(n - k) / (float)(n * n);
    float s[MAX_POINTS][3];
    for (int k = 0; k <= n; k++) {      /* (mitred: one side for both pieces that meet) */
        const float *from = p[k ? k - 1 : 0], *to = p[k < n ? k + 1 : n];
        side(v, (const float[3]){to[0] - from[0], to[1] - from[1], to[2] - from[2]}, s[k]);
    }
    for (int k = 0; k < n && n_tris + 2 <= MAX_TRIS; k++) {
        static const signed char q[6][2] = {{0, -1}, {0, 1}, {1, -1}, {1, -1}, {0, 1}, {1, 1}};
        for (int c = 0; c < 6; c++) {
            int e = k + q[c][0];
            float u = q[c][1], thin = forks ? 1 : 1 - 0.8f * (float)e / (float)n;
            out_[3 * n_tris + c] = (s3d_drop){p[e][0] + r * thin * u * s[e][0], p[e][1] + r * thin * u * s[e][1], p[e][2] + r * thin * u * s[e][2],
                                              u, (float)e / (float)n, amt, r, 0, K_BOLT, blue[0], blue[1], blue[2]};
        }
        n_tris += 2;
    }
    for (int f = 0; f < forks; f++) {
        int k = 2 + (int)(roll(seed) * (float)(n - 4));
        float len = (0.16f + 0.26f * roll(seed)), end[3], out = (roll(seed) - 0.5f) * 2.2f, deep = (roll(seed) - 0.5f) * 1.4f;
        float way = 0;
        for (int i = 0; i < 3; i++)
            way += (b[i] - a[i]) * (b[i] - a[i]);
        way = sqrtf(way) * len;
        end[0] = p[k][0] + out * way, end[1] = p[k][1] - 0.75f * way, end[2] = p[k][2] + deep * way;
        stroke(v, p[k], end, 0.55f * r, 0.9f * rough, 0.6f * amt, 3, 0, 0, seed);
    }
}
static void spot(const s3d_view *v, int kind, const float x[3], float r, float amt, float seed, const float *col)
{
    static const signed char q[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    if (n_tris + 2 > MAX_TRIS || amt < 0.01f)
        return;
    for (int k = 0; k < 6; k++) {
        float a = q[k][0], b = q[k][1];
        out_[3 * n_tris + k] = (s3d_drop){x[0] + r * (a * v->right[0] + b * v->up[0]), x[1] + r * (a * v->right[1] + b * v->up[1]),
                                          x[2] + r * (a * v->right[2] + b * v->up[2]), a, b, amt, r, seed, (float)kind, col[0], col[1], col[2]};
    }
    n_tris += 2;
}

const s3d_drop *s3d_bolt_draw(const s3d_view *v, int *n)
{
    n_tris = 0;
    for (int k = 0; k < MAX_BITS; k++) {        /* (the fire behind what flies out of it) */
        const bit *q = &bits[k];
        float u = q->life > 0 ? q->t / q->life : 1;
        if (u < 1 && q->what == BLAST)
            spot(v, K_BLAST, q->x, q->size * (0.55f + 1.15f * sqrtf(u)), u < 0.06f ? u / 0.06f : 1, q->seed, (const float[3]){u, 0, 0});
    }
    for (int k = 0; k < MAX_FIRES; k++)
        if (fires[k].t < 1 && fires[k].x[2]) {
            spot(v, K_HALO, fires[k].x, 50, 0.42f * expf(-4 * fires[k].t), 0.3f, warm);
        }
    for (int k = 0; k < MAX_ARCS; k++) {
        const arc *q = &arcs[k];
        uint32_t seed = q->form | 1;
        if (q->t >= q->life)
            continue;
        for (int i = 0; i < 6; i++)
            roll(&seed);
        float on = q->t > q->life - 0.04f ? 0.6f : 1;
        stroke(v, q->a, q->b, q->r, 0.34f, on, 5, 2, q->arch, &seed);
        for (int i = 0; i < 2; i++) {   /* and out over the planks */
            float way = (roll(&seed) - 0.5f) * 50, to[3] = {q->b[0] + way, q->b[1], q->b[2] + 8 * (roll(&seed) - 0.5f)};
            stroke(v, q->b, to, 0.5f * q->r, 0.4f, 0.8f * on, 3, 0, 2, &seed);
        }
        spot(v, K_HALO, q->b, 15, 0.30f * on, 0.3f, blue);
        spot(v, K_HALO, q->a, 9, 0.35f * on, 0.6f, blue);
    }
    for (int k = 0; k < MAX_BITS; k++) {
        const bit *q = &bits[k];
        float u = q->life > 0 ? q->t / q->life : 1;
        if (u >= 1 || q->what == BLAST)
            continue;
        const float *c = q->what == EMBER ? warm : blue;
        spot(v, K_SPARK, q->x, 1.5f * q->size, 1 - u * u, q->seed, c);
        spot(v, K_HALO, q->x, 4.5f * q->size, 0.16f * (1 - u), q->seed, c);
    }
    *n = 3 * n_tris;
    return out_;
}
