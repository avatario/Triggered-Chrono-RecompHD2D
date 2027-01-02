/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A painting in relief (part of the 3D view, included by scene3d.c): a place
 * painted as one picture rises out of its plane where the module says so
 * (ct_scene.relief), what is bright in it highest, its cracks deep: it takes
 * the light, and throws shadows on itself. */
#define RG 2                     /* px between its points */
#define RN (T * 8 / RG)
static float rel_h[RN + 1][RN + 1];
static float rel_bow[RN + 1];    /* the slope of a round tower there, across */
static int have_relief;

static float relief_part(const ct_scene *s, float x, float y)
{
    float most = 0;
    for (int k = 0; k < s->n_relief; k++) {
        const ct_scene_relief *r = &s->relief[k];
        if (r->deep || r->round)
            continue;
        float e = fminf(fminf(x - (float)r->x0, (float)r->x1 - x), fminf(y - (float)r->y0, (float)r->y1 - y));
        if (r->x0 <= 0 && x < 40)        /* (it goes on past the picture's sides) */
            e = fminf(y - (float)r->y0, (float)r->y1 - y);
        else if (r->x1 >= 16 * s->map_w && x > (float)r->x1 - 40)
            e = fminf(y - (float)r->y0, (float)r->y1 - y);
        if (r->y0 <= 0 && y < 40)
            e = 40;
        float in = fminf(fmaxf(e / 10, 0), 1);
        if (r->flat_w) {                 /* the ground they stand on, in the middle of it */
            float d = hypotf((x - (float)r->flat_x) / (float)r->flat_w, (y - (float)r->flat_y) / (float)r->flat_h);
            in *= fminf(fmaxf((d - 1) * 5, 0), 1);
        }
        in *= (float)r->high;
        most = in > most ? in : most;
    }
    return most;
}

/* How far a funnel has fallen at (x, y): gently at its rim, steep in the middle. */
static float funnel(const ct_scene *s, float x, float y)
{
    for (int k = 0; k < s->n_relief; k++) {
        const ct_scene_relief *r = &s->relief[k];
        if (!r->deep)
            continue;
        float d = hypotf((x - (float)r->flat_x) / (float)r->flat_w, (y - (float)r->flat_y) / (float)r->flat_h);
        float in = fmaxf(1 - d, 0);
        return -(float)r->deep * in * in;
    }
    return 0;
}

static void find_relief(const ct_scene *s)
{
    static float sum[T * 8 + 1][T * 8 + 1];
    int W = 16 * s->map_w, H = 16 * s->map_h;
    have_relief = s->n_relief > 0 && s->vram && s->cgram && W <= T * 8 && H <= T * 8;
    if (!have_relief)
        return;
    for (int y = 0; y < H; y++) {
        float row = 0;
        for (int x = 0; x < W; x++) {
            int c = -1;
            for (int l = 0; l < 2 && c < 0; l++)
                if (layer_of(s, l))
                    c = map_color(s, layer_of(s, l), x, y);
            float v = c < 0 ? 0 : (0.35f * (float)(c & 31) + 0.45f * (float)(c >> 5 & 31) + 0.20f * (float)(c >> 10 & 31)) / 31;
            row += sqrtf(v);
            sum[y + 1][x + 1] = sum[y][x + 1] + row;
        }
    }
    for (int j = 0; j <= H / RG; j++)
        for (int i = 0; i <= W / RG; i++) {
            float amt = relief_part(s, (float)(i * RG), (float)(j * RG)), h = 0;
            static const int R[3] = {2, 6, 16};
            static const float Q[3] = {0.25f, 0.40f, 0.35f};
            for (int k = 0; amt > 0 && k < 3; k++) {
                int x0 = i * RG - R[k], x1 = i * RG + R[k], y0 = j * RG - R[k], y1 = j * RG + R[k];
                x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0, x1 = x1 > W ? W : x1, y1 = y1 > H ? H : y1;
                h += Q[k] * (sum[y1][x1] - sum[y0][x1] - sum[y1][x0] + sum[y0][x0]) / (float)((x1 - x0) * (y1 - y0));
            }
            rel_h[j][i] = amt * h + funnel(s, (float)(i * RG), (float)(j * RG));
        }
    memset(rel_bow, 0, sizeof rel_bow);
    for (int k = 0; k < s->n_relief; k++) {
        const ct_scene_relief *r = &s->relief[k];
        float half = 0.5f * (float)(r->x1 - r->x0), mid = 0.5f * (float)(r->x0 + r->x1);
        for (int i = 0; r->round && i <= W / RG; i++) {
            float u = ((float)(i * RG) - mid) / half;
            if (fabsf(u) < 1)
                rel_bow[i] = -(float)r->round / half * u / sqrtf(1.06f - u * u);
        }
    }
}

/* The tile (x, y) of layer l, where the painting rises; 0: it doesn't. */
static int emit_relief(build_ctx *c, int l, int x, int y)
{
    if (!have_relief)
        return 0;
    enum { N = 8 / RG };
    int i0 = x * N, j0 = y * N, last = 2 * c->s->map_w * N, low = 2 * c->s->map_h * N;
    float most = 0;
    for (int j = 0; j <= N; j++)
        for (int i = 0; i <= N; i++)
            most = fmaxf(most, fabsf(rel_h[j0 + j][i0 + i]) + fabsf(rel_bow[i0 + i]));
    if (most < 0.05f)
        return 0;
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            float p[4][3], n[4][2];
            for (int k = 0; k < 4; k++) {
                int u = i0 + i + (k & 1), v = j0 + j + (k >> 1);
                p[k][0] = (float)(u * RG), p[k][1] = rel_h[v][u] + (l ? 0.0f : 0.06f), p[k][2] = (float)(v * RG);
                float gx = rel_h[v][u < last ? u + 1 : u] - rel_h[v][u > 0 ? u - 1 : u], gz = rel_h[v < low ? v + 1 : v][u] - rel_h[v > 0 ? v - 1 : v][u];
                gx += 2 * RG * rel_bow[u];
                float q = 1 / sqrtf(gx * gx + gz * gz + 4.0f * RG * RG);
                n[k][0] = -gx * q, n[k][1] = -gz * q;
            }
            int at = c->m->nv;
            emit_patch(c, l, x, y, p, (float)(i * RG), (float)(j * RG), RG);
            for (int k = 0; at < c->m->nv && k < 4; k++)
                c->m->v[at + k].side = n[k][0], c->m->v[at + k].up = n[k][1] + 4;
        }
    return 1;
}
