/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_stars.h. */
#include <math.h>
#include <string.h>
#include "scene3d_stars.h"

enum { STARS = 13, LIT = 6, MAP = 0x0AD, K_GEM = 67, K_GLINT = 68 };
/* Where each hangs, from the middle of the carpet (x, height, z), how strong,
   which color; those that light the place first. */
static const struct { float x, y, z, r; int ink; } home[STARS] = {
    {-104, 34, -46, 6.5f, 0}, {106, 38, -40, 6.0f, 1}, {-114, 14, 48, 5.5f, 1}, {115, 12, 45, 6.0f, 0}, {-78, 44, -96, 4.5f, 2}, {80, 48, -100, 5.0f, 0},
    {-156, 30, 0, 4.5f, 2}, {158, 36, 3, 4.0f, 2}, {-142, 50, -72, 3.4f, 0}, {146, 52, -76, 3.2f, 1}, {-76, 5, 84, 2.8f, 0}, {80, 4, 88, 3.0f, 2}, {-180, 14, 52, 3.6f, 1},
};
static const float ink[3][3] = {{0.50f, 0.28f, 1.0f}, {0.28f, 0.34f, 1.0f}, {0.78f, 0.32f, 1.0f}};   /* (the backdrop's) */
static float there, clock_, at_[STARS][3];
static uint32_t map_;
static s3d_drop out_[STARS * (24 + 6)];

static float dot(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void s3d_stars_step(const ct_scene *s)
{
    /* The hall's floor is gone on both sides of the carpet: it is the void. */
    int on = s->map_id == MAP && s3d_color_at(s, 64, 392) < 0 && s3d_color_at(s, 176, 392) < 0;
    if (s->map_id != map_)
        there = 0;
    map_ = s->map_id;
    there += on ? (1 - there) * 0.03f : -there * 0.08f;
    clock_ = fmodf(clock_ + 1.0f / 60, 3600);
    if (there < 0.01f)
        return;
    for (int k = 0; k < STARS; k++) {   /* each wobbles where it hangs, out of reach of the fight */
        float a = 2.39996f * (float)k;
        at_[k][0] = 120 + home[k].x + 1.0f * sinf(1.3f * clock_ + 3 * a);
        at_[k][1] = home[k].y + 1.6f * sinf(1.9f * clock_ + a);
        at_[k][2] = 392 + home[k].z + 0.8f * cosf(1.1f * clock_ + 2 * a);
    }
}

static float beat(int k)
{
    return 0.90f + 0.10f * sinf(1.3f * clock_ + 2.1f * (float)k);
}

int s3d_stars_light(int k, float at[3], float col[3], float *amt, float *reach)
{
    if (k < 0 || k >= LIT || there < 0.01f)
        return 0;
    memcpy(at, at_[k], sizeof at_[k]);
    memcpy(col, ink[home[k].ink], sizeof ink[0]);
    *amt = 2.4f * there * beat(k), *reach = 90 + 11 * home[k].r;
    return 1;
}

const s3d_drop *s3d_stars_draw(const s3d_view *v, int *n)
{
    int order[STARS], m = 0;
    float far_[STARS];
    *n = 0;
    if (there < 0.01f)
        return out_;
    for (int k = 0; k < STARS; k++) {
        float d[3] = {at_[k][0] - v->eye[0], at_[k][1] - v->eye[1], at_[k][2] - v->eye[2]}, f = dot(d, v->fwd);
        int j = k;
        for (; j > 0 && far_[j - 1] < f; j--)
            far_[j] = far_[j - 1], order[j] = order[j - 1];
        far_[j] = f, order[j] = k;
    }
    for (int i = 0; i < STARS; i++) {
        int k = order[i];
        float on = there, r = 0.46f * home[k].r, w_ = (float)k * 1.9f, turn = (0.35f + 0.05f * (float)(k % 4)) * clock_ + 0.22f * sinf(1.9f * clock_ + w_) + 1.7f * (float)k;
        float lean[2] = {0.20f * sinf(1.7f * clock_ + w_) + 0.08f * sinf(3.1f * clock_ + 2 * w_), 0.17f * sinf(1.4f * clock_ + 2 * w_)};   /* (it wobbles) */
        const float *c = ink[home[k].ink], *p = at_[k];
        /* its glow and the four points of its light, as the backdrop's stars have them */
        static const signed char q[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
        for (int j = 0; j < 6; j++) {
            float a = 6.6f * home[k].r * (float)q[j][0], b = 6.6f * home[k].r * (float)q[j][1];
            out_[m++] = (s3d_drop){p[0] + a * v->right[0] + b * v->up[0], p[1] + a * v->right[1] + b * v->up[1], p[2] + a * v->right[2] + b * v->up[2],
                                   q[j][0], q[j][1], on * beat(k), r, (float)k, K_GLINT, c[0], c[1], c[2]};
        }
        float e[6][3];   /* its corners: about, then top and foot */
        for (int j = 0; j < 4; j++)
            e[j][0] = p[0] + r * cosf(turn + 1.5708f * (float)j), e[j][1] = p[1] - r * (lean[0] * cosf(turn + 1.5708f * (float)j) + lean[1] * sinf(turn + 1.5708f * (float)j)), e[j][2] = p[2] + r * sinf(turn + 1.5708f * (float)j);
        for (int j = 0; j < 2; j++) {
            float h = (j ? -1.75f : 1.75f) * r;
            e[4 + j][0] = p[0] + h * lean[0], e[4 + j][1] = p[1] + h, e[4 + j][2] = p[2] + h * lean[1];
        }
        for (int front = 0; front < 2; front++)
            for (int f = 0; f < 8; f++) {
                const float *t[3] = {e[f & 3], e[(f + 1) & 3], e[4 + (f >> 2)]};
                float a[3], b[3], o[3], to[3];
                for (int j = 0; j < 3; j++)
                    a[j] = t[1][j] - t[0][j], b[j] = t[2][j] - t[0][j], o[j] = (t[0][j] + t[1][j] + t[2][j]) / 3 - p[j], to[j] = v->eye[j] - t[0][j];
                float w[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                if ((dot(w, to) * (dot(w, o) < 0 ? -1.0f : 1.0f) > 0) != front)
                    continue;
                for (int j = 0; j < 3; j++)
                    out_[m++] = (s3d_drop){t[j][0], t[j][1], t[j][2], j == 0, j == 1, on, front ? 1.0f : 0.0f, (float)k, K_GEM, c[0], c[1], c[2]};
            }
    }
    *n = m;
    return out_;
}
