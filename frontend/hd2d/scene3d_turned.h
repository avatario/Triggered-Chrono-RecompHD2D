/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Small things made solid out of their own picture (part of the 3D view,
 * included by scene3d.c): round ones (pots, barrels, bowls: CT_SHAPE_TURNED,
 * CT_SHAPE_TURNED_FOOT, CT_SHAPE_TURNED_WIDE), as if on a lathe, the outline
 * turned about its middle and the picture laid round it; flat ones
 * (CT_SHAPE_SLAB: books, plates) get a thickness where they lie. */



static int map_color(const ct_scene *s, const ct_scene_layer *L, int x, int y);
static int is_turned(char k) { return k == CT_SHAPE_TURNED || k == CT_SHAPE_TURNED_FOOT || k == CT_SHAPE_TURNED_WIDE || k == CT_SHAPE_CHAIR; }

static char kind_at(const ct_scene *s, int l, int x, int y)
{
    const ct_scene_layer *L = layer_of(s, l);
    return x >= 0 && y >= 0 && x < 2 * s->map_w && y < 2 * s->map_h && L && L->shapes ? L->shapes[y * CT_SCENE_STRIDE + x] : 0;
}

/* What the thing whose foot is on tile (x, y) stands on. */
static float turned_floor(const ct_scene *s, int l, int x, int y, float X, float Y)
{
    const spot *o = &spots[!l][y][x];
    for (int k = 0; k < 4 && o->kind == 'f' && y > 0; k++)   /* (its front: on the top behind that) */
        o = &spots[!l][--y][x];
    return o->kind && strchr("tbwhP", o->kind) ? (float)o->h : ground_at(s, X, Y);
}

/* A thing painted together with the dark floor round it: cut[v][u] is 1 where
   that floor is, all the dark that reaches the picture's edge. None for one
   that is cut out already. */
enum { CUT = 48 };
static uint8_t cut_floor[CUT][CUT];
static void find_cut(const ct_scene *s, const ct_scene_layer *L, int x0, int y0, int W, int H)
{
    memset(cut_floor, 0, sizeof cut_floor);
    int bare = 0;
    if (W > CUT || H > CUT)
        return;
    for (int v = 0; v < H; v++)
        for (int u = 0; u < W; u++) {
            float rgb[3];
            if (!map_pixel(s, L, x0 + u, y0 + v, rgb)) {
                bare++;
                cut_floor[v][u] = 1;
            } else if (0.3f * rgb[0] + 0.55f * rgb[1] + 0.15f * rgb[2] < 0.125f)
                cut_floor[v][u] = u == 0 || v == 0 || u == W - 1 || v == H - 1 ? 1 : 2;
        }
    for (int again = 1; again;) {
        again = 0;
        for (int v = 1; v < H - 1; v++)
            for (int u = 1; u < W - 1; u++)
                if (cut_floor[v][u] == 2 && (cut_floor[v][u - 1] == 1 || cut_floor[v][u + 1] == 1 || cut_floor[v - 1][u] == 1 || cut_floor[v + 1][u] == 1))
                    cut_floor[v][u] = 1, again = 1;
    }
    if (5 * bare > W * H)   /* (cut out already) */
        memset(cut_floor, 0, sizeof cut_floor);
}

/* One round thing, its picture in tiles [x0, x1) x [y0, y1). */
static void emit_turned(build_ctx *c, int l, int x0, int y0, int x1, int y1)
{
    enum { MOST = 96 };
    const ct_scene *s = c->s;
    const ct_scene_layer *L = layer_of(s, l);
    int a[MOST], b[MOST], W = 8 * (x1 - x0), H = 8 * (y1 - y0), top = -1, low = -1;
    if (H > MOST || W > MOST)
        return;
    find_cut(s, L, 8 * x0, 8 * y0, W, H);
#define BARE(U_, V_) (map_color(s, L, 8 * x0 + (U_), 8 * y0 + (V_)) < 0 || ((U_) < CUT && (V_) < CUT && cut_floor[V_][U_] == 1))
    for (int v = 0; v < H; v++) {        /* each row's first and last px */
        a[v] = W, b[v] = -1;
        for (int u = 0; u < W; u++)
            if (!BARE(u, v))
                a[v] = u < a[v] ? u : a[v], b[v] = u;
        if (b[v] >= 0)
            low = v, top = top < 0 ? v : top;
    }
    if (top < 0 || low - top < 2)
        return;
    for (int v = top + 1; v <= low; v++)
        if (b[v] < 0)
            a[v] = a[v - 1], b[v] = b[v - 1];
    /* Its middle: that of its rows, a wide one counting for more. */
    float sum = 0, all = 0, widest = 0;
    for (int v = top; v <= low; v++) {
        float w = (float)(b[v] - a[v] + 1);
        sum += w * 0.5f * (float)(a[v] + b[v] + 1), all += w;
        widest = w > widest ? w : widest;
    }
    float mid = roundf(2 * sum / all) / 2, half[MOST];
    for (int v = top; v <= low; v++) {
        float e = fminf(mid - (float)a[v], (float)(b[v] + 1) - mid), far_ = fmaxf(mid - (float)a[v], (float)(b[v] + 1) - mid);
        half[v] = fmaxf(0.5f * (e + far_), 0.5f);
    }
    /* Its rim: as far down as the outline opens quickly. */
    int rim = top;
    while (rim < low - 1 && rim - top < 5 && half[rim + 1] > half[rim] + 0.4f)
        rim++;
    float q = fminf(fmaxf((float)(rim - top) / half[rim], 0.16f), 0.5f);
    int foot = low - (int)lroundf(q * half[low - (low - top > 3 ? 2 : 0)]);
    if (foot <= rim)
        foot = rim + 1 > low ? low : rim + 1;
    int tall = foot - rim;
    float X = (float)(8 * x0) + mid, Y = (float)(8 * y0 + foot) + 0.5f, g = turned_floor(s, l, (int)X >> 3, (int)Y >> 3, X, Y), Z = Y + g;
    int N = (int)ceilf(2 * 3.14159f * 0.5f * widest / 1.1f);
    N = N < 12 ? 12 : N > 96 ? 96 : N;
#define TEXEL(U_, V_) do {                                                                                                \
        int pu = (int)floorf(U_), pv = (V_) < top ? top : (V_) > low ? low : (V_);                                          \
        for (int go = 0; go < W && (pu < 0 || pu >= W || BARE(pu, pv)); go++)              \
            pu += pu < mid ? 1 : -1;                                                                                     \
        int at = c->m->nv;                                                                                               \
        emit_patch(c, l, x0 + (pu >> 3), y0 + (pv >> 3), p, (float)(pu & 7), (float)(pv & 7), 1);                            \
        for (int k = 0; at < c->m->nv && k < 4; k++)                                                                     \
            c->m->v[at + k].side = n[k][0], c->m->v[at + k].up = n[k][1] + 4;                                                   \
    } while (0)
    for (int r = 0; r < tall; r++) {     /* round it, a row of px at a time */
        float h1 = (float)(tall - r), h0 = h1 - 1, R1 = half[rim + r], R0 = half[rim + r + 1 > foot ? foot : rim + r + 1];
        for (int i = 0; i < N; i++) {
            float p[4][3], n[4][2];
            for (int k = 0; k < 4; k++) {
                float t = 6.2831853f * (float)(i + (k & 1)) / (float)N, R = k >> 1 ? R0 : R1;
                p[k][0] = X + R * sinf(t), p[k][1] = g + (k >> 1 ? h0 : h1), p[k][2] = Z + R * cosf(t);
                n[k][0] = sinf(t), n[k][1] = cosf(t);
            }
            float t = 6.2831853f * ((float)i + 0.5f) / (float)N, R = 0.5f * (R0 + R1);
            float u = mid + (R - 0.5f) * sinf(t);
            TEXEL(u, rim + r + (int)lroundf(q * R * fabsf(cosf(t))));
        }
    }
    int R = (int)ceilf(half[rim]);       /* and its top, or what is in it */
    for (int j = -R; j < R; j++)
        for (int i = -R; i < R; i++) {
            if (hypotf((float)i + 0.5f, (float)j + 0.5f) > half[rim])
                continue;
            float p[4][3], n[4][2] = {{0}};
            for (int k = 0; k < 4; k++)
                p[k][0] = X + (float)(i + (k & 1)), p[k][1] = g + (float)tall, p[k][2] = Z + (float)(j + (k >> 1));
            TEXEL(mid + (float)i + 0.5f, rim + (int)lroundf(q * ((float)j + 0.5f)));
        }
#undef TEXEL
#undef BARE
}

static void emit_chair(build_ctx *c, int x0, int y1);
/* The tile (x, y) of layer l is a round thing's: the whole of it, once. */
static void emit_round(build_ctx *c, int l, int x, int y)
{
    const ct_scene *s = c->s;
    if (turned[l][y][x] != 1)
        return;
    int x0 = x & ~1, x1 = x0 + 2, y0 = y & ~1, y1 = y0;
    if (kind_at(s, l, x, y) == CT_SHAPE_CHAIR) {
        y1 = y0 + 4;
        for (int v = y0; v < y1; v++)
            turned[l][v][x0] = turned[l][v][x0 + 1] = 2;
        emit_chair(c, x0, y1);
        return;
    }
    if (kind_at(s, l, x, y) == CT_SHAPE_TURNED_WIDE) {
        for (int go = 1; go;) {          /* all that touches it */
            go = 0;
            y1 = y1 < y0 + 2 ? y0 + 2 : y1;
            for (int v = y0; v < y1; v++) {
                while (x0 > 0 && kind_at(s, l, x0 - 1, v) == CT_SHAPE_TURNED_WIDE)
                    x0--, go = 1;
                while (kind_at(s, l, x1, v) == CT_SHAPE_TURNED_WIDE)
                    x1++, go = 1;
            }
            for (int u = x0; u < x1; u++) {
                while (y0 > 0 && kind_at(s, l, u, y0 - 1) == CT_SHAPE_TURNED_WIDE)
                    y0--, go = 1;
                while (kind_at(s, l, u, y1) == CT_SHAPE_TURNED_WIDE)
                    y1++, go = 1;
            }
        }
    } else {
        while (y1 < 2 * s->map_h && is_turned(kind_at(s, l, x0, y1)))
            if (kind_at(s, l, x0, y1++) == CT_SHAPE_TURNED_FOOT)
                break;
    }
    for (int v = y0; v < y1; v++)
        for (int u = x0; u < x1; u++)
            turned[l][v][u] = 2;
    emit_turned(c, l, x0, y0, x1, y1);
}

/* The tile (x, y) lies there as a thing some px thick: its picture again and again below itself. */
static void emit_slab(build_ctx *c, int l, int x, int y, float h)
{
    static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1};
    for (int k = 0; k <= 5; k++) {
        float up = h + 0.3f + 0.5f * (float)k, o[3] = {8.0f * (float)x, up, 8.0f * (float)y + h + 0.3f};
        emit_tile(c, l, x, y, o, X, Z, S3D_N_UP, S3D_RAISED);
    }
}
