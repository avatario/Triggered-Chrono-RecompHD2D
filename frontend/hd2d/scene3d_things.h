/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Solid things in the sewers, that the picture has not or has flat: drums,
 * crates, cartons, pallets, broken furniture. Built of boxes and a round,
 * each pixel of a side a color of its own, as the art's; drawn as models are
 * (hd2d.h hd2d_models), so lit, shaded and in the shadow map. Where they
 * are: s3d_sewer_thing (scene3d_sewer.h), the lights, ct_scene's props.
 * Included by hd2d.c. */
enum { ST_WOOD, ST_CRATE, ST_CARTON, ST_RUST, ST_WHITE, ST_CLOTH, ST_DRAWER, ST_TICK, ST_DARK, ST_CAN };
static hd2d_mvertex *th_v;
static uint32_t *th_i;
static int th_nv, th_ni, th_room;

static float th_hash(int a, int b, int c)
{
    uint32_t h = (uint32_t)a * 374761393u + (uint32_t)b * 668265263u + (uint32_t)c * 2246822519u;
    h = (h ^ h >> 13) * 1274126177u;
    return (float)((h ^ h >> 16) & 0xFFFF) / 65535.0f;
}
static void th_quad(const float p[4][3], const float n[3], const uint8_t c[3])
{
    if (th_nv + 4 > th_room) {
        int room = th_room ? 2 * th_room : 32768;
        hd2d_mvertex *v = realloc(th_v, sizeof *v * (size_t)room);
        if (v)
            th_v = v;
        uint32_t *i = v ? realloc(th_i, sizeof *i * (size_t)room * 3 / 2) : NULL;
        if (!i)
            return;
        th_i = i, th_room = room;
    }
    for (int k = 0; k < 4; k++)
        th_v[th_nv + k] = (hd2d_mvertex){p[k][0], p[k][1], p[k][2], n[0], n[1], n[2], 0, 0, {c[0], c[1], c[2], 255}};
    static const int at[6] = {0, 1, 2, 2, 1, 3};
    for (int k = 0; k < 6; k++)
        th_i[th_ni++] = (uint32_t)(th_nv + at[k]);
    th_nv += 4;
}
/* The color of pixel (u, v) of a side w x h px; face 0-5: east, west, top,
   below, south, north. */
static void th_paint(int stuff, int face, int u, int v, int w, int h, int own, uint8_t out[3])
{
    float r = 120, g = 90, b = 60, k = 0.90f + 0.20f * th_hash(u, v, own), age = th_hash(own, 5, 9);
    int edge = u == 0 || v == 0 || u == w - 1 || v == h - 1;
    if (stuff == ST_WOOD) {
        int along = w >= h ? v : u, far_ = w >= h ? u : v;   /* (its grain goes the long way) */
        r = 128 - 34 * age, g = 98 - 30 * age, b = 68 - 20 * age;
        k *= 0.80f + 0.34f * th_hash(along, far_ / 7, own + 3);
        if (w < 4 && h < 4)
            k *= 0.72f;
        if (th_hash(far_ / 2, along, own + 8) > 0.965f)
            k *= 0.45f;
    } else if (stuff == ST_CRATE) {
        int rim = u < 2 || v < 2 || u >= w - 2 || v >= h - 2, slant = face != 2 && abs(u * h / (w ? w : 1) - v) < 2;
        r = 138, g = 102, b = 66;
        k *= rim || slant ? 1.0f : (face == 2 ? u : v) % 4 == 3 ? 0.30f : 0.66f;
        if ((u == 1 || u == w - 2) && (v == 1 || v == h - 2))
            k *= 0.4f;
        k *= 0.85f + 0.25f * th_hash(rim ? u / 5 : v / 4, rim ? v / 5 : 3, own);
    } else if (stuff == ST_CARTON) {
        r = 158, g = 122, b = 80;
        if (face != 2 && v > h - 4 - (int)(3 * th_hash(u / 2, 1, own)))   /* (wet from below) */
            r = 96, g = 74, b = 52;
        if (abs(2 * u - w) < 4 && v < 3)
            r = 186, g = 164, b = 120;
        k *= edge ? 0.82f : 1;
    } else if (stuff == ST_RUST) {
        float spot = th_hash(u / 3, v / 2, own) * 0.6f + 0.4f * th_hash(u, v / 3, own + 1);
        r = 88, g = 92, b = 92;
        if (spot > 0.46f)
            r = 128, g = 72, b = 44;
        if (spot > 0.70f)
            r = 92, g = 48, b = 32;
    } else if (stuff == ST_WHITE) {
        r = 206, g = 208, b = 214;
        k = 0.97f + 0.05f * th_hash(u, v, own) - (edge ? 0.10f : 0);
        if (face == 4 && u > w / 2 && u < w - 2 && v > h / 2 - 1 && v < h - 3)
            r = 96, g = 104, b = 122;
        if (face == 2 && abs(2 * u - w) < 3)
            r = 150, g = 156, b = 170;
        if (th_hash(u / 2, v / 2, own + 4) > 0.90f)
            k *= 0.72f;
    } else if (stuff == ST_CLOTH) {
        int red = own & 1;
        r = red ? 112 : 78, g = red ? 54 : 88, b = red ? 50 : 62;
        k *= edge ? 0.70f : (u + v) & 1 ? 1.0f : 0.90f;
        float hole = 0.6f * th_hash(u / 3, v / 3, own + 2) + 0.4f * th_hash(u, v, own + 6);
        if (hole > 0.80f)
            r = 176, g = 160, b = 122;     /* what it's stuffed with */
        else if (hole < 0.20f)
            k *= 0.5f;
    } else if (stuff == ST_DRAWER) {
        int row = h / 3 > 2 ? h / 3 : 3;
        r = 104, g = 70, b = 44;
        k *= 0.84f + 0.26f * th_hash(u / 6, v, own);
        if (face == 4) {
            k *= v % row == 0 || u == 0 || u == w - 1 ? 0.42f : 1;
            if (v % row == row / 2 && abs(2 * u + 1 - w) < 3)
                r = 176, g = 150, b = 84, k = 1;
            if (v / row == 1)              /* (the one that's out) */
                k *= 0.22f;
        }
    } else if (stuff == ST_TICK) {
        r = 158, g = 150, b = 124;
        if ((w >= h ? v : u) % 4 == 1)
            r = 98, g = 108, b = 128;
        float soil = 0.5f * th_hash(u / 5, v / 5, own) + 0.3f * th_hash(u / 2, v / 2, own) + 0.2f * th_hash(u, v, own);
        if (soil > 0.60f)
            r *= 0.66f, g *= 0.55f, b *= 0.40f;
        k *= edge ? 0.75f : 1;
    } else if (stuff == ST_CAN) {
        r = 200, g = 202, b = 208;
        if (v > 2 && v < h - 2)
            r = 186, g = 52, b = 44;
        if (v == h / 2)
            r = 226, g = 196, b = 92;
    } else {
        r = 34, g = 28, b = 26;
    }
    /* None of it is clean: dirt in patches, slime here and there, most of it low. */
    float low = face == 2 || face == 3 ? 0.25f : (float)v / (float)(h > 1 ? h - 1 : 1), foul = 0.5f * th_hash(u / 4, v / 4, own + 11) + 0.3f * th_hash(u / 2, v / 2, own + 12) + 0.2f * th_hash(u, v, own + 13);
    k *= (stuff == ST_WHITE || stuff == ST_CAN ? 0.80f : stuff == ST_RUST ? 0.52f : 0.66f) * (1 - 0.30f * low) * (foul > 0.56f ? 0.62f : 1);
    if (foul + 0.22f * low < 0.36f + 0.10f * low && stuff != ST_CAN)
        r = 0.45f * r + 20, g = 0.50f * g + 46, b = 0.45f * b + 8;
    float c[3] = {r * k, g * k, b * k};
    for (int i = 0; i < 3; i++)
        out[i] = (uint8_t)(c[i] < 0 ? 0 : c[i] > 255 ? 255 : c[i]);
}
/* Where a thing's own (x, y, z) is: turned about y, tipped over x and z. */
typedef struct { float at[3], x[3], y[3], z[3]; } th_frame;
static th_frame th_turned(float x, float y, float z, float yaw, float tip_x, float tip_z)
{
    float cy = cosf(yaw), sy = sinf(yaw), cx = cosf(tip_x), sx = sinf(tip_x), cz = cosf(tip_z), sz = sinf(tip_z);
    th_frame f = {{x, y, z}, {cy * cz + sy * sx * sz, cx * sz, -sy * cz + cy * sx * sz}, {-cy * sz + sy * sx * cz, cx * cz, sy * sz + cy * sx * cz}, {sy * cx, -sx, cy * cx}};
    return f;
}
static void th_to(const th_frame *f, float x, float y, float z, float out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = f->at[i] + x * f->x[i] + y * f->y[i] + z * f->z[i];
}
/* A box: its least corner, its size; in the frame. */
static void th_box(const th_frame *f, float x, float y, float z, float w, float h, float d, int stuff, int own)
{
    for (int face = 0; face < 6; face++) {
        float wide = face < 2 ? d : w, tall = face == 2 || face == 3 ? d : h, n[3];
        int U = (int)ceilf(wide - 0.01f), V = (int)ceilf(tall - 0.01f);
        for (int i = 0; i < 3; i++)
            n[i] = face < 2 ? (face ? -f->x[i] : f->x[i]) : face < 4 ? (face == 3 ? -f->y[i] : f->y[i]) : face == 5 ? -f->z[i] : f->z[i];
        for (int v = 0; v < V; v++)
            for (int u = 0; u < U; u++) {
                uint8_t c[3];
                float p[4][3];
                th_paint(stuff, face, u, v, U, V, own, c);
                for (int k = 0; k < 4; k++) {
                    float a = wide * (float)(u + (k & 1)) / (float)U, b = tall * (float)(v + (k >> 1)) / (float)V;
                    if (face < 2)
                        th_to(f, face ? x : x + w, y + h - b, face ? z + a : z + d - a, p[k]);
                    else if (face < 4)
                        th_to(f, x + a, face == 2 ? y + h : y, z + b, p[k]);
                    else
                        th_to(f, x + a, y + h - b, face == 4 ? z + d : z, p[k]);
                }
                th_quad((const float (*)[3])p, n, c);
            }
    }
}
/* A round one: its foot's middle, how wide, how high; open (a fire in it) or shut. */
static void th_round(const th_frame *f, float r, float high, int stuff, int own, int fire)
{
    enum { N = 16 };
    int rows = (int)ceilf(high), per = (int)ceilf(6.2832f * r / N);
    for (int in_ = 0; in_ <= fire; in_++)
        for (int k = 0; k < N * per; k++) {
            int s = k / per;
            float a0 = 6.2832f * (float)s / N, a1 = 6.2832f * (float)(s + 1) / N, t0 = (float)(k % per) / (float)per, t1 = (float)(k % per + 1) / (float)per, R = in_ ? r - 0.9f : r, n[3];
            float x0 = R * (cosf(a0) + (cosf(a1) - cosf(a0)) * t0), z0 = R * (sinf(a0) + (sinf(a1) - sinf(a0)) * t0), x1 = R * (cosf(a0) + (cosf(a1) - cosf(a0)) * t1), z1 = R * (sinf(a0) + (sinf(a1) - sinf(a0)) * t1);
            float mid = 0.5f * (a0 + a1), side = in_ ? -1.0f : 1.0f;
            for (int i = 0; i < 3; i++)
                n[i] = side * (cosf(mid) * f->x[i] + sinf(mid) * f->z[i]);
            for (int v = 0; v < (in_ ? 4 : rows); v++) {
                uint8_t c[3];
                float p[4][3], out = 0, top = high * (float)(rows - v) / (float)rows, low = high * (float)(rows - v - 1) / (float)rows;
                th_paint(stuff, 4, k, v, N * per, rows, own, c);
                if (stuff == ST_RUST && !in_ && (v == 0 || v == rows / 3 || v == 2 * rows / 3 || v == rows - 1))   /* hoops */
                    out = 0.55f, c[0] = (uint8_t)(c[0] * 0.72f), c[1] = (uint8_t)(c[1] * 0.72f), c[2] = (uint8_t)(c[2] * 0.72f);
                if (stuff == ST_RUST && !in_ && v > rows / 3 + 1 && v < 2 * rows / 3 && k % (2 * per) == 0)        /* holes to draw air: the fire shows */
                    c[0] = 220, c[1] = 96, c[2] = 26;
                if (in_)
                    c[0] = (uint8_t)(96 + 22 * v), c[1] = (uint8_t)(34 + 12 * v), c[2] = 16;
                float e = 1 + out / R;
                th_to(f, x0 * e, top, z0 * e, p[0]), th_to(f, x1 * e, top, z1 * e, p[1]);
                th_to(f, x0 * e, low, z0 * e, p[2]), th_to(f, x1 * e, low, z1 * e, p[3]);
                th_quad((const float (*)[3])p, n, c);
            }
        }
    int R = (int)ceilf(r);
    for (int v = -R; v < R; v++)           /* its top, or what burns in it */
        for (int u = -R; u < R; u++) {
            float d = hypotf((float)u + 0.5f, (float)v + 0.5f), h = fire && d < r - 0.9f ? high - 3.0f : high;
            uint8_t c[3];
            float p[4][3];
            if (d > r)
                continue;
            th_paint(fire && h < high ? ST_DARK : stuff, 2, u + R, 0, 2 * R, rows, own + v, c);
            if (fire && h < high && th_hash(u, v, own) > 0.40f)
                c[0] = 170, c[1] = (uint8_t)(50 + 70 * th_hash(u, v, own + 1)), c[2] = 18;
            for (int k = 0; k < 4; k++)
                th_to(f, (float)(u + (k & 1)), h, (float)(v + (k >> 1)), p[k]);
            th_quad((const float (*)[3])p, f->y, c);
        }
}
static void th_pallet(const th_frame *f, int own)
{
    for (int k = 0; k < 3; k++)
        th_box(f, -11, 1, -8.5f + 7.5f * (float)k, 22, 2, 2, ST_WOOD, own + k);
    for (int k = 0; k < 6; k++) {
        float gone = th_hash(own, k, 1);
        if (gone < 0.16f)
            continue;
        float cut = gone < 0.36f ? 6 + 20 * gone : 18;   /* (broken off) */
        th_box(f, -11 + 3.9f * (float)k, 3, -9, 2.7f, 1, cut, ST_WOOD, own + 10 + k);
    }
    for (int k = 0; k < 3; k++)
        th_box(f, -11 + 9.6f * (float)k, 0, -9, 2.7f, 1, 18, ST_WOOD, own + 20 + k);
}
static void th_thing(const ct_scene *sc, int kind, float X, float Y, float turn, float sink, int own)
{
    float g_ = s3d_floor_at(sc, X, Y), y = g_ - sink, z = Y + g_, s = th_hash(own, 1, 2) > 0.5f ? 1.0f : -1.0f;
    th_frame f;
    switch (kind) {
    case S3D_PALLET:
        f = th_turned(X, y, z, turn, 0.05f * s, 0.04f * s);
        th_pallet(&f, own);
        break;
    case S3D_PALLET_UP:       /* against the wall */
        f = th_turned(X, y + 8.6f, z + 4.0f, 0.10f * s, 1.25f, 0);
        th_pallet(&f, own);
        break;
    case S3D_PALLETS:
        for (int k = 0; k < 3; k++) {
            f = th_turned(X + s * (float)k, y + 4.1f * (float)k, z, turn * 0.3f + 0.16f * s * (float)k, 0, 0);
            th_pallet(&f, own + 31 * k);
        }
        break;
    case S3D_CRATE:
        f = th_turned(X, y, z, turn * 0.4f, 0, 0);
        th_box(&f, -6, 0, -5.5f, 12, 11, 11, ST_CRATE, own);
        if (own & 2) {
            f = th_turned(X + 1.5f * s, y + 11, z, turn * 0.4f + 0.5f, 0, 0);
            th_box(&f, -4.5f, 0, -4, 9, 8, 8, ST_CRATE, own + 7);
        }
        break;
    case S3D_CARTON:          /* open, its flaps hang */
        f = th_turned(X, y, z, turn * 0.5f, 0, 0);
        th_box(&f, -5, 0, -4, 10, 7, 1, ST_CARTON, own), th_box(&f, -5, 0, 3, 10, 7, 1, ST_CARTON, own + 1);
        th_box(&f, -5, 0, -3, 1, 7, 6, ST_CARTON, own + 2), th_box(&f, 4, 0, -3, 1, 7, 6, ST_CARTON, own + 3);
        th_box(&f, -4, 0, -3, 8, 2, 6, ST_DARK, own);
        f = th_turned(f.at[0] + 4 * f.z[0], y + 6.8f, f.at[2] + 4 * f.z[2], turn * 0.5f, 0.85f, 0);
        th_box(&f, -5, 0, 0, 10, 0.5f, 4, ST_CARTON, own + 4);
        break;
    case S3D_CHAIR:           /* on its side, a leg short */
        f = th_turned(X, y + 4.4f, z, turn, 0, 1.45f * s);
        th_box(&f, -4.5f, 0, -4.5f, 9, 1.4f, 9, ST_WOOD, own);
        th_box(&f, -4.5f, -7, -4.5f, 1.4f, 7, 1.4f, ST_WOOD, own + 1), th_box(&f, 3.1f, -7, -4.5f, 1.4f, 7, 1.4f, ST_WOOD, own + 2);
        th_box(&f, -4.5f, -7, 3.1f, 1.4f, 7, 1.4f, ST_WOOD, own + 3), th_box(&f, 3.1f, -2.5f, 3.1f, 1.4f, 2.5f, 1.4f, ST_WOOD, own + 4);
        th_box(&f, -4.5f, 1.4f, -4.5f, 1.4f, 9, 1.4f, ST_WOOD, own + 5), th_box(&f, 3.1f, 1.4f, -4.5f, 1.4f, 9, 1.4f, ST_WOOD, own + 6);
        th_box(&f, -3.1f, 8, -4.3f, 6.2f, 2, 1, ST_WOOD, own + 7), th_box(&f, -3.1f, 4.5f, -4.3f, 4.0f, 2, 1, ST_WOOD, own + 8);
        break;
    case S3D_TABLE:           /* down on the corner its leg went from */
        f = th_turned(X, y + 7.5f, z, turn, 0.20f, 0.36f * s);
        th_box(&f, -11, 0, -7, 22, 1.5f, 14, ST_WOOD, own);
        for (int k = 0; k < 4; k++)
            if (k != (s > 0 ? 2 : 3))
                th_box(&f, k & 1 ? 8.5f : -10.5f, -10, k & 2 ? 4.5f : -6.5f, 1.8f, 10, 1.8f, ST_WOOD, own + k);
        break;
    case S3D_COUCH:
        f = th_turned(X, y, z, turn * 0.5f, 0, 0.07f * s);
        th_box(&f, -13, 1, -5.5f, 26, 5, 11, ST_CLOTH, own), th_box(&f, -13, 6, -5.5f, 26, 8, 3.5f, ST_CLOTH, own);
        th_box(&f, -15.5f, 1, -5.5f, 3.5f, 9, 11.5f, ST_CLOTH, own), th_box(&f, 12, 1, -5.5f, 3.5f, 9, 11.5f, ST_CLOTH, own);
        th_box(&f, -11.5f, 6, -1.8f, 11, 2.2f, 7, ST_CLOTH, own + 2);
        f = th_turned(X + 6, y + 6.2f, z + 2, turn * 0.5f + 0.5f, 0.35f, 0.15f);
        th_box(&f, -5, 0, -3, 10.5f, 2.2f, 7, ST_CLOTH, own + 4);
        break;
    case S3D_DRAWERS:
        f = th_turned(X, y, z, turn * 0.3f, 0, 0.10f * s);
        th_box(&f, -7.5f, 0, -4, 15, 16, 8, ST_DRAWER, own);
        th_box(&f, -6.5f, 5.8f, 3, 13, 1, 5.5f, ST_WOOD, own + 1), th_box(&f, -6.5f, 5.8f, 8, 13, 4, 1, ST_DRAWER, own + 1);
        th_box(&f, -6.5f, 6.8f, 4, 1, 3, 4, ST_WOOD, own + 2), th_box(&f, 5.5f, 6.8f, 4, 1, 3, 4, ST_WOOD, own + 3);
        break;
    case S3D_MATTRESS:
        f = th_turned(X, y + 0.5f, z + 5, 0.06f * s, -0.36f, 0.05f * s);
        th_box(&f, -8, 0, -3, 16, 23, 3.5f, ST_TICK, own);
        break;
    }
}

/* Built again when what there is has changed. */
static void sewer_things(const ct_scene *sc)
{
    static uint32_t was;
    static int had;
    float q[6];
    if (!sc->sewer || sc->mode != CT_SCENE_FIELD) {
        if (had)
            models_free();
        had = 0, was = 0;
        return;
    }
    if (g.m_ni && !had)   /* (a pack's own) */
        return;
    uint32_t sign = 2166136261u ^ sc->map_id ^ (uint32_t)sc->map_generation << 12;
    int n = 0;
    for (; s3d_sewer_thing(sc, n, q); n++)
        sign = (sign ^ (uint32_t)(int)(q[0] * 7 + q[1] * 131 + q[2])) * 16777619u;
    for (int k = 0; k < 4; k++)
        sign = (sign ^ (uint32_t)(uint16_t)(&sc->prop[0][0])[k]) * 16777619u;
    if (had && g.m_ni && sign == was)
        return;
    was = sign, th_nv = th_ni = 0;
    for (int k = 0; s3d_sewer_thing(sc, k, q); k++)
        th_thing(sc, (int)q[2], q[0], q[1], q[3], q[4], (int)q[5]);
    for (int k = 0; k < sc->n_lights; k++) {
        const ct_scene_light *l = &sc->light[k];
        float gl = s3d_floor_at(sc, l->x, l->y);
        th_frame f = th_turned(l->x, gl, (float)l->y + gl, (float)k, 0, 0);
        if (l->way == CT_LIGHT_BARREL)
            th_round(&f, 6.2f, 15, ST_RUST, 40 + k, 1);
    }
    if (sc->prop[0][0]) {
        float gl = s3d_floor_at(sc, sc->prop[0][0], sc->prop[0][1]);
        th_frame f = th_turned(sc->prop[0][0], gl, (float)sc->prop[0][1] + gl - 5, 0.45f, 0, 0);
        th_box(&f, -6, 0, -5.5f, 12, 11, 11, ST_WHITE, 3);
    }
    if (sc->prop[1][0]) {
        float gl = s3d_floor_at(sc, sc->prop[1][0], sc->prop[1][1]);
        th_frame f = th_turned(sc->prop[1][0], gl, (float)sc->prop[1][1] + gl - 2, 0, 0, 0);
        th_round(&f, 2.8f, 9, ST_CAN, 3, 0);
    }
    hd2d_mpart part = {.first = 0, .count = th_ni, .tex = -1, .cutout = 0, .color = {1, 1, 1, 1}};
    hd2d_models m = {.v = th_v, .idx = th_i, .part = &part, .nv = th_nv, .ni = th_ni, .nparts = 1};
    models_upload(&m);
    had = g.m_ni > 0;
}
