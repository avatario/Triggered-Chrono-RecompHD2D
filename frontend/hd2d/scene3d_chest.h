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
    float mid = fminf(ground_at(c->s, (float)b->x + 8, (float)b->y + 10.2f), ground_at(c->s, (float)b->x + 8, (float)b->y + 15.4f));
    float g = -1e9f, deep_ = 1e9f;
    int rock = 0;   /* (on the highest of the ground at its front; how low that is anywhere by it) */
    for (int i = 0; i < 9; i++) {
        float h = ground_at(c->s, (float)b->x + 1 + 7 * (float)(i % 3), (float)b->y + 5 + 5.2f * (float)(i / 3));
        g = i >= 3 && h < mid + 9 ? fmaxf(g, h) : g;   /* (more than that is rock it stands against) */
        deep_ = fminf(deep_, h);
        rock |= h >= mid + 9;
    }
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
    if (deep_ < g - 0.3f) {   /* down to the ground where that falls away: its lowest row, a plinth */
        float d = fmaxf(deep_ - 0.5f, g - (rock ? 5.0f : 26.0f));
        float p4[4][4][3] = {{{x0, g, front}, {x1, g, front}, {x0, d, front}, {x1, d, front}}, {{x0, g, back}, {x0, g, front}, {x0, d, back}, {x0, d, front}},
                             {{x1, g, front}, {x1, g, back}, {x1, d, front}, {x1, d, back}}, {{x1, g, back}, {x0, g, back}, {x1, d, back}, {x0, d, back}}};
        for (int i = 0; i < 4; i++)
            chest_flat(c, b->shut, 0, 15, 16, 16, p4[i], i == 1 ? -1.0f : i == 2 ? 1.0f : 0.0f, i == 0 ? 1.0f : i == 3 ? -1.0f : 0.0f);
    }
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
/* A cell's colors, all of it (0-31 each). */
static void cell_mean(const ct_scene *s, int cx, int cy, float *m)
{
    m[0] = m[1] = m[2] = 0;
    for (int q = 0; q < 64; q++) {
        int c = s3d_color_at(s, 16 * cx + 2 * (q & 7) + 1, 16 * cy + 2 * (q >> 3) + 1);
        for (int i = 0; i < 3 && c >= 0; i++)
            m[i] += (float)(c >> (5 * i) & 31) / 64.0f;
    }
}
/* Floor to walk on, all of it drawn: to lie under the chest beside it. */
static int good_floor(const ct_scene *s, int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= s->map_w || cy >= s->map_h || s->cells[cy * CT_SCENE_MAX_CELLS + cx].cls != CT_CELL_FLOOR)
        return 0;
    for (int k = 0; k < s->n_chests; k++)
        if (s->chest[k].x / 16 == cx && s->chest[k].y / 16 == cy)
            return 0;
    for (int q = 0; q < 4; q++) {
        int at = (2 * cy + (q >> 1)) * CT_SCENE_STRIDE + 2 * cx + (q & 1), l = tile_empty(s, &s->layer[0], s->layer[0].tiles[at]);
        const ct_scene_layer *L = &s->layer[l];
        if (!L->tiles || tile_empty(s, L, L->tiles[at]) || plain_under(s, L, L->tiles[at], 94) ||
            (L->shapes && L->shapes[at] != CT_SHAPE_FLOOR && L->shapes[at] != CT_SHAPE_AUTO))
            return 0;
    }
    return 1;
}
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
    static char sh[2][CT_SCENE_STRIDE * CT_SCENE_STRIDE];
    bare = *s;
    memcpy(t, s->layer[0].tiles, sizeof t);
    memcpy(cells_, s->cells, sizeof cells_);
    if (s->layer[1].tiles)
        memcpy(t1, s->layer[1].tiles, sizeof t1);
    for (int l = 0; l < 2; l++)
        if (s->layer[l].shapes) {
            memcpy(sh[l], s->layer[l].shapes, sizeof sh[l]);
            bare.layer[l].shapes = sh[l];
        }
    bare.layer[0].tiles = t;
    if (s->layer[1].tiles)
        bare.layer[1].tiles = t1;
    for (int k = 0; k < s->n_chests; k++) {
        int cx = s->chest[k].x / 16, cy = s->chest[k].y / 16, bad = 0;
        for (int q = 0; q < 4; q++) {
            int at = (2 * cy + (q >> 1)) * CT_SCENE_STRIDE + 2 * cx + (q & 1);
            t[at] = (uint16_t)none;
            sh[0][at] = CT_SHAPE_AUTO;
            bad |= !s->layer[1].tiles || tile_empty(s, &s->layer[1], t1[at]) || plain_under(s, &s->layer[1], t1[at], 94) ||
                   (s->layer[1].shapes && sh[1][at] != CT_SHAPE_FLOOR && sh[1][at] != CT_SHAPE_AUTO);
        }
        /* The map has whatever it likes under it, never to be seen: nothing,
           a sky, a rock. Then the floor beside it goes on there, two cells
           away first (its pattern goes on so), and where that is the same one. */
        static const int8_t by[8][2] = {{-2, 0}, {2, 0}, {0, 2}, {0, 1}, {-1, 0}, {1, 0}, {0, -2}, {0, -1}};
        int from = -1;
        for (int j = 0; j < 8 && from < 0; j++)
            if (good_floor(s, cx + by[j][0], cy + by[j][1]) &&
                (abs(by[j][0] + by[j][1]) < 2 || good_floor(s, cx + by[j][0] / 2, cy + by[j][1] / 2)))
                from = j;
        if (from >= 0 && !bad) {   /* quite another color than about it */
            float a[3], b[3];
            cell_mean(&bare, cx, cy, a);
            cell_mean(&bare, cx + by[from][0], cy + by[from][1], b);
            bad = fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]) > 15;
        }
        for (int q = 0; q < 4 && bad && from >= 0; q++) {
            int to = (2 * cy + (q >> 1)) * CT_SCENE_STRIDE + 2 * cx + (q & 1), at = to + 2 * by[from][1] * CT_SCENE_STRIDE + 2 * by[from][0];
            t[to] = s->layer[0].tiles[at];
            sh[0][to] = s->layer[0].shapes ? s->layer[0].shapes[at] : CT_SHAPE_AUTO;
            if (s->layer[1].tiles)
                t1[to] = s->layer[1].tiles[at];
            sh[1][to] = s->layer[1].shapes ? s->layer[1].shapes[at] : CT_SHAPE_AUTO;
        }
        cells_[cy * CT_SCENE_MAX_CELLS + cx].cls = CT_CELL_FLAT;
        cells_[cy * CT_SCENE_MAX_CELLS + cx].flags &= (uint8_t)~CT_CELL_OVERHEAD;
    }
    for (int at = 0; s->sky_art && s->layer[1].tiles && at < 2 * s->map_h * CT_SCENE_STRIDE; at++)
        if ((t[at] >> 10 & 7) == s->sky_art - 1)
            t1[at] = (uint16_t)none;
    bare.cells = cells_;
    return &bare;
}

/* A house's chair from its side: the one at the table's far end, which faces
   us and is drawn whole, a quarter round, so that it faces east. */
static void emit_chair(build_ctx *c, int x0, int y1)
{
    static const uint16_t back[4] = {0x2F06, 0x2F07, 0x2F16, 0x2F17}, seat[4] = {0x0F26, 0x0F27, 0x0F36, 0x0F37};
    const float X = 8.0f * (float)x0 + 1.5f, Y = 8.0f * (float)y1 - 1.5f, g = ground_at(c->s, X + 7, Y), Z = Y + g;
    const float near_ = Z, far_ = Z - 14, lean = 1.2f, thick = 2.2f, front = X + 13.5f, H = g + 8, T = g + 21;
#define FACE(pic, u0, v0, u1, v1, nx, ny, ...) do {                                                       \
        float p[4][3] = __VA_ARGS__, n[2][3] = {{nx, 0, ny}, {nx, 0, ny}};                                \
        chest_face(c, pic, u0, v0, u1, v1, p, n);                                                         \
    } while (0)
    /* The back: both sides of it, its edges, and its legs below. */
    FACE(back, 0, 3, 16, 16, 0.98f, 0, {{X + thick - lean, T, near_}, {X + thick - lean, T, far_}, {X + thick, H, near_}, {X + thick, H, far_}});
    FACE(back, 0, 3, 16, 16, -0.98f, 0, {{X - lean, T, far_}, {X - lean, T, near_}, {X, H, far_}, {X, H, near_}});
    for (int k = 0; k < 2; k++) {
        float z = k ? far_ + 0.9f : near_ - 0.9f;
        FACE(back, 1, 6, 3, 16, 0, k ? -0.98f : 0.98f, {{X - lean, T - 2, z}, {X + thick - lean, T - 2, z}, {X, H, z}, {X + thick, H, z}});
    }
    FACE(back, 2, 4, 14, 5, 0, 0, {{X - lean, T - 0.6f, near_ - 1.5f}, {X - lean, T - 0.6f, far_ + 1.5f}, {X + thick - lean, T - 0.6f, near_ - 1.5f}, {X + thick - lean, T - 0.6f, far_ + 1.5f}});
    /* The seat, and what it stands on all round. */
    FACE(seat, 0, 0, 16, 8, 0, 0, {{X, H, near_}, {X, H, far_}, {front, H, near_}, {front, H, far_}});
    FACE(seat, 0, 8, 16, 16, 0.98f, 0, {{front, H, near_}, {front, H, far_}, {front, g, near_}, {front, g, far_}});
    FACE(seat, 0, 8, 16, 16, -0.98f, 0, {{X, H, far_}, {X, H, near_}, {X, g, far_}, {X, g, near_}});
    FACE(seat, 0, 8, 16, 16, 0, 0.98f, {{X, H, near_}, {front, H, near_}, {X, g, near_}, {front, g, near_}});
    FACE(seat, 0, 8, 16, 16, 0, -0.98f, {{front, H, far_}, {X, H, far_}, {front, g, far_}, {X, g, far_}});
#undef FACE
}
