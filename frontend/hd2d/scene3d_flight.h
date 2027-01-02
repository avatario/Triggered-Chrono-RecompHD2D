/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stairs to the side (part of the 3D view, included by scene3d.c): the
 * original draws them as a band that climbs across the picture, a row up for
 * every px along. Raised as steep as they are (scene3d_levels.h) that band is
 * a straight flight, as deep everywhere: built here in one piece, its steps
 * where its picture has their dark lines, the wall behind it, its front. */

/* The picture of a flight at map px column X, where people walk on it. */
static int flight_px(const ct_scene *s, int k, int X, float h, int *l, int *ty)
{
    int x = X >> 3, y = (int)((0.5f * (flight[k].back + flight[k].front) - h) / 8);
    for (int go = 0; go < 7; go++) {
        int v = y + (go & 1 ? -(go + 1) / 2 : go / 2);
        if (v < 0 || v >= 2 * s->map_h || lv_kind[v][x] != stairs[k].kind || lv_reg[v][x] != k + 1)
            continue;
        for (*l = 1; *l >= 0; --*l)
            if (layer_of(s, *l) && spots[*l][v][x].kind == '_' && coverage(s, *l, x, v) >= 60 &&
                !plain_dark(s, layer_of(s, *l), layer_of(s, *l)->tiles[v * CT_SCENE_STRIDE + x])) {
                *ty = v;
                return 1;
            }
    }
    return 0;
}

static void flight_quad(build_ctx *c, int l, int X, int ty, float q[4][3], float v0, float dv, float nx, float nz)
{
    const int at = c->m->nv;
    emit_patch(c, l, X >> 3, ty, q, (float)(X & 7), 0, 1);
    uint16_t e = layer_of(c->s, l)->tiles[ty * CT_SCENE_STRIDE + (X >> 3)];
    for (int j = 0; at < c->m->nv && j < 4; j++) {
        s3d_vertex *w = &c->m->v[at + j];
        float u = (float)(X & 7) + (j & 1 ? 0.96f : 0.04f), v = v0 + (j >> 1 ? dv - 0.04f : 0.04f);
        w->u = e & 0x4000 ? 8 - u : u, w->v = e & 0x8000 ? 8 - v : v;
        w->side = nx, w->up = nz + 4;
    }
}

/* The one down through an opening. */
static void emit_shaft(build_ctx *c, int k)
{
    const ct_scene *s = c->s;
    int west = stairs[k].kind == L_WEST, x0 = 8 * shaft[k].x0, x1 = 8 * shaft[k].x1 + 8, y0 = shaft[k].y0;
    int bare = west ? shaft[k].x1 - 1 : shaft[k].x0, steps = y0 + 3;   /* (tiles: boards alone; where steps are seen) */
    float back = flight[k].back, front = flight[k].front, now = 0;
    const int open = shaft[k].open, wide = open ? 8 : 5;
    const float deep = -52, each = (float)wide;
    for (int i = 0; i < x1 - x0; i++) {
        int X = west ? x0 + i : x1 - 1 - i;
        float a = (float)X, b = a + 1, was = now;
        /* Before the first step a sill, level with the floor. */
        int sill = i < 8, n = (i - 8) % wide, src = sill ? i : open ? n : 8 + n + 1;
        if (!sill && !n)
            now -= each;
        int S = west ? x0 + src : x1 - 1 - src, m = open || (sill && coverage(s, 0, S >> 3, y0) >= 40) ? 0 : 1, row = open ? y0 : sill ? m ? y0 + 2 : y0 : steps;
        for (float z = back; z < front; z += 8) {
            float d = fminf(8, front - z), q[4][3] = {{a, now, z}, {b, now, z}, {a, now, z + d}, {b, now, z + d}};
            flight_quad(c, m, S, row, q, 0, d, 0, 0);
            if (now < was) {
                float at = west ? a : b, up[4][3] = {{at, was, west ? z + d : z}, {at, was, west ? z : z + d}, {at, now, west ? z + d : z}, {at, now, west ? z : z + d}};
                flight_quad(c, m, S, open ? y0 + 1 : steps, up, 0, each, west ? 0.98f : -0.98f, 0);
            }
        }
        for (int r = 0; (float)-8 * (float)r > deep; r++) {   /* the boards behind it */
            float h = -8.0f * (float)r, low = fmaxf(h - 8, deep), q[4][3] = {{a, h, back}, {b, h, back}, {a, low, back}, {b, low, back}};
            if (h <= now - 8)
                break;
            flight_quad(c, 1, 8 * (bare + (X >> 3 & 1)) + (X & 7), r < 4 ? y0 + r : y0 + 2 + (r & 1), q, 0, h - low, 0, 0.98f);
        }
    }
    /* Its far end. */
    for (int r = 0; (float)-8 * (float)r > deep; r++)
        for (int i = 0; (float)i < front - back; i++) {
            float at = west ? (float)x1 : (float)x0, h = -8.0f * (float)r, low = fmaxf(h - 8, deep), z = west ? back + (float)i : front - (float)i, z1 = west ? z + 1 : z - 1;
            float q[4][3] = {{at, h, z}, {at, h, z1}, {at, low, z}, {at, low, z1}};
            flight_quad(c, 1, 8 * (bare + (i >> 3 & 1)) + (i & 7), r < 4 ? y0 + r : y0 + 2 + (r & 1), q, 0, h - low, west ? -0.98f : 0.98f, 0);
        }
}

/* Where the dark cuts a flight off its picture has no steps there: as further up. */
static int flight_col(const ct_scene *s, int k, int X)
{
    const ct_scene_layer *L = layer_of(s, 0);
    int x0 = 8 * stairs[k].x0, w = 8 * (stairs[k].x1 - stairs[k].x0 + 1), west = stairs[k].kind == L_WEST;
    for (int go = 0; flight[k].cut && L && go < 8; go++) {
        float t = ((float)(X - x0) + 0.5f) / (float)w, h = flight[k].la + (flight[k].lb - flight[k].la) * (west ? 1 - t : t);
        int y = (int)((0.5f * (flight[k].back + flight[k].front) - h) / 8), to = X + (west ? -16 : 16);
        if (y < 0 || y + 1 >= 2 * s->map_h || to < x0 || to >= x0 + w ||
            !(plain_dark(s, L, L->tiles[y * CT_SCENE_STRIDE + (X >> 3)]) || plain_dark(s, L, L->tiles[(y + 1) * CT_SCENE_STRIDE + (X >> 3)])))
            break;
        X = to;
    }
    return X;
}

static void emit_flight(build_ctx *c, int k)
{
    const ct_scene *s = c->s;
    if (flight[k].on == 2) {
        emit_shaft(c, k);
        return;
    }
    static float lum[8 * T], h[8 * T + 1];   /* (the slope's height) */
    int x0 = 8 * stairs[k].x0, x1 = 8 * stairs[k].x1 + 8, west = stairs[k].kind == L_WEST, dark = 0, l, ty;
    float la = flight[k].la, lb = flight[k].lb, back = flight[k].back, front = flight[k].front;
    for (int X = x0; X < x1; X++) {
        float t = ((float)(X - x0) + 0.5f) / (float)(x1 - x0), rgb[3];
        h[X] = la + (lb - la) * (west ? 1 - t : t), lum[X] = -1;
        int P = flight_col(s, k, X);
        t = ((float)(P - x0) + 0.5f) / (float)(x1 - x0);
        if (flight_px(s, k, P, la + (lb - la) * (west ? 1 - t : t), &l, &ty) && map_pixel(s, layer_of(s, l), P, 8 * ty + 4, rgb))
            lum[X] = 0.3f * rgb[0] + 0.55f * rgb[1] + 0.15f * rgb[2];
    }
    static uint8_t riser[8 * T];
    for (int X = x0; X < x1; X++) {
        float m = 0, n = 0;
        for (int j = -4; j <= 4; j++)
            if (X + j >= x0 && X + j < x1 && lum[X + j] >= 0)
                m += lum[X + j], n++;
        riser[X] = lum[X] >= 0 && n > 0 && lum[X] < 0.8f * m / n;
        dark += riser[X] && (X == x0 || !riser[X - 1]);
    }
    if (dark < 2) {
        for (int X = x0; X < x1; X++)
            riser[X] = (X - x0) % 6 == 0;
        dark = (x1 - x0 + 5) / 6;
    }
    /* Each step as high as the next, whatever its tread. */
    float each = (lb - la) / (float)dark, now = la;
    for (int i = 0; i < x1 - x0; i++) {
        int X = west ? x1 - 1 - i : x0 + i, before = west ? X + 1 : X - 1;
        float was = now;
        if (riser[X] && (!i || !riser[before]))
            now += each;
        int P = flight_col(s, k, X);
        if (!flight_px(s, k, P, la + (lb - la) * ((float)(west ? x1 - 1 - P : P - x0) + 0.5f) / (float)(x1 - x0), &l, &ty))
            continue;
        float a = (float)X, b = a + 1, low = west ? b : a;
        for (float z = back; z < front; z += 8) {
            float d = fminf(8, front - z), tread[4][3] = {{a, now, z}, {b, now, z}, {a, now, z + d}, {b, now, z + d}};
            flight_quad(c, l, P, ty, tread, 0, d, 0, 0);
            if (now > was) {     /* the step's own front, towards its foot */
                float up[4][3] = {{low, now, west ? z + d : z}, {low, now, west ? z : z + d}, {low, was, west ? z + d : z}, {low, was, west ? z : z + d}};
                flight_quad(c, l, P, ty, up, 0, fminf(8, now - was), west ? 0.98f : -0.98f, 0);
            }
        }
        /* Its open side: the ends of the steps, and in their shade what bears them. */
        int shade = P, sl, sy;
        for (int j = 0; j < 9 && !riser[shade]; j++)
            shade = P + (j & 1 ? -(j + 1) / 2 : j / 2 + 1), shade = shade < x0 ? x0 : shade >= x1 ? x1 - 1 : shade;
        int dim = flight_px(s, k, shade, h[shade], &sl, &sy);
        for (float y = now; y > la;) {
            int edge = y > now - 2.5f || !dim;
            float d = fminf(edge && dim ? 2.5f : 8, y - la), q[4][3] = {{a, y, front}, {b, y, front}, {a, y - d, front}, {b, y - d, front}};
            flight_quad(c, edge ? l : sl, edge ? P : shade, edge ? ty : sy, q, 0, d, 0, 0.98f);
            y -= d;
        }
        /* The wall's part of its tiles: what the picture has over the steps. */
        int top = flight[k].top[X >> 3], m;
        for (int y = top; y >= 0 && y < 2 * s->map_h; y++) {
            float h1 = back - (float)(8 * y), h0 = fmaxf(h1 - 8, now);
            if (h1 <= now + 0.1f)
                break;
            for (m = 1; m >= 0 && !(layer_of(s, m) && spots[m][y][X >> 3].kind == '_' && coverage(s, m, X >> 3, y) >= 48); m--)
                ;
            if (m < 0)
                break;
            float q[4][3] = {{a, h1, back}, {b, h1, back}, {a, h0, back}, {b, h0, back}};
            flight_quad(c, m, X, y, q, 0, h1 - h0, 0, 0.98f);
        }
    }
    /* Its banister, where the dark drawn over its picture cuts it: it goes on as it came. */
    for (int m = 0; m < 2; m++)
        for (int x = stairs[k].x0 + 1; x < stairs[k].x1 && layer_of(s, m); x++) {
            int d = west ? 1 : -1, v = 2 * s->map_h - 1;
#define RAIL(u_, v_) ((v_) >= 0 && (v_) < 2 * s->map_h && spots[m][v_][u_].kind == 'f' && spots[m][v_][u_].loose == 2 && coverage(s, m, u_, v_) > 4)
            while (v >= 0 && !(RAIL(x, v) && spots[m][v][x].z == (int)front))
                v--;
            if (v < 1 || v + 1 >= 2 * s->map_h || RAIL(x, v + 1) || !RAIL(x - d, v) || !(RAIL(x + d, v + 1) || RAIL(x + d, v + 2)))
                continue;
            static const float R[3] = {1, 0, 0}, D[3] = {0, -1, 0};
            float o[3] = {8.0f * (float)x, front - 8.0f * (float)(v + 1), front};
            emit_tile(c, m, x - d, v, o, R, D, S3D_N_SOUTH, S3D_RAISED);
#undef RAIL
        }
}

/* Whoever is on a flight goes up the middle of it: how far back or forward
   of where the picture has them (the height is right already). */
static float flight_middle(float x, float y, int *on)
{
    *on = 0;
    for (int k = 0; k < MAX_STAIRS; k++) {
        if (!flight[k].on)
            continue;
        float x0 = 8.0f * (float)stairs[k].x0, x1 = 8.0f * (float)stairs[k].x1 + 8, t = (x - x0) / (x1 - x0);
        if (x < x0 - 24 || x > x1 + 24)
            continue;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float h = flight[k].la + (flight[k].lb - flight[k].la) * (stairs[k].kind == L_WEST ? 1 - t : t), z = y + h;
        if (flight[k].on == 2)
            z = y + fminf(0, 8 - (stairs[k].kind == L_WEST ? x - x0 : x1 - x));
        if (z < flight[k].back - 4 || z > flight[k].front + 4)
            continue;
        float in = x < x0 ? (x - x0 + 24) / 24 : x > x1 ? (x1 + 24 - x) / 24 : 1;
        float off = 0.5f * (flight[k].back + flight[k].front) + 1 - z;
        *on = x > x0 && x < x1;
        return in * (off > 3 ? off - 3 : off < -3 ? off + 3 : 0);
    }
    return 0;
}

/* Is object k on stairs that lead out of sight? */
int s3d_leaving(const ct_scene *s, int k)
{
    int on = 0;
    if (ctx_ok && shaped && have_levels && !have_terrain && k >= 0 && k < s->n_objects)
        flight_middle((float)s->object[k].x, (float)s->object[k].y, &on);
    return on;
}
