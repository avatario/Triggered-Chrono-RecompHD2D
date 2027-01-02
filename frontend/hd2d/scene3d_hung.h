/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What hangs (part of the 3D view, included by scene3d.c): an axe head on a
 * chain, two objects of the game's, as solids. The head is its own picture
 * with a body to it, thickest in its middle, sharp all round, and turns a
 * little; the chain is links, one across the other, always as many: it goes
 * up and down with the head, in one piece. */
enum { HUNG_W = 64, HUNG_H = 112, HUNG_FOOT = 104 };
typedef struct { uint32_t tile; uint8_t u, v, ink, on; } hung_px;
static hung_px hung[HUNG_H][HUNG_W];

static void hung_put(const uint16_t *chr, uint32_t tile, int row, int col, int X, int Y)
{
    unsigned p = chr[row & 7], q = chr[(row & 7) + 8], b = 7u - (unsigned)(col & 7);
    unsigned i = (p >> b & 1) | (p >> (8 + b) & 1) << 1 | (q >> b & 1) << 2 | (q >> (8 + b) & 1) << 3;
    if (i && X >= 0 && X < HUNG_W && Y >= 0 && Y < HUNG_H && !hung[Y][X].on)
        hung[Y][X] = (hung_px){tile, (uint8_t)(col & 7), (uint8_t)(row & 7), (uint8_t)i, 1};
}

/* Object k's picture, px by px; how many. What is before the rest comes first. */
static int hung_read(const ct_scene *s, int k, int foot_sy, int parts)
{
    const ct_scene_object *o = &s->object[k];
    const uint32_t as = S3D_OBJ | (uint32_t)S3D_N_TERRAIN << S3D_NORMAL_SHIFT | S3D_RAISED;
    memset(hung, 0, sizeof hung);
    for (int j = 0; parts && j < o->n_parts; j++)
        for (int t = 0; t < 4; t++)
            for (int i = 0; i < 64; i++)
                hung_put(&s->part_chr[k * CT_SCENE_PART_WORDS + (4 * j + t) * 16], (uint32_t)((k * CT_SCENE_MAX_PARTS + j) * 4 + t) | S3D_PART | as,
                         i >> 3, i & 7, o->part[j].dx + (t & 1) * 8 + (i & 7) + HUNG_W / 2, o->part[j].dy + (t >> 1) * 8 + (i >> 3) + HUNG_FOOT);
    for (int from = -1; !parts;) {
        int e = 128, x, y, size;
        for (int j = 0; j < o->n_pieces; j++)
            if ((o->piece[j] & 127) > from && (o->piece[j] & 127) < e)
                e = o->piece[j] & 127;
        if (e > 127)
            break;
        from = e;
        if (!oam_visible(s, e, &x, &y, &size))
            continue;
        uint16_t w1 = s->oam[2 * e + 1];
        for (int v = 0; v < size; v++)
            for (int u = 0; u < size; u++) {
                int row = w1 & 0x8000 ? size - 1 - v : v, col = w1 & 0x4000 ? size - 1 - u : u;
                int used = ((((w1 & 0xFF) >> 4) + (row >> 3)) << 4) | (((w1 & 0xF) + (col >> 3)) & 0xF);
                uint32_t a = (s->obj_chr[(w1 >> 8) & 1] + (uint32_t)used * 16) & S3D_ADDR_MASK;
                if (a <= S3D_ADDR_MASK - 15)
                    hung_put(&s->vram[a], a | (uint32_t)(w1 >> 9 & 7) << S3D_PAL_SHIFT | as, row, col,
                             s->camera_x + x + u - o->x + HUNG_W / 2, y + v - foot_sy + HUNG_FOOT);
            }
    }
    int n = 0;
    for (int y = 0; y < HUNG_H; y++)
        for (int x = 0; x < HUNG_W; x++) {
            hung[y][x].on &= abs(2 * x + 1 - HUNG_W) <= 33;   /* (a stray bit of another picture lies beside it) */
            n += hung[y][x].on;
        }
    return n;
}

/* One face of px d, its corners and normals given. */
static int hung_face(s3d_mesh *m, const hung_px *d, float c[4][3], float n[4][2], int all, float near_)
{
    if (s3d_emit_corners(m, c, d->tile, 0, 0))
        return 0;
    s3d_vertex *w = &m->v[m->nv - 4];
    for (int j = 0; j < 4; j++) {
        w[j].u = (float)d->u + (all ? j & 1 ? 0.96f : 0.04f : 0.5f);
        w[j].v = (float)d->v + (all ? j >> 1 ? 0.96f : 0.04f : 0.5f);
        w[j].side = n[j][0], w[j].up = n[j][1] + 4;
        w[j].near = near_;
    }
    return 1;
}

static void emit_head(s3d_mesh *m, float X, float Z, float base, float stretch, float turn, float near_)
{
    static float deep[HUNG_H + 1][HUNG_W + 1];
    const float C = cosf(turn), S = sinf(turn);
    for (int y = 0; y <= HUNG_H; y++)
        for (int x = 0; x <= HUNG_W; x++) {   /* how far the edge is from this corner */
            float far_ = 49;
            /* (0 where not all four px about it are its) */
            deep[y][x] = 0;
            if (!x || !y || x == HUNG_W || y == HUNG_H || !hung[y][x].on || !hung[y - 1][x].on || !hung[y][x - 1].on || !hung[y - 1][x - 1].on)
                continue;
            for (int v = y - 7; v < y + 7 && far_ > 0; v++)
                for (int u = x - 7; u < x + 7; u++) {
                    if (u >= 0 && v >= 0 && u < HUNG_W && v < HUNG_H && hung[v][u].on)
                        continue;
                    float a = u < x ? (float)(x - u - 1) : (float)(u - x), b = v < y ? (float)(y - v - 1) : (float)(v - y);
                    far_ = fminf(far_, a * a + b * b);
                }
            far_ = sqrtf(far_);
            deep[y][x] = far_ > 0 ? 0.55f + 0.62f * fminf(far_, 5.5f) : 0;
        }
    for (int y = 0; y < HUNG_H; y++)
        for (int x = 0; x < HUNG_W; x++) {
            if (!hung[y][x].on)
                continue;
            for (int back = 0; back < 2; back++) {
                float c[4][3], n[4][2], w = back ? -1.0f : 1.0f;
                for (int j = 0; j < 4; j++) {
                    int u = x + (j & 1), v = y + (j >> 1);
                    float a = (float)u - HUNG_W / 2, d = w * deep[v][u];
                    float gx = 0.5f * (deep[v][u < HUNG_W ? u + 1 : u] - deep[v][u ? u - 1 : u]), gy = 0.5f * (deep[v < HUNG_H ? v + 1 : v][u] - deep[v ? v - 1 : v][u]);
                    float q = 1 / sqrtf(1 + gx * gx + gy * gy);
                    c[j][0] = X + C * a + S * d, c[j][1] = base + (float)(HUNG_FOOT - v) * stretch, c[j][2] = Z + C * d - S * a;
                    n[j][0] = q * (C * -gx + S * w), n[j][1] = q * (C * w + S * gx);
                }
                if (!hung_face(m, &hung[y][x], c, n, 1, near_))
                    return;
                for (int j = 1; j <= 4; j++)
                    m->v[m->nv - j].up += 46;   /* (the shader's: 50 over, a blade of the chain's iron) */
            }
        }
}

/* ink: a dark px and a light one of it; foot: where its lowest link ends. */
static void emit_links(s3d_mesh *m, const hung_px ink[2], float X, float Z, float foot, float stretch, float turn, float near_)
{
    enum { ROUND = 12, SIDES = 6, LINKS = 22 };
    const float pitch = 4.3f, hw = 1.45f, hh = 2.35f, r = 0.72f;
    static float ring[ROUND + 1][2], round_[SIDES + 1][2], shut[ROUND + 1][SIDES + 1];   /* cos, sin */
    for (int i = 0; i <= ROUND && ring[0][0] == 0; i++)
        for (int e = 0; e <= SIDES; e++) {
            float t = 6.28319f * (float)i / ROUND, b = 6.28319f * ((float)e + 0.5f) / SIDES;
            shut[i][e] = fminf(fabsf(sinf(t)) * (0.55f - 0.45f * cosf(b)), 1);
            round_[e][0] = cosf(b), round_[e][1] = sinf(b);
            if (i)
                ring[i][0] = cosf(t), ring[i][1] = sinf(t);
        }
    ring[0][0] = 1;
    for (int k = 0; k < LINKS; k++) {
        float mid = foot + (1.5f + (float)k * pitch) * stretch, a = turn + (k & 1 ? 1.45f : 0.12f), C = cosf(a), S = sinf(a);
        for (int i = 0; i < ROUND; i++)
            for (int e = 0; e < SIDES; e++) {
                float c[4][3], n[4][2];
                for (int j = 0; j < 4; j++) {
                    float ct = ring[i + (j & 1)][0], st = ring[i + (j & 1)][1], out = round_[e + (j >> 1)][0], over = round_[e + (j >> 1)][1];
                    float u = (hw + r * out) * ct, h = (hh + r * out) * st, d = r * over;
                    c[j][0] = X + C * u + S * d, c[j][1] = mid + h * stretch, c[j][2] = Z + C * d - S * u;
                    n[j][0] = C * out * ct + S * over, n[j][1] = C * over - S * out * ct;
                }
                if (!hung_face(m, &ink[1], c, n, 0, near_))
                    return;
                /* (the shader's: 26 over, a link; in its px, how dark the next one keeps it) */
                s3d_vertex *w = &m->v[m->nv - 4];
                for (int j = 0; j < 4; j++)
                    w[j].up += 26, w[j].v = floorf(w[j].v) + 0.08f + 0.84f * shut[i + (j & 1)][e + (j >> 1)];
            }
    }
}

/* A round or even-sided thing: each row of its picture turned about its middle,
   the picture laid on from the front. lid: its top is seen, an ellipse. */
static int emit_spun(s3d_mesh *m, int form, float X, float Z, float base, float stretch, float near_)
{
    int a[HUNG_H], b[HUNG_H], top = -1, low = -1, lid = form == CT_FORM_BARREL;
    float half[HUNG_H + 1] = {0}, sum = 0, all = 0, widest = 1;
    for (int v = 0; v < HUNG_H; v++) {
        a[v] = HUNG_W, b[v] = -1;
        for (int u = 0; u < HUNG_W; u++)
            if (hung[v][u].on)
                a[v] = u < a[v] ? u : a[v], b[v] = u;
        if (b[v] < 0)
            continue;
        float w = (float)(b[v] - a[v] + 1);
        low = v, top = top < 0 ? v : top, sum += w * 0.5f * (float)(a[v] + b[v] + 1), all += w;
        widest = w > widest ? w : widest;
    }
    if (top < 0 || low - top < 3)
        return 0;
    for (int v = top + 1; v <= low; v++)
        if (b[v] < 0)
            a[v] = a[v - 1], b[v] = b[v - 1];
    float mid = roundf(2 * sum / all) / 2;
    for (int v = top; v <= low; v++)
        half[v] = 0.5f * (float)(b[v] - a[v] + 1);
    int rim = top;
    while (lid && rim < low - 1 && rim - top < 6 && half[rim + 1] > half[rim] + 0.4f)
        rim++;
    float q = lid ? fminf(fmaxf((float)(rim - top) / half[rim], 0.16f), 0.5f) : 0;
    /* (four sides: seen with a corner of its foot in front, which is its picture's lowest point) */
    int wide = top;
    for (int v = top; v <= low && form == CT_FORM_SPIRE; v++)
        wide = half[v] > half[wide] ? v : wide;
    if (form == CT_FORM_SPIRE)
        lid = 1, q = (float)(low - wide) / half[wide];
    int foot = form == CT_FORM_SPIRE ? wide + 1 : lid ? low - (int)lroundf(q * half[low - 2]) : low + 1, N = form == CT_FORM_GEM ? 6 : form == CT_FORM_SPIRE ? 4 : 24, fine = N < 24 ? (int)widest : 1;
    half[low + 1] = half[low];
    float off = X + mid - HUNG_W / 2, ground = base + (float)(HUNG_FOOT - (lid ? low + 1 : 0)) * stretch * (float)lid;
    for (int r = rim; r < foot; r++) {
        float R1 = form == CT_FORM_BARREL || r > top ? half[r] : 0, R0 = r + 1 < foot ? half[r + 1] : lid ? half[r] : 0.5f * half[r];
        float h1 = lid ? ground + (float)(foot - r) * stretch : base + (float)(HUNG_FOOT - r) * stretch, h0 = h1 - stretch;
        float flat = 1 / sqrtf(1 + (R0 - R1) * (R0 - R1));   /* (looks up or down where it narrows) */
        for (int i = 0; i < N * fine; i++) {
            float c[4][3], n[4][2], at[2][2];
            for (int e = 0; e < 2; e++) {
                int k = i + e;
                float t0 = 6.28319f * (float)(k / fine) / (float)N, t1 = 6.28319f * (float)(k / fine + 1) / (float)N, f = (float)(k % fine) / (float)fine;
                at[e][0] = sinf(t0) + (sinf(t1) - sinf(t0)) * f, at[e][1] = cosf(t0) + (cosf(t1) - cosf(t0)) * f;
            }
            float t = 6.28319f * ((float)(i / fine) + 0.5f) / (float)N;
            for (int j = 0; j < 4; j++) {
                float R = j >> 1 ? R0 : R1;
                c[j][0] = off + R * at[j & 1][0], c[j][1] = j >> 1 ? h0 : h1, c[j][2] = Z + R * at[j & 1][1];
                n[j][0] = flat * (fine > 1 ? sinf(t) : at[j & 1][0]), n[j][1] = flat * (fine > 1 ? cosf(t) : at[j & 1][1]);
            }
            float s = 0.5f * (at[0][0] + at[1][0]), d = 0.5f * (at[0][1] + at[1][1]), R = fmaxf(0.5f * (R0 + R1) - 0.5f, 0);
            int v = r + (int)lroundf(q * R * fabsf(d)), u = (int)floorf(mid + R * s);
            v = v > low ? low : v;
            for (int go = 1, from = u; go < 24 && (u < 0 || u >= HUNG_W || !hung[v][u].on); go++)   /* (the next there is) */
                u = from + (go & 1 ? go / 2 + 1 : -go / 2);
            if (u >= 0 && u < HUNG_W && hung[v][u].on && !hung_face(m, &hung[v][u], c, n, 0, near_))
                return 1;
        }
    }
    int R = form == CT_FORM_BARREL ? (int)ceilf(half[rim]) : 0;
    for (int j = -R; j < R; j++)
        for (int i = -R; i < R; i++) {
            if (hypotf((float)i + 0.5f, (float)j + 0.5f) > half[rim])
                continue;
            float c[4][3], n[4][2] = {{0}};
            for (int k = 0; k < 4; k++)
                c[k][0] = off + (float)(i + (k & 1)), c[k][1] = ground + (float)(foot - rim) * stretch, c[k][2] = Z + (float)(j + (k >> 1));
            int v = rim + (int)lroundf(q * ((float)j + 0.5f)), u = (int)floorf(mid + (float)i + 0.5f);
            v = v < top ? top : v;
            for (int go = 0; go < 40 && (u < 0 || u >= HUNG_W || !hung[v][u].on); go++)
                u += (float)u < mid ? 1 : -1;
            if (u >= 0 && u < HUNG_W && hung[v][u].on && !hung_face(m, &hung[v][u], c, n, 0, near_))
                return 1;
        }
    return 1;
}

/* A flat-sided thing: its picture as a plate so deep, its edge px going on over
   the sides; or (deep 0) lying on the floor as it is drawn. */
static int emit_plate(s3d_mesh *m, float X, float Z, float base, float stretch, float deep, float near_)
{
#define ON(u_, v_) ((u_) >= 0 && (v_) >= 0 && (u_) < HUNG_W && (v_) < HUNG_H && hung[v_][u_].on)
    for (int v = 0; v < HUNG_H; v++)
        for (int u = 0; u < HUNG_W; u++) {
            if (!ON(u, v))
                continue;
            float a = X + (float)(u - HUNG_W / 2), b = a + 1, h1 = base + (float)(HUNG_FOOT - v) * stretch, h0 = h1 - stretch, z1 = Z + 0.5f * deep, z0 = z1 - deep;
            const hung_px *p = &hung[v][u];
            static const float south[4][2] = {{0, 1}, {0, 1}, {0, 1}, {0, 1}}, up[4][2] = {{0}}, west[4][2] = {{-1, 0}, {-1, 0}, {-1, 0}, {-1, 0}}, east[4][2] = {{1, 0}, {1, 0}, {1, 0}, {1, 0}};
            if (deep <= 0) {
                float z = Z - (float)(HUNG_FOOT - v), c[4][3] = {{a, base + 0.2f, z}, {b, base + 0.2f, z}, {a, base + 0.2f, z + 1}, {b, base + 0.2f, z + 1}};
                if (!hung_face(m, p, c, (float (*)[2])up, 0, 0))
                    return 1;
                continue;
            }
            float c[4][3] = {{a, h1, z1}, {b, h1, z1}, {a, h0, z1}, {b, h0, z1}};
            if (!hung_face(m, p, c, (float (*)[2])south, 0, near_))
                return 1;
            if (!ON(u, v - 1)) {
                float t[4][3] = {{a, h1, z0}, {b, h1, z0}, {a, h1, z1}, {b, h1, z1}};
                hung_face(m, p, t, (float (*)[2])up, 0, near_);
            }
            if (!ON(u - 1, v)) {
                float t[4][3] = {{a, h1, z0}, {a, h1, z1}, {a, h0, z0}, {a, h0, z1}};
                hung_face(m, p, t, (float (*)[2])west, 0, near_);
            }
            if (!ON(u + 1, v)) {
                float t[4][3] = {{b, h1, z1}, {b, h1, z0}, {b, h0, z1}, {b, h0, z0}};
                hung_face(m, p, t, (float (*)[2])east, 0, near_);
            }
        }
#undef ON
    return 1;
}

/* Object k, if it is one of the two. The head has the chain's links with it;
   the chain's own pictures, which grow and shrink, aren't drawn then. */
static int emit_hung(const ct_scene *s, s3d_mesh *m, int k, int foot_sy, int parts, float Z, float base, float stretch, float near_)
{
    hung_px ink[2] = {{0}};
    static struct { uint32_t map; int x, y; float at; } was[CT_SCENE_MAX_OBJECTS];
    static unsigned beat;
    const ct_scene_object *o = &s->object[k];
    if (!o->form || s->battle)
        return 0;
    int n = hung_read(s, k, foot_sy, parts), y0 = HUNG_H, y1 = 0;
    if (!n)
        return 0;
    if (o->form >= CT_FORM_SLAB)
        return emit_plate(m, (float)o->x, Z, base, stretch, o->form == CT_FORM_FLAT ? 0 : o->form == CT_FORM_BOX ? 12 : 7, near_);
    if (o->form >= CT_FORM_ROUND)
        return emit_spun(m, o->form, (float)o->x, Z, base, stretch, near_);
    for (int y = 0; y < HUNG_H; y++)
        for (int x = 0; x < HUNG_W; x++)
            if (hung[y][x].on)
                y0 = y < y0 ? y : y0, y1 = y + 1;
    if (o->form == CT_FORM_CHAIN) {
        int headed = 0;
        for (int j = 0; j < s->n_objects; j++)
            headed |= s->object[j].form == CT_FORM_HEAD && abs(s->object[j].x - o->x) < 9 && abs(s->object[j].y - o->y) < 24 && (s->object[j].n_pieces || s->object[j].n_parts);
        return headed;
    }
    /* Its pictures are four px apart: in between it is where it would be. */
    float at = (float)(HUNG_FOOT - y1);
    if (was[k].map != s->map_id || was[k].x != o->x || was[k].y != o->y || fabsf(was[k].at - at) > 24)
        was[k].at = at;
    was[k].map = s->map_id, was[k].x = o->x, was[k].y = o->y;
    was[k].at += (at - was[k].at) * (at < was[k].at ? 0.55f : 0.16f);
    float off = (was[k].at - at) * stretch, turn = 0.30f * sinf((float)(beat++ % 1000000) * 0.006f + 0.05f * (float)o->x);
    /* The darkest and the lightest of its shaft: iron like it. */
    const hung_px *d = NULL;
    float lo = 99, hi = -99;
    for (int y = y0; y < y0 + 12 && y < y1; y++)
        for (int x = HUNG_W / 2 - 5; x < HUNG_W / 2 + 5; x++) {
            d = &hung[y][x];
            if (!d->on)
                continue;
            unsigned set = d->tile >> S3D_PAL_SHIFT & 7, c = d->tile & S3D_PART ? s->part_pal[16 * k + d->ink] : s->cgram[128 + 16 * set + d->ink];
            float v = (float)((c & 31) + (c >> 5 & 31) + (c >> 10 & 31)) / 93;
            if (fabsf(v - 0.30f) < lo)
                lo = fabsf(v - 0.30f), ink[0] = *d;
            if (-fabsf(v - 0.55f) > hi)
                hi = -fabsf(v - 0.55f), ink[1] = *d;
        }
    emit_head(m, (float)o->x, Z, base + off, stretch, turn, near_);
    if (lo < 99)
        emit_links(m, ink, (float)o->x, Z, base + off + (float)(HUNG_FOOT - y0 - 2) * stretch, stretch, turn, near_);
    return 1;
}
