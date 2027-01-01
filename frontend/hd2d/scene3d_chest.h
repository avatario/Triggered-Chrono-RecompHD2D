/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Chests (part of scene3d.c). The map has each as one flat picture, 16 x 16:
 * its lid's rows over its front's. Here it is a box with a round lid, and
 * once open one that is hollow, the lid up behind it. */
enum { LID_STEPS = 8 };
#define CHEST_DEEP 10.5f

/* The picture's px u0..u1, v0..v1 on corner points c4 (tl tr bl br), a quad
   per tile it is in; n: normals of its upper and lower edge. */
static void chest_face(build_ctx *c, const uint16_t pic[4], float u0, float v0, float u1, float v1, float c4[4][3], const float n[2][3])
{
    const ct_scene_layer *L = &c->s->layer[0];
    for (int q = 0; q < 4; q++) {
        float a0 = fmaxf(u0, 8.0f * (float)(q & 1)), a1 = fminf(u1, 8.0f * (float)(q & 1) + 8);
        float b0 = fmaxf(v0, 8.0f * (float)(q >> 1)), b1 = fminf(v1, 8.0f * (float)(q >> 1) + 8), p[4][3];
        if (a1 - a0 < 0.02f || b1 - b0 < 0.02f || tile_empty(c->s, L, pic[q]))
            continue;
        float at[4][2] = {{a0, b0}, {a1, b0}, {a0, b1}, {a1, b1}};
        for (int j = 0; j < 4; j++) {
            float s = (at[j][0] - u0) / (u1 - u0), t = (at[j][1] - v0) / (v1 - v0);
            for (int i = 0; i < 3; i++)
                p[j][i] = (c4[0][i] * (1 - s) + c4[1][i] * s) * (1 - t) + (c4[2][i] * (1 - s) + c4[3][i] * s) * t;
        }
        if (s3d_emit_corners(c->m, p, pack(L, pic[q], S3D_N_TERRAIN, S3D_RAISED), 0, 0))
            return;
        s3d_vertex *w = &c->m->v[c->m->nv - 4];
        for (int j = 0; j < 4; j++) {
            float x = at[j][0] - 8.0f * (float)(q & 1) + (j & 1 ? -0.02f : 0.02f), y = at[j][1] - 8.0f * (float)(q >> 1) + (j >> 1 ? -0.02f : 0.02f);
            float t = (at[j][1] - v0) / (v1 - v0);
            w[j].u = pic[q] & 0x4000 ? 8 - x : x;
            w[j].v = pic[q] & 0x8000 ? 8 - y : y;
            w[j].side = n[0][0] * (1 - t) + n[1][0] * t;
            w[j].up = n[0][2] * (1 - t) + n[1][2] * t + 4;
        }
    }
}
static void chest_flat(build_ctx *c, const uint16_t pic[4], float u0, float v0, float u1, float v1, float c4[4][3], float nx, float nz)
{
    const float n[2][3] = {{nx, 0, nz}, {nx, 0, nz}};
    chest_face(c, pic, u0, v0, u1, v1, c4, n);
}

static void emit_chest(build_ctx *c, const ct_scene_chest *b)
{
    float g = -1e9f;   /* (on the highest of the ground it covers) */
    for (int i = 0; i < 9; i++)
        g = fmaxf(g, ground_at(c->s, (float)b->x + 2 + 6 * (float)(i % 3), (float)b->y + 5 + 5 * (float)(i / 3)));
    float x0 = (float)b->x + 0.5f, x1 = (float)b->x + 15.5f;
    float seam = (float)b->seam, tall = 16 - seam, front = (float)b->y + 15 + g, back = front - CHEST_DEEP, top = g + tall;
    const uint16_t *pic = b->open ? b->pic : b->shut;
    /* Its front and its sides (the picture has none: the front's, turned). */
    float f[4][3] = {{x0, top, front}, {x1, top, front}, {x0, g, front}, {x1, g, front}};
    chest_flat(c, pic, 0, seam, 16, 16, f, 0, 1);
    float l[4][3] = {{x0, top, back}, {x0, top, front}, {x0, g, back}, {x0, g, front}};
    chest_flat(c, b->shut, 0, seam, 6, 16, l, -1, 0);
    float r[4][3] = {{x1, top, front}, {x1, top, back}, {x1, g, front}, {x1, g, back}};
    chest_flat(c, b->shut, 10, seam, 16, 16, r, 1, 0);
    float k[4][3] = {{x1, top, back}, {x0, top, back}, {x1, g, back}, {x0, g, back}};
    chest_flat(c, b->shut, 0, seam, 16, 16, k, 0, -1);
    /* The lid: half a barrel; its rows from the far side of it to the seam. Up, it stands behind, turned about its hinge. */
    float half = 0.5f * CHEST_DEEP, arch = 4.6f, p[LID_STEPS + 1][2], n[LID_STEPS + 1][3];
    for (int i = 0; i <= LID_STEPS; i++) {
        float a = 3.14159f * (1 - (float)i / LID_STEPS), z = half + half * cosf(a), h = arch * sinf(a);   /* from the hinge, up */
        float nz = cosf(a) / half, nh = sinf(a) / arch, m = sqrtf(nz * nz + nh * nh);
        nz /= m, nh /= m;
        if (b->open) {   /* 100 degrees back */
            float cs = -0.17f, sn = 0.985f, z_ = z * cs - h * sn, nz_ = nz * cs - nh * sn;
            h = z * sn + h * cs, z = z_ , nz = nz_;
        }
        p[i][0] = back + z, p[i][1] = top + h;
        n[i][0] = n[i][1] = 0, n[i][2] = nz;
    }
    for (int i = 0; i < LID_STEPS; i++) {
        float q[4][3] = {{x0, p[i][1], p[i][0]}, {x1, p[i][1], p[i][0]}, {x0, p[i + 1][1], p[i + 1][0]}, {x1, p[i + 1][1], p[i + 1][0]}};
        float v0 = seam * fmaxf((float)i / LID_STEPS * 1.25f - 0.25f, 0), v1 = seam * fmaxf((float)(i + 1) / LID_STEPS * 1.25f - 0.25f, 0.06f);
        chest_face(c, b->shut, 0, v0, 16, v1, q, (const float (*)[3])&n[i]);
        /* its ends */
        float hinge[2] = {back, top}, lip[2] = {p[LID_STEPS][0], p[LID_STEPS][1]};
        float t0 = (float)i / LID_STEPS, t1 = (float)(i + 1) / LID_STEPS;
        for (int e = 0; e < 2; e++) {
            float x = e ? x1 : x0, m0[3] = {x, hinge[1] + (lip[1] - hinge[1]) * t0, hinge[0] + (lip[0] - hinge[0]) * t0},
                  m1[3] = {x, hinge[1] + (lip[1] - hinge[1]) * t1, hinge[0] + (lip[0] - hinge[0]) * t1};
            float w[4][3] = {{x, p[i][1], p[i][0]}, {x, p[i + 1][1], p[i + 1][0]}, {m0[0], m0[1], m0[2]}, {m1[0], m1[1], m1[2]}};
            chest_flat(c, b->shut, e ? 13 : 0, seam - 2, e ? 16 : 3, seam, w, e ? 1 : -1, 0);
        }
    }
    if (!b->open)
        return;
    /* Hollow: dark inside, from a row that is; the lid's inner side as well, a rim around it. */
    float dark = (float)b->dark + 0.1f;
    float in_[4][3] = {{x0 + 1, top - 2.5f, back + 0.8f}, {x1 - 1, top - 2.5f, back + 0.8f}, {x0 + 1, top - 2.5f, front - 1.2f}, {x1 - 1, top - 2.5f, front - 1.2f}};
    chest_flat(c, b->pic, 3, dark, 13, dark + 0.8f, in_, 0, 0);
    float walls[3][4][3] = {
        {{x0 + 1, top, back + 0.8f}, {x1 - 1, top, back + 0.8f}, {x0 + 1, top - 2.5f, back + 0.8f}, {x1 - 1, top - 2.5f, back + 0.8f}},
        {{x0 + 1, top, front - 1.2f}, {x0 + 1, top, back + 0.8f}, {x0 + 1, top - 2.5f, front - 1.2f}, {x0 + 1, top - 2.5f, back + 0.8f}},
        {{x1 - 1, top, back + 0.8f}, {x1 - 1, top, front - 1.2f}, {x1 - 1, top - 2.5f, back + 0.8f}, {x1 - 1, top - 2.5f, front - 1.2f}}};
    for (int i = 0; i < 3; i++)
        chest_flat(c, b->pic, 3, dark, 13, dark + 0.8f, walls[i], i == 1 ? 1 : i == 2 ? -1 : 0, i ? 0 : 1);
    float rim[3][4][3] = {
        {{x0, top, front - 1.2f}, {x1, top, front - 1.2f}, {x0, top, front}, {x1, top, front}},
        {{x0, top, back}, {x0 + 1, top, back}, {x0, top, front}, {x0 + 1, top, front}},
        {{x1 - 1, top, back}, {x1, top, back}, {x1 - 1, top, front}, {x1, top, front}}};
    for (int i = 0; i < 3; i++)
        chest_flat(c, b->pic, i == 2 ? 15 : 0, seam, i == 1 ? 1 : 16, seam + 1, rim[i], 0, 0);
    /* the lid's inner side: its own colors round the edge, dark within */
    float lz = p[LID_STEPS][0], lh = p[LID_STEPS][1];
    float pane[4][3] = {{x0, lh, lz}, {x1, lh, lz}, {x0, top, back}, {x1, top, back}};
    chest_flat(c, b->shut, 0, seam - 1.5f, 16, seam, pane, 0, 1);
    float ih = 0.16f;
    float deep[4][3] = {{x0 + 1.6f, lh + (top - lh) * ih, lz + (back - lz) * ih + 0.25f}, {x1 - 1.6f, lh + (top - lh) * ih, lz + (back - lz) * ih + 0.25f},
                        {x0 + 1.6f, top, back + 0.25f}, {x1 - 1.6f, top, back + 0.25f}};
    chest_flat(c, b->pic, 3, dark, 13, dark + 0.8f, deep, 0, 1);
}

/* s, its front layer without the chests' pictures and its cells free there;
   and nothing where a painted sky covered the back layer: no ground shows
   once that sky is gone. */
static const ct_scene *without_chests(const ct_scene *s)
{
    static ct_scene bare;
    static uint16_t t[CT_SCENE_STRIDE * CT_SCENE_STRIDE], t1[CT_SCENE_STRIDE * CT_SCENE_STRIDE];
    static ct_scene_cell cells_[CT_SCENE_MAX_CELLS * CT_SCENE_MAX_CELLS];
    if ((!s->n_chests && !s->sky_art) || !s->layer[0].tiles || !s->cells || !s->vram)
        return s;
    int none = -1;
    for (int e = 0; e < 1024 && none < 0; e++)
        none = tile_empty(s, &s->layer[0], (uint16_t)e) ? e : -1;
    if (none < 0)
        return s;
    bare = *s;
    memcpy(t, s->layer[0].tiles, sizeof t);
    memcpy(cells_, s->cells, sizeof cells_);
    if (s->layer[1].tiles)
        memcpy(t1, s->layer[1].tiles, sizeof t1);
    for (int k = 0; k < s->n_chests; k++) {
        int x = s->chest[k].x / 8, y = s->chest[k].y / 8;
        for (int q = 0; q < 4; q++)
            t[(y + (q >> 1)) * CT_SCENE_STRIDE + x + (q & 1)] = (uint16_t)none;
        /* Nothing or one color under it, never to be seen: the floor beside it. */
        static const int8_t by[8][2] = {{-2, 0}, {2, 0}, {0, 2}, {0, -2}, {-1, 0}, {1, 0}, {0, 1}, {0, -1}};
        int plain = s->layer[1].tiles != NULL;
        for (int q = 0; q < 4 && plain; q++)
            plain = tile_empty(s, &s->layer[1], t1[(y + (q >> 1)) * CT_SCENE_STRIDE + x + (q & 1)]) ||
                    plain_under(s, &s->layer[1], t1[(y + (q >> 1)) * CT_SCENE_STRIDE + x + (q & 1)], 94);
        for (int j = 0; j < 8 && plain; j++) {
            int cx = x / 2 + by[j][0], cy = y / 2 + by[j][1], ok = cx >= 0 && cy >= 0 && cx < s->map_w && cy < s->map_h &&
                     s->cells[cy * CT_SCENE_MAX_CELLS + cx].cls == CT_CELL_FLAT;
            for (int q = 0; q < 4 && ok; q++) {
                int at = (2 * cy + (q >> 1)) * CT_SCENE_STRIDE + 2 * cx + (q & 1);
                int l = tile_empty(s, &s->layer[0], s->layer[0].tiles[at]);   /* (which one the floor is on there) */
                ok = !tile_empty(s, &s->layer[l], s->layer[l].tiles[at]) && !plain_under(s, &s->layer[l], s->layer[l].tiles[at], 94);
            }
            for (int q = 0; q < 4 && ok; q++) {
                int at = (2 * cy + (q >> 1)) * CT_SCENE_STRIDE + 2 * cx + (q & 1), to = (y + (q >> 1)) * CT_SCENE_STRIDE + x + (q & 1);
                t[to] = s->layer[0].tiles[at];
                t1[to] = s->layer[1].tiles[at];
            }
            plain = !ok;
        }
        cells_[y / 2 * CT_SCENE_MAX_CELLS + x / 2].cls = CT_CELL_FLAT;
        cells_[y / 2 * CT_SCENE_MAX_CELLS + x / 2].flags &= (uint8_t)~CT_CELL_OVERHEAD;
    }
    for (int at = 0; s->sky_art && s->layer[1].tiles && at < 2 * s->map_h * CT_SCENE_STRIDE; at++)
        if ((t[at] >> 10 & 7) == s->sky_art - 1)
            t1[at] = (uint16_t)none;
    bare.layer[0].tiles = t;
    if (s->layer[1].tiles)
        bare.layer[1].tiles = t1;
    bare.cells = cells_;
    return &bare;
}
