/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_stage.h. The place lies in the picture's plane: map px (x, y) are
 * the world's (x, z), a little over it whatever is before it. */
#include <math.h>
#include "scene3d_stage.h"

enum { MOTES = 26, MAX_QUADS = MOTES + CT_SCENE_MAX_OBJECTS + 1, K_SPARK = 4, K_SHAFT = 43, K_CAST = 44 };
static s3d_drop out_[6 * MAX_QUADS];
static int n_;

static void quad(float x0, float z0, float x1, float z1, float h, int kind, float amt, float size, float seed, const float *c)
{
    static const signed char q[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    for (int k = 0; k < 6 && n_ < 6 * MAX_QUADS; k++)
        out_[n_++] = (s3d_drop){q[k][0] < 0 ? x0 : x1, h, q[k][1] > 0 ? z0 : z1, q[k][0], q[k][1],
                                amt, size, seed, (float)kind, c[0], c[1], c[2]};
}

float s3d_stage_sun(float time)
{
    return 0.875f + 0.085f * sinf(time * 0.43f) + 0.04f * sinf(time * 1.07f + 2);
}

const s3d_drop *s3d_stage_draw(const ct_scene *s, float time, int *n)
{
    n_ = 0;
    if (s->window[3] > s->window[1]) {
        float x = s->window[0], y = s->window[1], fx = s->window[2], fy = s->window[3], sun = s3d_stage_sun(time);
        const float from[3] = {x, y, fy};
        /* Who stands in it throws a shadow away from the window. */
        for (int k = 0; k < s->n_objects; k++) {
            const ct_scene_object *o = &s->object[k];
            float dx = ((float)o->x - fx) / 50, dy = ((float)o->y - fy) / 36;
            if (o->n_pieces && dx * dx + dy * dy < 1)
                quad((float)o->x - 13 + 4 * dx, (float)o->y - 3, (float)o->x + 13 + 8 * dx, (float)o->y + 34, 1.5f, K_CAST, 0.55f * sun, 1, 0, from);
        }
        quad(fx - 86, y - 46, fx + 86, fy + 42, 6, K_SHAFT, sun, 1, 0, from);
        static const float gold[3] = {1.0f, 0.86f, 0.52f};
        for (int k = 0; k < MOTES; k++) {      /* dust that drifts through it */
            float a = (float)k * 2.399f, t = fmodf(time * (0.022f + 0.0011f * (float)(k % 9)) + (float)k * 0.618f, 1.0f);
            float u = sinf(a) * 0.85f + 0.10f * sinf(time * 0.5f + a), w = 18 + 30 * t;
            float mx = x + (fx - x) * t + u * w, my = y + 20 + (fy - y - 10) * t + 3 * sinf(time * 0.7f + 2 * a), r = 1.1f + 0.5f * (float)(k % 3);
            float on = sinf(3.14159f * t) * (0.55f + 0.45f * sinf(time * 1.3f + 5 * a));
            if (on > 0.03f)
                quad(mx - r, my - r, mx + r, my + r, 7, K_SPARK, 0.55f * on * sun, r, 0, gold);
        }
    }
    *n = n_;
    return out_;
}
