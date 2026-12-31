/* A vista: a map that is one picture of something tall, seen from its front,
   on the ground before it (a castle under the moon). Laid out like a room it
   would lie on its back. Here what the module says it is made of stands up:
   drums as round as their outline, flat fronts, wings; the sky is far behind
   it all, and the camera looks up as the game's climbs (s3d_vista_view).

   A row y of the picture above the ground's first (foot) is foot - y px high. */
enum { VGRID = 2, VW = MAXC * 16 / VGRID, SKY_FAR = 460 };
static float vz[VW][VW];        /* a cell's depth: in front of the foot line, or behind it (< 0) */
static int8_t vpart[VW][VW];    /* its part + 1 */
static int16_t vout[MAXC * 16]; /* per row: the outline's half width about the middle */

static int layer_pixel(const ct_scene *s, const ct_scene_layer *L, int x, int y)
{
    uint16_t e = L->tiles[(y >> 3) * CT_SCENE_STRIDE + (x >> 3)];
    uint32_t a = tile_addr(L, e);
    unsigned r = (unsigned)(y & 7), b = (unsigned)(x & 7);
    r = e & 0x8000 ? 7 - r : r;
    b = e & 0x4000 ? b : 7 - b;
    unsigned p = s->vram[(a + r) & S3D_ADDR_MASK], q = L->bpp == 4 ? s->vram[(a + 8 + r) & S3D_ADDR_MASK] : 0u;
    return (int)((p >> b & 1) | (p >> (8 + b) & 1) << 1 | (q >> b & 1) << 2 | (q >> (8 + b) & 1) << 3);
}

/* How far part p comes out at (x, y); -1e9: not there. */
static float part_depth(const ct_scene_vista *v, const ct_scene_solid *p, float x, float y)
{
    if (y < p->y0 || y > p->y1)
        return -1e9f;
    float t = (y - (float)p->y0) / (float)(p->y1 - p->y0), mid = p->x0 + (p->x1 - p->x0) * t;
    float d = fabsf(fabsf(x - (float)v->mid) - mid), r = p->r0 + (p->r1 - p->r0) * t;
    if (mid < 0.5f)
        d = fabsf(x - (float)v->mid);
    if (p->outline) {
        float o = (float)vout[(int)y] + 1;
        r = o < r ? o : r;
    }
    if (d > r)
        return -1e9f;
    switch (p->kind) {
    case CT_SOLID_ROUND: return p->out + p->deep * sqrtf(r * r - d * d);
    case CT_SOLID_SWEPT: return p->out - p->deep * d;
    default: return p->out;
    }
}

static void vista_find(const ct_scene *s)
{
    const ct_scene_vista *v = s->vista;
    const ct_scene_layer *L = layer_of(s, 0);
    int W = s->map_w * 16;
    memset(vpart, 0, sizeof vpart);
    int raw[MAXC * 16] = {0};
    for (int y = 0; y < v->foot; y++) {
        int o = 0, gap = 0;
        for (int d = 0; d < W / 2 && gap < 3; d++) {
            int on = 0;
            for (int k = 0; k < 2; k++) {
                int x = v->mid + (k ? -1 - d : d);
                on |= x >= 0 && x < W && layer_pixel(s, L, x, y);
            }
            gap = on ? 0 : gap + 1;
            o = on ? d : o;
        }
        raw[y] = o;
    }
    for (int y = 0; y < v->foot; y++) {
        int a = 0, n = 0;
        for (int k = -1; k <= 1; k++)
            if (y + k >= 0 && y + k < v->foot)
                a += raw[y + k], n++;
        vout[y] = (int16_t)((a + n / 2) / n);
    }
    for (int y = 0; y < v->end / VGRID; y++)
        for (int x = 0; x < W / VGRID; x++) {
            float px = VGRID * ((float)x + 0.5f), py = VGRID * ((float)y + 0.5f), best = -1e8f;
            for (int k = 0; k < v->n_parts; k++) {
                float d = part_depth(v, &v->part[k], px, py);
                if (d > best || (d > -1e8f && v->part[k].kind == CT_SOLID_DENT)) {
                    best = d;
                    vz[y][x] = d;
                    vpart[y][x] = (int8_t)(k + 1);
                }
            }
        }
}

/* Where the picture's (x, y) is. */
void s3d_vista_point(const ct_scene *s, float x, float y, float out[3])
{
    const ct_scene_vista *v = s->vista;
    int cx = (int)x / VGRID, cy = (int)y / VGRID;
    int on = cx >= 0 && cy >= 0 && cx < VW && cy < VW && vpart[cy][cx];
    out[0] = x;
    out[1] = y < (float)v->foot ? (float)v->foot - y : 0;
    out[2] = y < (float)v->foot ? (float)v->foot + (on ? vz[cy][cx] : 0) : y;
}

/* Part of tile (x, y) of layer l, from its px (u, v), n across, on c. */
static void emit_sub(build_ctx *c, int l, int x, int y, int u, int w, int nu, int nv, float q4[4][3], int normal, uint32_t flags,
                     const float *n, int turned)
{
    const ct_scene_layer *L = layer_of(c->s, l);
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    if (tile_empty(c->s, L, e) || s3d_emit_corners(c->m, q4, pack(L, e, normal, flags), 0, 0))
        return;
    s3d_vertex *q = &c->m->v[c->m->nv - 4];
    for (int k = 0; k < 4; k++) {
        float a = (float)(k & 1 ? u + nu : u) + (k & 1 ? -0.02f : 0.02f), b = (float)(k >> 1 ? w + nv : w) + (k >> 1 ? -0.02f : 0.02f);
        q[k].u = !(e & 0x4000) != !(turned & 1) ? 8 - a : a;
        q[k].v = !(e & 0x8000) != !(turned & 2) ? 8 - b : b;
        if (n) {
            q[k].side = n[0];
            q[k].up = n[2] + 4.0f;
        }
    }
}

/* A strip of the picture's edge again and again beyond it, there and back. */
static int again(int x, int W, int strip, int *turned)
{
    *turned = 0;
    if (x >= 0 && x < W)
        return x;
    int k = x < 0 ? -1 - x : x - W, r = k % (2 * strip);
    *turned = r < strip;
    r = r < strip ? r : 2 * strip - 1 - r;
    return x < 0 ? r : W - 1 - r;
}

static void build_vista(build_ctx *c)
{
    const ct_scene *s = c->s;
    const ct_scene_vista *v = s->vista;
    int W = s->map_w * 16, TW = W / 8;
    vista_find(s);
    /* What stands: smooth within a part, joined where one ends before another. */
    for (int y = 0; y < v->foot / VGRID; y++)
        for (int x = 0; x < W / VGRID; x++) {
            int k = vpart[y][x];
            if (!k)
                continue;
            const ct_scene_solid *p = &v->part[k - 1];
            int base = p->base ? p->base : v->foot, tx = x * VGRID / 8, ty = y * VGRID / 8, u = x * VGRID & 7, w = y * VGRID & 7;
            if (y * VGRID >= base)
                continue;
            float q[4][3], F = (float)v->foot;
            for (int j = 0; j < 4; j++) {
                float px = (float)(VGRID * (x + (j & 1))), py = (float)(VGRID * (y + (j >> 1)));
                float d = part_depth(v, p, px, py < (float)p->y0 ? (float)p->y0 : py > (float)p->y1 ? (float)p->y1 : py);
                q[j][0] = px;
                q[j][1] = (float)base - py;
                q[j][2] = F + (d < -1e8f ? p->kind == CT_SOLID_ROUND ? p->out : vz[y][x] : d);
            }
            float a = (q[1][2] - q[0][2]) / VGRID, b = (q[0][2] - q[2][2]) / VGRID, r = sqrtf(a * a + b * b + 1);
            float n[3] = {-a / r, -b / r, 1 / r};
            emit_sub(c, 0, tx, ty, u, w, VGRID, VGRID, q, S3D_N_TERRAIN, S3D_RAISED, n, 0);
            /* to the right, and down */
            for (int way = 0; way < 2; way++) {
                int x1 = x + (way == 0), y1 = y + (way == 1);
                if (x1 >= W / VGRID || y1 >= v->foot / VGRID || !vpart[y1][x1] || vpart[y1][x1] == k)
                    continue;
                if (way && v->part[vpart[y1][x1] - 1].base) {   /* behind a wall, on down to the ground */
                    for (int row = y1; row < v->foot / VGRID + 1; row++) {
                        int from = 2 * y - row + 1;   /* (as above it, turned over) */
                        float e[4][3];
                        for (int j = 0; j < 4; j++) {
                            memcpy(e[j], q[2 + (j & 1)], sizeof e[j]);
                            e[j][1] = F - (float)(VGRID * (row + (j >> 1)));
                        }
                        if (from > 0 && vpart[from][x])
                            emit_sub(c, 0, tx, from * VGRID / 8, u, from * VGRID & 7, VGRID, VGRID, e, S3D_N_TERRAIN, S3D_RAISED, n, 0);
                    }
                    continue;
                }
                float to = F + vz[y1][x1], e[4][3];
                int far_ = to < q[3][2];   /* (that one is behind: the side is this one's) */
                for (int j = 0; j < 4; j++) {
                    const float *f = way ? q[2 + (j & 1)] : q[1 + 2 * (j >> 1)];
                    memcpy(e[j], f, sizeof e[j]);
                    if (way ? (j >> 1) : (j & 1))
                        e[j][2] = to;
                }
                int sx = far_ ? x : x1, sy = far_ ? y : y1;
                emit_sub(c, 0, sx * VGRID / 8, sy * VGRID / 8, sx * VGRID & 7, sy * VGRID & 7, VGRID, VGRID, e,
                         way ? far_ ? S3D_N_SOUTH : S3D_N_UP : far_ ? S3D_N_EAST : S3D_N_WEST, S3D_RAISED, NULL, 0);
            }
        }
    /* The low wall goes on to both sides. */
    enum { SIDE = 448, STRIP = 64 };
    for (int k = 0; k < v->n_parts; k++) {
        const ct_scene_solid *p = &v->part[k];
        if (!p->on)
            continue;
        for (int y = p->y0 & ~7; y < p->base; y += 8)
            for (int x = -SIDE; x < W + SIDE; x += 8) {
                if (x >= 0 && x < W)
                    continue;
                int turned, from = again(x + 4, W, STRIP, &turned), n = y + 8 > p->base ? p->base - y : 8;
                float q[4][3];
                for (int j = 0; j < 4; j++) {
                    q[j][0] = (float)(x + 8 * (j & 1));
                    q[j][1] = (float)(p->base - y - (j >> 1 ? n : 0));
                    q[j][2] = (float)v->foot + p->out;
                }
                emit_sub(c, 0, from >> 3, y >> 3, 0, 0, 8, n, q, S3D_N_SOUTH, S3D_RAISED, NULL, turned);
            }
    }
    /* The ground, and more of it all around. */
    int first = v->foot;
    for (int k = 0; k < v->n_parts; k++)
        if (v->part[k].base && v->part[k].base < first)
            first = v->part[k].base;
    int low = v->end - v->foot;
    for (int y = first & ~1; y < v->end + 256; y += 2)
        for (int x = -SIDE; x < W + SIDE; x += 8) {
            int turned, sy = y < v->end ? y : v->end - 1 - (y - v->end) % low, sx = again(x + 4, W, STRIP, &turned);
            sy &= ~1;
            if (y < v->foot && x >= 0 && x < W && vpart[y / VGRID][x / VGRID] && !v->part[vpart[y / VGRID][x / VGRID] - 1].base)
                continue;
            float q[4][3];
            for (int j = 0; j < 4; j++) {
                q[j][0] = (float)(x + 8 * (j & 1));
                q[j][1] = 0;
                q[j][2] = (float)(y + 2 * (j >> 1));
            }
            emit_sub(c, 0, sx >> 3, sy >> 3, 0, sy & 6, 8, 2, q, S3D_N_UP, S3D_OPAQUE, NULL, turned);
        }
    /* The sky, as big as it was drawn for who looks at the top. */
    float K = 1.0f + (float)SKY_FAR / 330.0f, Y = (float)(v->foot - v->look) + 0.05f * SKY_FAR, Z = (float)(v->foot - SKY_FAR);
    for (int y = v->sky0 / 8 - 24; y < v->sky1 / 8; y++)
        for (int x = -40; x < TW + 40; x++) {
            int turned, from = again(x, TW, 9, &turned), row = y;
            if (y < v->sky0 / 8) {   /* over it: its first rows, up and down again */
                int k = v->sky0 / 8 - 1 - y;
                row = v->sky0 / 8 + (k / 4 & 1 ? 3 - k % 4 : k % 4);
                turned |= k / 4 & 1 ? 0 : 2;
            }
            float q[4][3];
            for (int j = 0; j < 4; j++) {
                q[j][0] = (float)v->mid + K * (float)(8 * (x + (j & 1)) - v->mid);
                q[j][1] = Y + K * (float)(v->look - 8 * (y + (j >> 1)));
                q[j][2] = Z;
            }
            static const float glows[3] = {9, 0, 0};
            emit_sub(c, 1, from, row, 0, 0, 8, 8, q, S3D_N_UP, S3D_RAISED, glows, turned);
        }
}

/* The camera's, for row cy in the middle of the console's screen: up what stands there with the game's, and looking up at it.
   tilt: from straight down. */
void s3d_vista_view(const ct_scene *s, float cy, float at[3], float *tilt)
{
    const ct_scene_vista *v = s->vista;
    float foot = (float)v->foot, top = (float)v->look;
    float up = (foot + 40 - cy) / (foot + 40 - top);
    up = up < 0 ? 0 : up > 1 ? 1 : up;
    float ease = up * up * (3 - 2 * up), high = foot - cy;
    at[0] = (float)v->mid;
    at[1] = high > 0 ? high : 0;
    at[2] = high > 0 ? foot - 40 * ease : cy;
    float to = 1.63f;   /* a little past level */
    *tilt += (to - *tilt) * (1 - (1 - up) * (1 - up));
}
