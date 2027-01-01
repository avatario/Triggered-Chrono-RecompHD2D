/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d.c: leaves. A tree's crown is a round surface with the
 * map's picture on it; out of it stand sprigs, small quads cut to leaves by
 * the shader (sprig), each with the piece of picture that lies under it: so
 * the crown keeps the pattern of the art, has an edge of leaves, and their
 * shadows. */
static int n_sprigs;
enum { MAX_SPRIGS = 40000 };

/* Before the piece q (tl tr bl br) of a crown, whose tile shows u0..u0+d. */
static void sprig(build_ctx *c, int l, int tx, int ty, float q[4][3], float u0, float v0, float d, float r, int outside)
{
    const ct_scene_layer *L = layer_of(c->s, l);
    uint16_t e = L->tiles[ty * CT_SCENE_STRIDE + tx];
    float a[3], b[3], n[3], mid[3], len = 0;
    for (int i = 0; i < 3; i++) {
        a[i] = q[1][i] + q[3][i] - q[0][i] - q[2][i], b[i] = q[2][i] + q[3][i] - q[0][i] - q[1][i];
        mid[i] = 0.25f * (q[0][i] + q[1][i] + q[2][i] + q[3][i]);
    }
    n[0] = b[1] * a[2] - b[2] * a[1], n[1] = b[2] * a[0] - b[0] * a[2], n[2] = b[0] * a[1] - b[1] * a[0];
    len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len < 1e-3f || n_sprigs >= MAX_SPRIGS)
        return;
    int kx = (int)(mid[0] * 4) + 7 * l, kz = (int)((mid[2] - mid[1]) * 4);
    float R[6];
    for (int i = 0; i < 6; i++)
        R[i] = tree_rand(kx, kz, 40 + i);
    /* Its own way: out of the crown, each leaning a little otherwise. */
    for (int i = 0; i < 3; i++)
        n[i] = n[i] / len + 1.1f * (R[i] - 0.5f);
    n[1] += 0.15f, n[2] += 0.25f;
    len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-4f;
    for (int i = 0; i < 3; i++)
        n[i] /= len;
    float X[3] = {n[2], 0, -n[0]}, w = sqrtf(n[0] * n[0] + n[2] * n[2]), out = 0.8f + 1.9f * R[3];
    if (w < 0.05f)
        X[0] = 1, X[2] = 0, w = 1;
    X[0] /= w, X[2] /= w;
    float Y[3] = {n[1] * X[2], n[2] * X[0] - n[0] * X[2], -n[1] * X[0]};      /* (up it) */
    float p[4][3];
    r *= 0.82f + 0.42f * R[4];
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < 3; i++)
            p[k][i] = mid[i] + out * n[i] + r * ((k & 1 ? 1.0f : -1.0f) * X[i] + (k >> 1 ? -1.0f : 1.0f) * Y[i]);
    if (s3d_emit_corners(c->m, p, pack(L, e, S3D_N_TERRAIN, S3D_RAISED), 0, 0))
        return;
    s3d_vertex *o = &c->m->v[c->m->nv - 4];
    n_sprigs++;
    for (int k = 0; k < 4; k++) {
        float u = u0 + 0.5f * d + (k & 1 ? 3.2f : -3.2f), v = v0 + 0.5f * d + (k >> 1 ? 3.2f : -3.2f);
        u = u < 0.02f ? 0.02f : u > 7.98f ? 7.98f : u, v = v < 0.02f ? 0.02f : v > 7.98f ? 7.98f : v;
        o[k].u = e & 0x4000 ? 8 - u : u, o[k].v = e & 0x8000 ? 8 - v : v;
        o[k].side = k & 1 ? 1.0f : -1.0f, o[k].up = (k >> 1 ? -1.0f : 1.0f) - (outside ? 20 : 10);
        o[k].cell = (float)(1 + (int)(R[5] * 200));
    }
}
/* As many of them as the piece is large. */
static void sprigs(build_ctx *c, int l, int tx, int ty, float p[4][3], float u0, float v0, float d, float r, int outside)
{
    float side[2] = {0, 0};
    for (int k = 0; k < 2; k++)
        for (int m = 0; m < 3; m++)
            side[k] += (p[1 + k][m] - p[0][m]) * (p[1 + k][m] - p[0][m]);
    int nw = (int)(sqrtf(side[0]) / 4.6f + 0.7f), nh = (int)(sqrtf(side[1]) / 4.6f + 0.7f);
    nw = nw < 1 ? 1 : nw > 4 ? 4 : nw, nh = nh < 1 ? 1 : nh > 4 ? 4 : nh;
    float dw = d / (float)nw, dh = d / (float)nh;
    for (int k = 0; k < nw * nh; k++) {
        float q[4][3];
        for (int g = 0; g < 4; g++) {
            float u = (float)(k % nw + (g & 1)) / (float)nw, v = (float)(k / nw + (g >> 1)) / (float)nh;
            for (int m = 0; m < 3; m++)
                q[g][m] = (1 - v) * ((1 - u) * p[0][m] + u * p[1][m]) + v * ((1 - u) * p[2][m] + u * p[3][m]);
        }
        sprig(c, l, tx, ty, q, u0 + dw * (float)(k % nw), v0 + dh * (float)(k / nw), 0.5f * (dw + dh), r, outside);
    }
}
