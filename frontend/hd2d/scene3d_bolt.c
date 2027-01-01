/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_bolt.h. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "scene3d_bolt.h"

enum { MAX_POINTS = 65, MAX_ARCS = 7, MAX_BITS = 260, MAX_FIRES = 6, MAX_TRIS = 7600,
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

/* ---- lightning a spell paints: its picture's thin lines, followed ---- */
enum { PW = 512, PH = 448, MAX_LINES = 120, MAX_KNOTS = 1400 };
typedef struct { float x, y, lit; } knot;       /* console px of the screen; how bright it is painted */
typedef struct { int from, n; float z; } line_;     /* z: (a place's own) how far to the front it plays */
static knot knots[MAX_KNOTS];
static line_ lines[MAX_LINES];
static int n_knots, n_lines, traced, was_traced, trace_flat, trace_field;   /* field: a place's own, on nobody */
static float trace_z;    /* the stroke's that is drawn: line_.z */
/* (flat: all round whose it is, on the ground) */
static float trace_at[3], trace_px[2], trace_col[3], trace_lit, trace_age;     /* who it is on, in the world and on the screen */
static float glow_at[3][3];

static int thin_lines(const uint32_t *px, int box[4])
{
    int n = 0, deep = 0;
    box[0] = PW, box[1] = PH, box[2] = box[3] = 0;
    for (int y = 1; y < PH - 1; y++)
        for (int x = 1; x < PW - 1; x++) {
            const uint32_t *p = &px[y * PW + x];
            if (!(*p >> 24))
                continue;
            n++;
            box[0] = x < box[0] ? x : box[0], box[1] = y < box[1] ? y : box[1];
            box[2] = x > box[2] ? x : box[2], box[3] = y > box[3] ? y : box[3];
            deep += p[-1] >> 24 && p[1] >> 24 && p[-PW] >> 24 && p[PW] >> 24 && p[-PW - 1] >> 24 && p[-PW + 1] >> 24 && p[PW - 1] >> 24 && p[PW + 1] >> 24;
        }
    return n > 90 && deep * 5 < n * 2 && (box[2] - box[0] > 24 || box[3] - box[1] > 24);
}
/* Down to lines one px wide (Zhang and Suen's way). */
static uint8_t bone[PH][PW];
static int around(int x, int y, int p[8])
{
    static const signed char d[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
    int n = 0;
    for (int k = 0; k < 8; k++)
        n += p[k] = bone[y + d[k][1]][x + d[k][0]] != 0;
    return n;
}
static void to_bones(const uint32_t *px, const int box[4])
{
    static int gone[PW * PH / 8];
    memset(bone, 0, sizeof bone);
    for (int y = box[1]; y <= box[3]; y++)     /* (a px wider: what is wound about it grows into one with it) */
        for (int x = box[0]; x <= box[2]; x++)
            for (int k = 0; px[y * PW + x] >> 24 && k < 9; k++)
                if (x + k % 3 > 1 && y + k / 3 > 1 && x + k % 3 < PW && y + k / 3 < PH)
                    bone[y + k / 3 - 1][x + k % 3 - 1] = 1;
    /* ... and the small holes in it are filled. */
    static int hole[PW * PH / 8];
    for (int y = box[1]; y <= box[3]; y++)
        for (int x = box[0]; x <= box[2]; x++) {
            if (bone[y][x])
                continue;
            int n = 0, out = 0;
            hole[n++] = y * PW + x, bone[y][x] = 3;
            for (int i = 0; i < n; i++) {
                static const signed char d[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
                for (int k = 0; k < 4; k++) {
                    int u = hole[i] % PW + d[k][0], v = hole[i] / PW + d[k][1];
                    if (u < box[0] || v < box[1] || u > box[2] || v > box[3])
                        out = 1;
                    else if (!bone[v][u]) {
                        if (n < (int)(sizeof hole / sizeof *hole))
                            hole[n++] = v * PW + u, bone[v][u] = 3;
                        else
                            out = 1;
                    }
                }
            }
            for (int i = 0; i < n && !out && n < 90; i++)
                bone[hole[i] / PW][hole[i] % PW] = 1;
        }
    for (int y = 1; y < PH - 1; y++)
        for (int x = 1; x < PW - 1; x++)
            bone[y][x] = bone[y][x] == 1 && x >= box[0] && y >= box[1] && x <= box[2] && y <= box[3];
    for (int turn = 0, still = 0; turn < 24 && still < 2; turn++) {
        int n = 0;
        for (int y = box[1]; y <= box[3]; y++)
            for (int x = box[0]; x <= box[2]; x++) {
                int p[8], in, steps = 0;
                if (!bone[y][x] || (in = around(x, y, p)) < 2 || in > 6)
                    continue;
                for (int k = 0; k < 8; k++)
                    steps += !p[k] && p[(k + 1) & 7];
                if (steps == 1 && (turn & 1 ? !(p[0] && p[2] && p[6]) && !(p[0] && p[4] && p[6]) : !(p[0] && p[2] && p[4]) && !(p[2] && p[4] && p[6])) &&
                    n < (int)(sizeof gone / sizeof *gone))
                    gone[n++] = y * PW + x;
            }
        for (int k = 0; k < n; k++)
            bone[gone[k] / PW][gone[k] % PW] = 0;
        still = n ? 0 : still + 1;
    }
}
static float px_lit(uint32_t c)
{
    return (float)((c >> 16 & 255) + (c >> 8 & 255) + (c & 255)) / 765.0f;
}
static float lit_about(const uint32_t *px, int x, int y)
{
    float most = 0;
    for (int j = -2; j <= 2; j++)
        for (int i = -2; i <= 2; i++)
            if (x + i >= 0 && y + j >= 0 && x + i < PW && y + j < PH)
                most = fmaxf(most, px_lit(px[(y + j) * PW + x + i]));
    return most;
}
/* From an end along a line to where nothing is left of it; what branches off is another. */
static void follow(const uint32_t *px, int x, int y)
{
    static const signed char d[8][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
    int from = n_knots, step = 0, x0 = x, y0 = y, lx = 0, ly = 0;
    /* (it begins on the line it branches off) */
    for (int k = 0; k < 8; k++)
        if (bone[y + d[k][1]][x + d[k][0]] == 2 && n_knots == from && n_knots < MAX_KNOTS)
            knots[n_knots++] = (knot){(float)(x + d[k][0]) + 0.5f, (float)(y + d[k][1]) + 0.5f, lit_about(px, x, y)};
    for (;; step++) {
        bone[y][x] = 2;
        if (step % 4 == 0 && n_knots < MAX_KNOTS)
            knots[n_knots++] = (knot){(float)x + 0.5f, (float)y + 0.5f, lit_about(px, x, y)};
        int best = -99, to = -1;
        for (int k = 0; k < 8; k++)
            if (bone[y + d[k][1]][x + d[k][0]] == 1) {
                int v = d[k][0] * lx + d[k][1] * ly;     /* straight on, if it can */
                if (v > best)
                    best = v, to = k;
            }
        if (to < 0)
            break;
        x += d[to][0], y += d[to][1];
        if (step % 3 == 2)
            lx = x - x0, ly = y - y0, x0 = x, y0 = y;
    }
    if (step % 4 && n_knots < MAX_KNOTS)
        knots[n_knots++] = (knot){(float)x + 0.5f, (float)y + 0.5f, lit_about(px, x, y)};
    if (step < 6 || n_knots - from < 2 || n_lines >= MAX_LINES)
        n_knots = from;
    else
        lines[n_lines++] = (line_){from, n_knots - from, 0};
}
int s3d_bolt_picture(const ct_scene *s, const uint32_t *px, int who, float ground)
{
    static uint32_t of;
    int box[4];
    was_traced = traced;
    traced = 0;
    trace_field = 0;
    if (!px || !thin_lines(px, box)) {
        of = 0;
        trace_age = was_traced ? 0 : trace_age;
        return 0;
    }
    int one = who >= 0 && who < s->n_objects;
    trace_px[0] = one ? (float)(s->object[who].x - (int)s->camera_x) : 128;
    trace_px[1] = one ? (float)(s->object[who].y - (int)s->camera_y) : 140;
    trace_at[0] = (float)s->camera_x + trace_px[0], trace_at[1] = ground, trace_at[2] = (float)s->camera_y + trace_px[1] + ground;
    uint32_t h = 2166136261u;
    for (int y = box[1]; y <= box[3]; y++)
        for (int x = box[0]; x <= box[2]; x++)
            if (px[y * PW + x])
                h = ((h ^ px[y * PW + x]) * 16777619u ^ (uint32_t)(y * PW + x)) * 16777619u;
    if (h != of) {
        of = h;
        /* its color, pure, and how bright it is (it fades as the spell goes) */
        float sum[3] = {0}, most = 0.01f, lit = 0;
        int n = 0;
        for (int y = box[1]; y <= box[3]; y++)
            for (int x = box[0]; x <= box[2]; x++) {
                uint32_t c = px[y * PW + x];
                if (!(c >> 24))
                    continue;
                for (int i = 0; i < 3; i++)
                    sum[i] += (float)(c >> (16 - 8 * i) & 255) / 255.0f;
                lit += px_lit(c), n++;
            }
        for (int i = 0; i < 3; i++)
            most = sum[i] > most ? sum[i] : most;
        for (int i = 0; i < 3; i++) {
            float c = sum[i] / most;
            trace_col[i] = c * c * (0.35f + 0.65f * c);
        }
        trace_lit = lit / (float)n;
        n_knots = n_lines = 0;
        float foot = trace_px[1] + PH / 4;
        trace_flat = (float)box[0] < trace_px[0] + PW / 4 - 50 && (float)box[2] > trace_px[0] + PW / 4 + 50 && (float)box[3] > foot + 20 && (float)box[1] < foot - 40;
        to_bones(px, box);
        for (int pass = 0; pass < 2; pass++)     /* from its ends; then what goes round */
            for (int y = box[1]; y <= box[3]; y++)
                for (int x = box[0]; x <= box[2]; x++) {
                    int p[8];
                    if (bone[y][x] == 1 && (pass || around(x, y, p) == 1))
                        follow(px, x, y);
                }
        for (int k = 0; k < n_knots; k++)
            knots[k].x -= (float)(PW / 4), knots[k].y -= (float)(PH / 4);
    }
    return traced = n_lines > 0;
}
int s3d_bolt_field(const ct_scene *s, const s3d_mesh *map)
{
    static uint32_t px[PW * PH];
    static int was[4];
    int box[4] = {999, 999, -999, -999}, n = 0;
    for (int k = 0; k < s->n_effects; k++) {
        if (s->effect[k].kind != CT_EFFECT_STROKES || s->effect[k].who >= s->n_objects)
            continue;
        if (!n++)
            memset(px, 0, sizeof px);
        const ct_scene_object *o = &s->object[s->effect[k].who];
        for (int j = 0; j < o->n_pieces; j++) {
            int e = o->piece[j] & 127;
            unsigned w0 = s->oam[2 * e], w1 = s->oam[2 * e + 1], hi = s->oam[0x100 + e / 8] >> (2 * (e % 8));
            int size = s->obj_size[hi >> 1 & 1], x = (int)(w0 & 0xFF) - (hi & 1 ? 256 : 0), y = (int)(w0 >> 8);
            y -= y >= 224 ? 256 : 0;
            for (int v = 0; v < size; v++)
                for (int u = 0; u < size; u++) {
                    int cx = w1 & 0x4000 ? size - 1 - u : u, cy = w1 & 0x8000 ? size - 1 - v : v, X = x + u + PW / 4, Y = y + v + PH / 4;
                    unsigned t = ((((w1 & 0xFF) >> 4) + (unsigned)(cy >> 3)) & 15) << 4 | ((w1 + (unsigned)(cx >> 3)) & 15);
                    unsigned a = s->obj_chr[w1 >> 8 & 1] + t * 16 + (unsigned)(cy & 7), sh = 7u - (unsigned)(cx & 7);
                    unsigned p = s->vram[a & 0x7FFF] >> sh, q = s->vram[(a + 8) & 0x7FFF] >> sh;
                    unsigned i = (p & 1) | (p >> 8 & 1) << 1 | (q & 1) << 2 | (q >> 8 & 1) << 3;
                    if (!i || X < 0 || Y < 0 || X >= PW || Y >= PH)
                        continue;
                    unsigned c = s->cgram[128 + (w1 >> 9 & 7) * 16 + i];
                    px[Y * PW + X] = 0xFF000000u | (c & 31) << 19 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 3;
                }
        }
        box[0] = s->effect[k].x < box[0] ? s->effect[k].x : box[0], box[1] = s->effect[k].y < box[1] ? s->effect[k].y : box[1];
        box[2] = s->effect[k].x2 > box[2] ? s->effect[k].x2 : box[2], box[3] = s->effect[k].y2 > box[3] ? s->effect[k].y2 : box[3];
    }
    if (!n || !s3d_bolt_picture(s, px, -1, 0))
        return 0;
    /* It plays over the front of what stands there; else upright over the floor. */
    if (abs(box[0] - was[0]) + abs(box[1] - was[1]) + abs(box[2] - was[2]) + abs(box[3] - was[3]) > 40)
        trace_age = 0;      /* (it has struck anew, elsewhere) */
    memcpy(was, box, sizeof was);
    trace_field = 1, trace_flat = 0;
    trace_px[0] = trace_px[1] = 0;
    trace_at[0] = (float)s->camera_x, trace_at[1] = 0, trace_at[2] = (float)s->camera_y;
    for (int j = 0; j < n_lines; j++) {
        lines[j].z = -1e9f;
        for (int k = 0; k < lines[j].n; k++) {
            const knot *w = &knots[lines[j].from + k];
            float at[3];
            if (s3d_find_point(map, trace_at[0] + w->x, trace_at[2] + w->y, at))
                lines[j].z = fmaxf(lines[j].z, at[2]);
            lines[j].z = fmaxf(lines[j].z, trace_at[2] + w->y);
        }
    }
    return 1;
}
/* A point of the picture in the world: as deep as who it is on, a little to
   and fro, and nearer where the ground is. */
static void unfold(const s3d_view *v, float x, float y, float deep, float out[3])
{
    if (trace_field) {      /* on the upright plane of what stands there */
        out[0] = trace_at[0] + x, out[1] = fmaxf(trace_z - trace_at[2] - y, 1), out[2] = trace_z + 4 + 0.5f * deep;
        return;
    }
    float c[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++)
        c[0] += (trace_at[i] - v->eye[i]) * v->right[i], c[1] += (trace_at[i] - v->eye[i]) * v->up[i], c[2] += (trace_at[i] - v->eye[i]) * v->fwd[i];
    c[2] = c[2] < 1 ? 1 : c[2];
    float a = (c[0] + x - trace_px[0]) / c[2], b = (c[1] - y + trace_px[1]) / c[2], d = c[2] - 30 + deep;
    float ray[3];
    for (int i = 0; i < 3; i++)
        ray[i] = v->fwd[i] + a * v->right[i] + b * v->up[i];
    float to = ray[1] < -0.01f ? (trace_at[1] + 2 - v->eye[1]) / ray[1] : 1e9f;
    if (trace_flat && to > 1 && to < c[2] + 330) {      /* it runs out over the ground, in low arches: as far off as that is there */
        float far_ = hypotf(x - trace_px[0], y - trace_px[1]);
        d = to - fminf(0.35f * far_, 9) * (1 + 0.14f * deep) / 0.75f;
    } else
        d = to > 1 && to < d ? to : d;
    for (int i = 0; i < 3; i++)
        out[i] = v->eye[i] + d * ray[i];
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
    if (traced) {      /* it lights all there is as it strikes, then flickers */
        float new_ = trace_age <= 0 ? 0.26f : rnd() < 0.10f ? 0.05f + 0.09f * rnd() : 0;
        if (flash < new_ * (0.4f + trace_lit))
            flash = (trace_field ? 0.3f : 1) * new_ * (0.4f + trace_lit), flash_hot = 0;
        trace_age += dt;
        floor_ = trace_at[1];
        for (int k = 0; glow_at[0][2] != 0 && trace_age > 0.05f && k < 2; k++)
            if (rnd() < 0.30f * trace_lit)
                throw_(SPARK, glow_at[rnd() < 0.7f ? 0 : 2], 10 + 40 * rnd(), 15 + 60 * rnd(), 0.5f + 0.7f * rnd(), 0.25f + 0.4f * rnd());
    }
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
    for (int j = 0; traced && glow_at[0][2] != 0 && j < 3; j++) {     /* a spell's: where it strikes, its top, somewhere on it */
        if (k--)
            continue;
        memcpy(at, glow_at[j], 12);
        at[1] += j ? 0 : 7, at[2] += 1;
        memcpy(col, trace_col, sizeof trace_col);
        *amt = (j ? 0.22f : 0.42f) * (0.3f + trace_lit) * (0.8f + 0.2f * sinf(2.1f * (float)frame_ + (float)j));
        *reach = trace_field ? 80 : 120;
        *amt *= trace_field ? 0.45f : 1;
        return 1;
    }
    /* (the newest strokes', each where it strikes; then the fires') */
    for (int j = 0; j < MAX_ARCS; j++) {
        const arc *q = &arcs[j];
        if (q->t >= q->life || k--)
            continue;
        for (int i = 0; i < 3; i++)
            at[i] = q->b[i];
        at[1] += 7, at[2] += 1;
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
        at[2] += 2;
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
static void stroke_in(const s3d_view *v, const float *a, const float *b, float r, float rough, float amt, int depth, int forks, float arch, uint32_t *seed, const float *col)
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
                                              u, (float)e / (float)n, amt, r, 0, K_BOLT, col[0], col[1], col[2]};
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
        stroke_in(v, p[k], end, 0.55f * r, 0.9f * rough, 0.6f * amt, 3, 0, 0, seed, col);
    }
}
static void stroke(const s3d_view *v, const float *a, const float *b, float r, float rough, float amt, int depth, int forks, float arch, uint32_t *seed)
{
    stroke_in(v, a, b, r, rough, amt, depth, forks, arch, seed, blue);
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

/* The painted strokes: each alive, from frame to frame, and its light. */
static void draw_traced(const s3d_view *v)
{
    uint32_t seed = ((uint32_t)frame_ / 2u + 7u) * 2654435761u | 1u;
    for (int k = 0; k < 5; k++)
        roll(&seed);
    float low = -1e9f, high = 1e9f;
    for (int j = 0; j < n_lines; j++) {
        const line_ *q = &lines[j];
        trace_z = q->z;
        float p[3][3], s[2][3], on[2] = {0, 0}, phase = 6.28f * roll(&seed);
        for (int pass = 0; pass < 3; pass++) {     /* (a wide faint light in the air; the stroke itself; a thin one wound about it) */
            uint32_t shake = pass < 2 ? seed : seed ^ 0x5A17C3u;
            float wild = pass < 2 ? 4.4f : 9.5f;
            for (int k = 0; k <= q->n; k++) {
                if (k < q->n) {
                    const knot *w = &knots[q->from + k];
                    float end = k == 0 || k == q->n - 1 ? 0.2f : 1.0f;
                    unfold(v, w->x + end * wild * (roll(&shake) - 0.5f), w->y + end * wild * (roll(&shake) - 0.5f), 7 * sinf(0.55f * (float)k + phase), p[2]);
                }
                if (!k)
                    memcpy(p[1], p[2], sizeof p[1]);
                else {      /* the side at the point before: between those about it */
                    const float *a = k > 1 ? p[0] : p[1], *b = k < q->n ? p[2] : p[1];
                    side(v, (const float[3]){b[0] - a[0], b[1] - a[1], b[2] - a[2]}, s[1]);
                    on[1] = (0.60f + 0.60f * knots[q->from + k - 1].lit) * (0.8f + 0.2f * roll(&shake));
                    float r = pass == 2 ? 1.3f : pass ? 2.7f : 11.0f, amt = pass == 2 ? 0.55f : pass ? 0.85f : 0.030f;
                    if (k > 1 && n_tris + 2 <= MAX_TRIS) {
                        static const signed char c[6][2] = {{0, -1}, {0, 1}, {1, -1}, {1, -1}, {0, 1}, {1, 1}};
                        for (int i = 0; i < 6; i++) {
                            int e = c[i][0];
                            float u = c[i][1];
                            out_[3 * n_tris + i] = (s3d_drop){p[e][0] + r * u * s[e][0], p[e][1] + r * u * s[e][1], p[e][2] + r * u * s[e][2],
                                                              pass ? u : (u < 0 ? -1.0f : 1.0f), 0.5f, amt * on[e], r, pass ? 0.0f : 1.0f, K_BOLT, trace_col[0], trace_col[1], trace_col[2]};
                        }
                        n_tris += 2;
                    }
                    memcpy(p[0], p[1], sizeof p[0]), memcpy(s[0], s[1], sizeof s[0]), on[0] = on[1];
                    memcpy(p[1], p[2], sizeof p[1]);
                }
            }
            if (pass == 1)
                seed = shake | 1;
        }
        for (int e = 0; e < 2; e++) {
            const knot *w = &knots[q->from + (e ? q->n - 1 : 0)];
            if (w->y > low)
                low = w->y, unfold(v, w->x, w->y, -2, glow_at[0]);
            if (w->y < high)
                high = w->y, unfold(v, w->x, w->y, -2, glow_at[1]);
        }
        /* thin ones that leave it, here and there */
        if (q->n > 7 && roll(&seed) < 0.55f) {
            const knot *w = &knots[q->from + 2 + (int)(roll(&seed) * (float)(q->n - 4))];
            float a[3], b[3], way = 6.28f * roll(&seed), len = 9 + 20 * roll(&seed), keep[3] = {trace_col[0], trace_col[1], trace_col[2]};
            unfold(v, w->x, w->y, 0, a), unfold(v, w->x + len * cosf(way), w->y + 0.8f * len * sinf(way), 8 * (roll(&seed) - 0.5f), b);
            stroke_in(v, a, b, 1.2f, 0.45f, 0.45f * (0.4f + w->lit), 3, 0, 0, &seed, keep);
        }
    }
    /* It crawls about who is struck: over the front, and on behind them. */
    for (int k = 0; k < 4 && !trace_flat && !trace_field; k++) {
        float way = 6.28f * roll(&seed), rise = 8 + 34 * roll(&seed), from[3], turn = (roll(&seed) < 0.5f ? -1.0f : 1.0f) * (0.35f + 0.25f * roll(&seed)), down = -6 + 12 * roll(&seed);
        for (int j = 0; j <= 5; j++) {
            float r = 17 + 7 * roll(&seed), at[3] = {glow_at[0][0] + r * sinf(way), fmaxf(trace_at[1] + rise, trace_at[1] + 1), trace_at[2] + 4 + 0.8f * r * cosf(way)};
            if (j)
                stroke_in(v, from, at, 1.3f, 0.30f, 0.55f * (0.3f + trace_lit), 2, 0, 0, &seed, trace_col);
            memcpy(from, at, sizeof from), way += turn, rise += down;
        }
    }
    const line_ *q = &lines[(int)(roll(&seed) * (float)n_lines) % n_lines];
    const knot *w = &knots[q->from + q->n / 2];
    trace_z = q->z;
    unfold(v, w->x, w->y, -2, glow_at[2]);
    spot(v, K_HALO, glow_at[0], 18, 0.16f * trace_lit, 0.3f, trace_col);
}

const s3d_drop *s3d_bolt_draw(const s3d_view *v, int *n)
{
    n_tris = 0;
    if (traced)
        draw_traced(v);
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
