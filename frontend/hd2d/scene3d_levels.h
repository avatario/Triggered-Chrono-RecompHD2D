/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * How high each floor of a map lies, for the map as shapes (part of
 * scene3d.c: included there).
 *
 * The picture has row = z - height, so a floor h higher is drawn as if it
 * lay h further north. Two floors joined by stairs are as far apart as the
 * walls between them are high; without such a wall, half as high as the
 * stairs are long. What is on a floor goes up with it, and as it goes as far
 * south, everything stays where the picture had it. */
enum { L_NONE, L_FLOOR, L_WALL, L_STAIR, L_EAST, L_WEST };   /* stairs up north, up to the east, to the west */
static uint8_t lv_kind[T][T], lv_bar[T][T];
static int16_t lv_reg[T][T];          /* its floor, from 1; a stair's number */
static float lv_side[T][T][2];        /* stairs to the side: at its west and east edge */
static uint8_t lv_riser[T][T][8];     /* stairs up north: which px rows are a step's front */
#define MAX_REGIONS 512
#define MAX_STAIRS 64

static struct { int x0, y0, x1, y1, a, b, kind, rows; float d; } stairs[MAX_STAIRS];

/* Stairs to the side that are one straight flight (scene3d_flight.h): from
   height la to lb, and from back to front on the ground; its first row by column. */
static struct { int on, cut; float la, lb, back, front; int16_t top[T]; } flight[MAX_STAIRS];
/* One down through an opening of the floor, off the map: the opening's tiles
   (on: 2). Its picture shows the boards of the shaft's far side, and the first steps. */
static struct { int x0, y0, x1, y1, open; } shaft[MAX_STAIRS];   /* (open: no rail before it, broad steps) */
static uint8_t in_shaft[T][T];   /* 1 + its flight */

/* Banisters: map px rows of the picture; the heights at the top and the
   bottom of the slope and of the stairs under it; the px columns of a tile. */
#define MAX_RAILS 200
static struct { int r0, r1, rs, u0, u1, post; float yt, ht, hb, up, low; } rail[MAX_RAILS];
static int n_rails;

#include "scene3d_terrain.h"

static int near_rail(int x, int y, int W, int H)
{
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (x + dx >= 0 && y + dy >= 0 && x + dx < W && y + dy < H &&
                (rails[0][y + dy][x + dx] || rails[1][y + dy][x + dx]))
                return 1;
    return 0;
}

/* (lo..hi: for one flight of stairs to the side, which cells: those along
   its slope; two flights may touch) */
static int lv_flood(int x, int y, int W, int H, int kind, int id, int lo, int hi)
{
    static uint16_t q[T * T];
    int n = 0, top = 0;
    q[top++] = (uint16_t)(y * T + x);
    lv_reg[y][x] = (int16_t)id;
    while (n < top) {
        int cx = q[n] % T, cy = q[n] / T;
        n++;
        for (int k = 0; k < 4; k++) {
            int u = cx + (k == 0) - (k == 1), v = cy + (k == 2) - (k == 3);
            if (u < 0 || v < 0 || u >= W || v >= H || lv_kind[v][u] != kind || lv_reg[v][u])
                continue;
            int slope = kind == L_EAST ? v / 2 + u / 2 : v / 2 - u / 2;
            if (slope < lo || slope > hi)
                continue;
            lv_reg[v][u] = (int16_t)id;
            q[top++] = (uint16_t)(v * T + u);
        }
    }
    return top;
}

/* The floor reached from (x, y) going dy, over at most n tiles that are none. */
static int lv_next(int x, int y, int dy, int H, int n)
{
    for (; y >= 0 && y < H && n >= 0; y += dy, n--) {
        if (lv_kind[y][x] == L_FLOOR)
            return lv_reg[y][x];
        if (lv_kind[y][x] != L_NONE)
            return 0;
        n += lv_bar[y][x] && n < 4;
    }
    return 0;
}

static int lv_most(const int *of, int n, int *times)
{
    int best = 0;
    *times = 0;
    for (int k = 0; k < n; k++) {
        int t = 0;
        for (int j = 0; j < n; j++)
            t += of[j] == of[k];
        if (of[k] && t > *times) {
            *times = t;
            best = of[k];
        }
    }
    return best;
}

/* How high the walls are that floor b ends in and floor a begins at. */
static int lv_wall(int a, int b, int W, int H)
{
    int count[33] = {0}, n = 0;
    for (int x = 0; x < W; x++)
        for (int y = 0; y < H; y++) {
            if (lv_kind[y][x] != L_WALL || (y && lv_kind[y - 1][x] == L_WALL))
                continue;
            int e = y;
            while (e + 1 < H && lv_kind[e + 1][x] == L_WALL)
                e++;
            if (e - y < 32 && lv_next(x, e + 1, 1, H, 2) == a && lv_next(x, y - 1, -1, H, 3) == b) {
                count[e - y + 1]++;
                n++;
            }
            y = e;
        }
    for (int k = 0, sum = 0; n >= 2 && k <= 32; k++)
        if ((sum += count[k]) * 2 >= n)
            return 8 * k;
    return 0;
}

static void find_rails(const ct_scene *s, int W, int H)
{
    static const int8_t near[6] = {1, -1, 2, -2, 3, -3};
    n_rails = 0;
    for (int l = 0; l < 2; l++)
        for (int x = 0; x < W; x++)
            for (int y = 0; y < H; y++) {
                int e = y, sx = -1, top = 0, low = 0;
                if (!rails[l][y][x])
                    continue;
                while (e + 1 < H && rails[l][e + 1][x])
                    e++;
                for (int k = 0; k < 6 && sx < 0; k++) {
                    int u = x + near[k], n = 0;
                    if (u < 0 || u >= W)
                        continue;
                    for (int r = y; r <= e; r++)
                        if (lv_kind[r][u] == L_STAIR) {
                            top = n++ ? top : r;
                            low = r;
                        }
                    if (n >= 3 && lv_hi[top][u] > lv_lo[low][u])
                        sx = u;
                }
                if (n_rails >= MAX_RAILS) {
                    y = e;
                    continue;
                }
                while (sx >= 0 && top > 0 && lv_kind[top - 1][sx] == L_STAIR)
                    top--;
                int u0 = 8, u1 = -1;
                for (int r = 8 * y + 4; r < 8 * e + 8; r += 3)
                    for (int u = 0; u < 8; u++) {
                        float rgb[3];
                        if (map_pixel(s, layer_of(s, l), 8 * x + u, r, rgb)) {
                            u0 = u < u0 ? u : u0;
                            u1 = u > u1 ? u : u1;
                        }
                    }
                int r0 = 8 * y, r1 = 8 * e + 8, rs = 8 * top;
                float over = r0 < rs - 4 ? (float)(rs - r0) : 30.0f, up = 0, down = 0, end = 14;
                over = over < 12 ? 12 : over > 32 ? 32 : over;
                rail[n_rails].post = 14;
                if (sx >= 0) {
                    up = lv_hi[top][sx];
                    down = lv_lo[low][sx];
                } else {   /* along a floor's edge: level, up to the post it ends at */
                    up = down = lv_hi[y][x];
                    for (int m = 0; m < 2 && e + 1 < H; m++)
                        if (spots[m][e + 1][x].loose == 2 && spots[m][e + 1][x].kind == 'f') {
                            rail[n_rails].post = 0;
                            end = (float)spots[m][e + 1][x].h + 8;
                            up = down = lv_hi[spots[m][e + 1][x].z / 8 - 1][x];
                        }
                    rs = r0;
                    over = end;
                }
                rail[n_rails].r0 = r0;
                rail[n_rails].r1 = r1;
                rail[n_rails].rs = rs;
                rail[n_rails].u0 = u0;
                rail[n_rails].u1 = u1 + 1;
                rail[n_rails].yt = (float)rs - (sx >= 0 ? over : 0);
                rail[n_rails].ht = up + over;
                rail[n_rails].hb = down + end;
                rail[n_rails].up = up;
                rail[n_rails++].low = down;
                for (; y <= e; y++)
                    rails[l][y][x] = (uint8_t)(n_rails + 1);
                y = e;
            }
}

static void rail_point(int k, float r, float *h, float *z)
{
    float end = (float)(rail[k].r1 - rail[k].post), t = (r - rail[k].yt) / (end - rail[k].yt);
    if (r > end) {
        *h = rail[k].low + (float)rail[k].r1 - r;
        *z = rail[k].low + (float)rail[k].r1;
        return;
    }
    *h = t <= 0 ? rail[k].ht : rail[k].ht + (rail[k].hb - rail[k].ht) * t;
    *z = r + *h;
}

/* Eight rows of a banister: its top, the edges, and what it stands on. */
static void emit_rail(build_ctx *c, int l, int x, int y)
{
    const ct_scene_layer *L = layer_of(c->s, l);
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    int k = rails[l][y][x] - 2, cut = rail[k].r1 - rail[k].post - 8 * y;
    float X = 8.0f * (float)x, x0 = X + (float)rail[k].u0, x1 = X + (float)rail[k].u1;
    for (int r = 0; r < 8;) {
        int n = cut > r && cut < 8 ? cut : 8, post = 8 * y + r >= rail[k].r1 - rail[k].post;
        float h[2], z[2], v[2] = {(float)r, (float)n}, q[5][4][3], uv[5][4][2];
        int nq = 0, norm[5];
        rail_point(k, (float)(8 * y + r), &h[0], &z[0]);
        rail_point(k, (float)(8 * y + n), &h[1], &z[1]);
        for (int j = 0; j < 4; j++) {
            q[0][j][0] = X + 8.0f * (float)(j & 1);
            q[0][j][1] = h[j >> 1];
            q[0][j][2] = z[j >> 1];
            uv[0][j][0] = 8.0f * (float)(j & 1);
            uv[0][j][1] = v[j >> 1];
        }
        norm[nq++] = post ? S3D_N_SOUTH : S3D_N_UP;
        for (int d = 0; d < 2; d++, nq++) {
            norm[nq] = d ? S3D_N_EAST : S3D_N_WEST;
            for (int j = 0; j < 4; j++) {   /* j & 1: along; j >> 1: down, on a post back */
                int a = post ? j >> 1 : j & 1, b = post ? j & 1 : j >> 1;
                q[nq][j][0] = d ? x1 : x0;
                q[nq][j][1] = h[a] - (post ? 0 : 5.0f * (float)b);
                q[nq][j][2] = z[a] - (post ? 6.0f * (float)b : 0);
                uv[nq][j][0] = d ? (float)rail[k].u1 - 0.5f : (float)rail[k].u0 + 0.5f;
                uv[nq][j][1] = v[a];
            }
        }
        if (!post) {   /* a rod down to the step below */
            float slope = (rail[k].low - rail[k].up) / (float)(rail[k].r1 - rail[k].rs), y1;
            slope = slope < -0.8f ? -0.8f : slope;
            y1 = (z[0] - rail[k].up + slope * (float)rail[k].rs) / (1 + slope);
            float foot = y1 < (float)rail[k].rs ? rail[k].up : rail[k].up + slope * (y1 - (float)rail[k].rs);
            float mid = 0.5f * (x0 + x1);
            norm[nq] = S3D_N_SOUTH;
            for (int j = 0; j < 4; j++) {
                q[nq][j][0] = mid + (j & 1 ? 1.5f : -1.5f);
                q[nq][j][1] = j >> 1 ? foot : h[0] - 1;
                q[nq][j][2] = z[0];
                uv[nq][j][0] = 0.5f * (float)(rail[k].u0 + rail[k].u1) + (j & 1 ? 1.5f : -1.5f);
                uv[nq][j][1] = 0.5f + 7.0f * (float)(j >> 1);
            }
            nq++;
        }
        for (int i = 0; i < nq; i++) {
            if (s3d_emit_corners(c->m, q[i], pack(L, e, norm[i], S3D_RAISED), 0, 0))
                return;
            s3d_vertex *w = &c->m->v[c->m->nv - 4];
            for (int j = 0; j < 4; j++) {
                w[j].u = e & 0x4000 ? 8 - uv[i][j][0] : uv[i][j][0];
                w[j].v = e & 0x8000 ? 8 - uv[i][j][1] : uv[i][j][1];
            }
        }
        r = n;
    }
}

/* Everything goes up to the ground it stands on; what is one thing (a boulder,
   a chest) all of it by as much, so a slope doesn't pull it apart. */
static void lift_things(int W, int H)
{
    static uint8_t done[2][T][T];
    static uint16_t q[2 * T * T];
    memset(done, 0, sizeof done);
    memset(sky_low, 0, sizeof sky_low);
    for (int l = 0; l < 2; l++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                spot *p = &spots[l][y][x];
                if (!p->kind || leaves[l][y][x] || done[l][y][x])
                    continue;
                int n = 0, top = 0, low = -1, c = 0;
                float up = 0;
                q[top++] = (uint16_t)(l << 14 | y << 7 | x);
                done[l][y][x] = 1;
                while (n < top) {
                    int cl = q[n] >> 14, cy = q[n] >> 7 & 127, cx = q[n] & 127;
                    const spot *o = &spots[cl][cy][cx];
                    n++;
                    int f = o->kind == 'f' ? o->z / 8 - 1 : cy;
                    f = f < cy ? cy : f >= H ? H - 1 : f;
                    if (f > low)
                        low = f, up = 0, c = 0;
                    if (f == low)
                        up += lv_lo[f][cx], c++;
                    if (o->kind != 'f')
                        continue;
                    for (int k = 0; k < 5; k++) {
                        int nl = k == 4 ? !cl : cl, u = cx + (k == 0) - (k == 1), v = cy + (k == 2) - (k == 3);
                        if (u < 0 || v < 0 || u >= W || v >= H || done[nl][v][u] || leaves[nl][v][u] ||
                            spots[nl][v][u].kind != 'f')
                            continue;
                        done[nl][v][u] = 1;
                        q[top++] = (uint16_t)(nl << 14 | v << 7 | u);
                    }
                }
                int16_t by = (int16_t)(up / (float)c);
                /* A sky, all along the map's far edge: one sheet, behind
                   everything that covers its lower part. */
                int x0 = W, x1 = -1, y0 = H, back = 1 << 14;
                for (int k = 0; k < top; k++) {
                    const spot *o = &spots[q[k] >> 14][q[k] >> 7 & 127][q[k] & 127];
                    int cx = q[k] & 127, cy = q[k] >> 7 & 127;
                    if (o->kind != 'f' || o->loose)
                        continue;
                    x0 = cx < x0 ? cx : x0;
                    x1 = cx > x1 ? cx : x1;
                    y0 = cy < y0 ? cy : y0;
                    back = o->z < back ? o->z : back;
                }
                if (y0 == 0 && x1 - x0 + 1 >= W - 4)
                    for (int k = 0; k < top; k++) {
                        spot *o = &spots[q[k] >> 14][q[k] >> 7 & 127][q[k] & 127];
                        if (o->kind != 'f' || o->loose)
                            continue;
                        o->h = (int16_t)(o->h - (o->z - back));
                        o->z = (int16_t)back;
                        if (o->h < -4)   /* (under the sea now, which goes on to it) */
                            o->kind = 0, sky_low[q[k] >> 7 & 127][q[k] & 127] = 1;
                    }
                for (int k = 0; k < top; k++) {
                    spot *o = &spots[q[k] >> 14][q[k] >> 7 & 127][q[k] & 127];
                    o->h = (int16_t)(o->h + by);
                    o->z = (int16_t)(o->z ? o->z + by : 0);
                }
            }
}

/* Flight k to the side, from la to lb: is its picture one straight flight, as
   deep everywhere? Then flight[k] says where. */
static int flight_reads(const ct_scene *s, int k, float la, float lb, int H, int dark)
{
    int x0 = stairs[k].x0, w = stairs[k].x1 - x0 + 1, west = stairs[k].kind == L_WEST;
    float back = -1e9f, most = -1e9f, least = 1e9f, front = 1e9f, cut = -1e9f;
    if (fabsf(lb - la - 8.0f * (float)w) > 8 || w < 4)
        return 0;
    for (int x = x0; x < x0 + w; x++) {
        int v0 = -1, v1 = -1, last = -1;
        for (int y = 0; y < H; y++)
            if (lv_kind[y][x] == stairs[k].kind && lv_reg[y][x] == k + 1) {
                last = y + 1;
                if (!dark || v0 < 0 || spots[1][y][x].kind || !layer_of(s, 0) || !plain_dark(s, layer_of(s, 0), layer_of(s, 0)->tiles[y * CT_SCENE_STRIDE + x]))
                    v0 = v0 < 0 ? y : v0, v1 = y + 1;
            }
        if (v0 < 0)
            return 0;
        flight[k].top[x] = (int16_t)v0;
        int i = west ? x0 + w - 1 - x : x - x0;
        float h0 = la + (lb - la) * (float)i / (float)w;
        back = fmaxf(back, 8.0f * (float)v0 + h0 + 8), least = fminf(least, 8.0f * (float)v0 + h0);
        float end = 8.0f * (float)v1 + h0;
        if (v1 < last)   /* (cut off by the dark there) */
            cut = fmaxf(cut, end);
        else
            front = fminf(front, end), most = fmaxf(most, end);
    }
    if (front > 1e8f)
        front = most = cut;
    flight[k].cut = cut > -1e8f;
    flight[k].back = back, flight[k].front = front + 4;
    return back - least <= 26 && most - front <= 26 && front + 4 - back >= 14;
}

/* (as one the dark cuts off below, else as it is) */
static int flight_fits(const ct_scene *s, int k, float la, float lb, int H)
{
    return flight_reads(s, k, la, lb, H, 1) || flight_reads(s, k, la, lb, H, 0);
}

/* Flight k goes down out of a room through an opening: where that is. */
static int find_shaft(const ct_scene *s, int k, int H, int known)
{
    int x0 = stairs[k].x0, x1 = stairs[k].x1, y0 = stairs[k].y0, y1 = y0, low = stairs[k].kind == L_WEST ? x1 : x0;
    const ct_scene_layer *F = layer_of(s, 0);
    if (x1 - x0 + 1 != 6 || !F)
        return 0;
    int open = y0 + 4 < H && plain_dark(s, F, F->tiles[(y0 + 5) * CT_SCENE_STRIDE + low]) && spots[0][y0 + 4][low].kind == '_' && !spots[0][y0][low].kind;
    for (int y = y0; y < y0 + 4 && open; y++)
        open = spots[0][y][stairs[k].kind == L_WEST ? x0 : x1].kind == 'f' && spots[0][y][stairs[k].kind == L_WEST ? x0 : x1].loose == 2;
    if (open)
        y1 = y0 + 4;
    else if (!known)
        return 0;
    while (!open && y1 < H && y1 < y0 + 7 && !(spots[0][y1][low].kind && spots[0][y1][low].loose == 1 && plain_dark(s, F, F->tiles[(y1 + 1) * CT_SCENE_STRIDE + low])))
        y1++;
    if (y1 - y0 != 4)
        return 0;
    for (int x = low - 1; x <= low + 1; x++)   /* (the boards, over where the steps end) */
        for (int y = y0; y < y1 && x >= x0 && x <= x1; y++)
            if (spots[1][y][x].kind != 'f' || lv_kind[y][x] != L_WALL)
                return 0;
    shaft[k].x0 = x0, shaft[k].x1 = x1, shaft[k].y0 = y0, shaft[k].y1 = y1, shaft[k].open = open;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x <= x1; x++)
            in_shaft[y][x] = (uint8_t)(k + 1);
    flight[k].back = 8.0f * (float)y0, flight[k].front = 8.0f * (float)y1;
    flight[k].la = -40, flight[k].lb = 0, flight[k].on = 2;
    return 1;
}

/* Cell (x, y), upright at z. */
static void stand_wall(int x, int y, float z)
{
    for (int l = 0; l < 2; l++)
        if (spots[l][y][x].kind == '_' || (spots[l][y][x].kind == 'f' && spots[l][y][x].loose != 2)) {
            spots[l][y][x].kind = 'f', spots[l][y][x].loose = 0;
            spots[l][y][x].z = (int16_t)z, spots[l][y][x].h = (int16_t)(z - 8.0f * (float)(y + 1));
        }
    lv_kind[y][x] = L_WALL;
    lv_lo[y][x] = lv_hi[y][x] = z - 8.0f * (float)(y + 1);
}

/* A stairwell: the wall behind a flight is one wall up to the flight over it
   (its foot drawn halfway is no floor), and that one ends on a landing. */
/* The bricks among the steps' own tiles: over them, under them, or hidden. */
static void part_bricks(const ct_scene *s, int k, int H)
{
    for (int x = stairs[k].x0; x <= stairs[k].x1; x++)
        for (int y = 0; y < H; y++) {
            if (lv_kind[y][x] != stairs[k].kind || lv_reg[y][x] != k + 1)
                continue;
            float at = 8.0f * (float)y + 4 + 0.5f * (lv_side[y][x][0] + lv_side[y][x][1]);
            float z = at < flight[k].back + 4 ? flight[k].back : at > flight[k].front - 4 ? flight[k].front + 1 : 0;
            int steps = layer_of(s, 0) && spots[0][y][x].kind == '_' && coverage(s, 0, x, y) >= 16;
            for (int l = 0; l < 2; l++)
                if ((spots[l][y][x].kind == 'f' && !spots[l][y][x].loose) || (l && spots[1][y][x].kind == '_' && steps))   /* (or a wall's foot) */
                    spots[l][y][x].kind = z > 0 ? 'f' : 0, spots[l][y][x].z = (int16_t)z, spots[l][y][x].h = (int16_t)(z - 8.0f * (float)(y + 1));
        }
}

static void find_stairwells(const ct_scene *s, int n_st)
{
    uint8_t well[MAX_STAIRS] = {0};
    for (int k = 0; k < n_st; k++) {
        if (flight[k].on != 1)
            continue;
        int j = 0;
        for (; j < n_st; j++)
            if (flight[j].on == 1 && stairs[j].kind != stairs[k].kind && stairs[j].x0 >= stairs[k].x0 && stairs[j].x1 <= stairs[k].x1 &&
                stairs[j].y0 < stairs[k].y0 && fabsf(flight[j].la - flight[k].lb) < 1)
                break;
        for (int x = stairs[k].x0; x <= stairs[k].x1 && (j < n_st || flight[k].cut); x++) {
            int y = flight[k].top[x] - 1, feet = 0, n = 0;
            for (int v = y; v >= 0 && lv_kind[v][x] < L_EAST && v > y - 12; v--, n++) {
                int run = 0;
                while (v - run >= 0 && lv_kind[v - run][x] == L_FLOOR && run < 3)
                    run++;
                if (run > 2 || (run && (v - run < 0 || lv_kind[v - run][x] != L_WALL)))
                    break;
                if (run)
                    feet = 1, v -= run - 1, n += run - 1;
            }
            int over = y - n >= 0 && lv_kind[y - n][x] >= L_EAST, land = j < n_st && (x < stairs[j].x0 || x > stairs[j].x1);
            if (!feet && !over && !land)
                continue;
            well[k] = 1, well[j < n_st ? j : k] = 1;
            float back = flight[k].back, lb = land ? flight[j].lb : 1e9f;
            for (; n > 0 && 8.0f * (float)(y + 1) + lb > back + 0.5f; y--, n--)
                stand_wall(x, y, back);
            if (!land || over)
                continue;
            for (; n > 0 && spots[0][y][x].kind == '_' && coverage(s, 0, x, y) >= 32; y--, n--) {
                spots[0][y][x].h = (int16_t)lb, spots[1][y][x].kind = 0;
                lv_kind[y][x] = L_FLOOR, lv_reg[y][x] = 0, lv_lo[y][x] = lv_hi[y][x] = lb;
            }
            for (back = 8.0f * (float)(y + 1) + lb; y >= 0 && lv_kind[y][x] == L_WALL; y--)
                stand_wall(x, y, back);
        }
    }
    for (int k = 0; k < n_st; k++)
        if (well[k])
            part_bricks(s, k, 2 * s->map_h);
}

static void find_levels(build_ctx *c)
{
    const ct_scene *s = c->s;
    int W = 2 * s->map_w, H = 2 * s->map_h, n_reg = 0, n_st = 0, n_same = 0;
    static int same[MAX_STAIRS][2];   /* floors at the same height */
    static float level[MAX_REGIONS];
    static uint8_t known[MAX_REGIONS];
    static int size[MAX_REGIONS];
    memset(lv_kind, 0, sizeof lv_kind);
    memset(lv_reg, 0, sizeof lv_reg);
    memset(lv_lo, 0, sizeof lv_lo);
    memset(lv_hi, 0, sizeof lv_hi);
    memset(lv_riser, 0, sizeof lv_riser);
    have_levels = 0;
    memset(flight, 0, sizeof flight);
    memset(in_shaft, 0, sizeof in_shaft);
    if (find_terrain(s)) {
        have_levels = 1;
        n_rails = 0;
        lift_things(W, H);
        return;
    }
    int any = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const ct_scene_cell *cell = &s->cells[(y / 2) * CT_SCENE_MAX_CELLS + x / 2];
            int floor = 0, wall = 0, up = 0, cover = 0;
            for (int l = 0; l < 2; l++) {
                const ct_scene_layer *L = layer_of(s, l);
                const spot *p = &spots[l][y][x];
                if (!L || !p->kind || rails[l][y][x])
                    continue;
                up |= L->shapes && L->shapes[y * CT_SCENE_STRIDE + x] == CT_SHAPE_STAIRS;
                floor |= p->kind == '_' && !p->loose;
                if (p->kind == 'f' && !p->loose) {
                    int n = coverage(s, l, x, y);
                    wall |= n >= 56;
                    cover |= n;
                } else if (p->kind != '_' && (!p->loose || p->kind == 't')) {
                    cover = 64;
                }
            }
            /* A banister, and the posts it ends at, may part two floors. */
            int edge = (rails[0][y][x] || rails[1][y][x]) && !up;
            for (int l = 0; l < 2 && !edge && floor && !up; l++)
                edge = spots[l][y][x].loose == 2 && coverage(s, l, x, y) >= 8 && near_rail(x, y, W, H);
            lv_bar[y][x] = (uint8_t)edge;
            int side = cell->raw == 0x16 ? L_EAST : cell->raw == 0x17 ? L_WEST : 0;
            lv_kind[y][x] = side ? (uint8_t)side : up ? L_STAIR : edge ? L_NONE : wall || (cover && !floor) ? L_WALL
                            : floor && cell->cls != CT_CELL_SOLID ? L_FLOOR : L_NONE;
            any |= side || up;
        }
    if (!any)
        return;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (lv_kind[y][x] == L_FLOOR && !lv_reg[y][x] && n_reg + 1 < MAX_REGIONS) {
                size[++n_reg] = 0;
                size[n_reg] = lv_flood(x, y, W, H, L_FLOOR, n_reg, -T, 2 * T);
            }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int kind = lv_kind[y][x];
            if (kind < L_STAIR || lv_reg[y][x] || n_st >= MAX_STAIRS)
                continue;
            int id = ++n_st, below[T] = {0}, above[T] = {0}, na = 0, nb = 0, ta, tb, parted = 0;
            lv_flood(x, y, W, H, kind, id, -T, 2 * T);
        flight:;
            int x0 = T, y0 = T, x1 = 0, y1 = 0;
            for (int v = 0; v < H; v++)
                for (int u = 0; u < W; u++)
                    if (lv_kind[v][u] == kind && lv_reg[v][u] == id) {
                        x0 = u < x0 ? u : x0;
                        x1 = u > x1 ? u : x1;
                        y0 = v < y0 ? v : y0;
                        y1 = v > y1 ? v : y1;
                    }
            if (kind != L_STAIR && !parted && y1 - y0 > x1 - x0 + 6) {
                int at = kind == L_EAST ? y / 2 + x / 2 : y / 2 - x / 2;
                for (int v = 0; v < H; v++)
                    for (int u = 0; u < W; u++)
                        if (lv_kind[v][u] == kind && lv_reg[v][u] == id)
                            lv_reg[v][u] = 0;
                lv_flood(x, y, W, H, kind, id, kind == L_EAST ? at : at - 2, at + 2);
                parted = 1;
                goto flight;
            }
            if (kind == L_STAIR) {
                for (int u = x0; u <= x1; u++)
                    for (int v = y0; v <= y1; v++) {
                        if (lv_kind[v][u] != kind || lv_reg[v][u] != id)
                            continue;
                        if (v + 1 < H && !(lv_kind[v + 1][u] == kind) && na < T)
                            below[na++] = lv_next(u, v + 1, 1, H, 1);
                        if (v && !(lv_kind[v - 1][u] == kind) && nb < T)
                            above[nb++] = lv_next(u, v - 1, -1, H, 1);
                    }
            } else {   /* at its low and at its high end, a cell of either */
                int lo = kind == L_EAST ? x0 : x1, d = kind == L_EAST ? 1 : -1, hi = kind == L_EAST ? x1 : x0;
                for (int v = y0; v <= y1 + 2 && v < H; v++)
                    for (int k = -2; k < 2; k++) {
                        int u = lo + k * d, w = hi - k * d;
                        if (v > y1 - 4 && u >= 0 && u < W && lv_kind[v][u] == L_FLOOR && na < T)
                            below[na++] = lv_reg[v][u];
                        int q = v - 2;
                        if (q >= 0 && q < y0 + 4 && w >= 0 && w < W && lv_kind[q][w] == L_FLOOR && nb < T)
                            above[nb++] = lv_reg[q][w];
                    }
            }
            /* The floor before the foot of a flight and the one beside it are one. */
            for (int v = y1 - 1; kind != L_STAIR && v <= y1; v++) {
                int u = x0, r;
                while (u <= x1 && !(lv_kind[v][u] == kind && lv_reg[v][u] == id))
                    u++;
                for (r = u; r <= x1 && lv_kind[v][r] == kind && lv_reg[v][r] == id;)
                    r++;
                if (u && r < W && n_same < MAX_STAIRS && lv_kind[v][u - 1] == L_FLOOR && lv_kind[v][r] == L_FLOOR &&
                    lv_reg[v][u - 1] != lv_reg[v][r]) {
                    same[n_same][0] = lv_reg[v][u - 1];
                    same[n_same++][1] = lv_reg[v][r];
                }
            }
            stairs[id - 1].a = lv_most(below, na, &ta);
            stairs[id - 1].b = lv_most(above, nb, &tb);
            stairs[id - 1].kind = kind;
            stairs[id - 1].x0 = x0;
            stairs[id - 1].x1 = x1;
            stairs[id - 1].y0 = y0;
            stairs[id - 1].y1 = y1;
            stairs[id - 1].rows = y1 - y0 + 1;
        }
    for (int k = 0; k < n_st; k++) {
        int a = stairs[k].a, b = stairs[k].b, most = (stairs[k].kind != L_STAIR) ? 8 * (stairs[k].x1 - stairs[k].x0 + 1)
                                                                                 : 8 * stairs[k].rows;
        int d = a && b && a != b ? lv_wall(a, b, W, H) : 0;
        if (!d)
            d = (stairs[k].kind != L_STAIR) ? most : most / 2;
        if ((stairs[k].kind != L_STAIR) ? d > most + 24 : d > most)
            d = most;
        /* (One that leads up off the map goes as far up as it is long: so its
           steps lie, and who climbs them goes straight on. One that leads down
           is seen from above, as it is drawn.) */
        if (stairs[k].kind != L_STAIR && (!a || !b))
            d = a && flight_fits(s, k, 0, (float)most, H) ? most : 0;
        stairs[k].d = a && a == b ? 0 : (float)(d & ~7);
    }
    /* From the largest floor on, over the stairs. */
    memset(known, 0, sizeof known);
    memset(level, 0, sizeof level);
    for (;;) {
        int first = 0;
        for (int k = 1; k <= n_reg; k++)
            if (!known[k] && (!first || size[k] > size[first]))
                first = k;
        if (!first)
            break;
        known[first] = 1;
        float low = 0;
        for (int grew = 1; grew;) {
            grew = 0;
            for (int k = 0; k < n_st + n_same; k++) {
                int a = k < n_st ? stairs[k].a : same[k - n_st][0], b = k < n_st ? stairs[k].b : same[k - n_st][1];
                float d = k < n_st ? stairs[k].d : 0;
                if (!a || !b || a == b || (known[a] == 1) == (known[b] == 1) || known[a] == 2 || known[b] == 2)
                    continue;
                int n = known[a] ? b : a;
                level[n] = known[a] ? level[a] + d : level[b] - d;
                low = level[n] < low ? level[n] : low;
                known[n] = 1;
                grew = 1;
            }
        }
        for (int k = 1; k <= n_reg; k++)
            if (known[k] == 1) {
                known[k] = 2;
                level[k] = fminf(level[k] - low, 240.0f);
            }
    }
    /* A floor no stairs lead to: as the one beyond what stands at its edge. */
    static uint8_t set[T][T];
    memset(set, 0, sizeof set);   /* (by floor: 1 stairs lead there, 2 found) */
    uint8_t *has = set[0];
    for (int k = 0; k < n_st; k++)
        has[stairs[k].a] = has[stairs[k].b] = 1;
    for (int k = 0; k < n_same; k++)
        has[same[k][0]] = has[same[k][1]] = 1;
    for (int pass = 0; pass < 3; pass++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                for (int k = 0; k < 4 && lv_kind[y][x] == L_FLOOR && !has[lv_reg[y][x]]; k++) {
                    int dx = (k == 0) - (k == 1), dy = (k == 3) - (k == 2), n = 1;
                    while (n < 7 && x + n * dx >= 0 && y + n * dy >= 0 && x + n * dx < W && y + n * dy < H &&
                           lv_bar[y + n * dy][x + n * dx])
                        n++;
                    int u = x + n * dx, v = y + n * dy;
                    if (n < 2 || n > 6 || u < 0 || v < 0 || u >= W || v >= H || lv_kind[v][u] != L_FLOOR || !has[lv_reg[v][u]])
                        continue;
                    has[lv_reg[y][x]] = 2;
                    level[lv_reg[y][x]] = level[lv_reg[v][u]];
                }
    /* One that is only the top of something (a dish up some steps of its own):
       that stands on what is south of it, as a wall does, and so does what is
       on it. */
    static uint8_t ground[MAX_REGIONS], top[T][T];
    memset(top, 0, sizeof top);
    memset(ground, 0, sizeof ground);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (lv_kind[y][x] == L_FLOOR && (spots[0][y][x].kind != 't' || spots[0][y][x].loose) &&
                (spots[1][y][x].kind != 't' || spots[1][y][x].loose))
                ground[lv_reg[y][x]] = 1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (lv_kind[y][x] == L_FLOOR && !ground[lv_reg[y][x]] && !has[lv_reg[y][x]])
                lv_kind[y][x] = L_WALL, top[y][x] = 1;
    for (int pass = 0; pass < 3; pass++)   /* (and its rim, where nobody can walk) */
        for (int y = H - 2; y >= 0; y--)
            for (int x = 1; x < W - 1; x++)
                for (int l = 0; l < 2 && !top[y][x]; l++) {
                    const spot *p = &spots[l][y][x];
                    if (p->loose || lv_kind[y][x] >= L_STAIR ||
                        !((p->kind == 't' && (top[y][x - 1] || top[y][x + 1] || top[y + 1][x])) ||
                          (p->kind == 'f' && top[y + 1][x])))
                        continue;
                    lv_kind[y][x] = L_WALL, top[y][x] = 1;
                }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (lv_kind[y][x] == L_FLOOR) {
                lv_lo[y][x] = lv_hi[y][x] = level[lv_reg[y][x]];
                have_levels |= lv_lo[y][x] != 0;
            }
    for (int k = 0; k < n_st; k++) {
        int a = stairs[k].a, b = stairs[k].b;
        float d = stairs[k].d, la = a ? level[a] : b ? level[b] - d : 0, lb = b ? level[b] : la + d;
        if (lb < la)
            lb = la;
        have_levels |= lb != la;
        if (stairs[k].kind != L_STAIR) {
            int x0 = stairs[k].x0, w = stairs[k].x1 - x0 + 1, west = stairs[k].kind == L_WEST;
            for (int y = 0; y < H; y++)
                for (int x = x0; x < x0 + w; x++)
                    if (lv_kind[y][x] == stairs[k].kind && lv_reg[y][x] == k + 1)
                        for (int e = 0; e < 2; e++) {
                            float t = (float)(x + e - x0) / (float)w;
                            lv_side[y][x][e] = la + (lb - la) * (west ? 1 - t : t);
                            lv_lo[y][x] = lv_hi[y][x] = 0.5f * (lv_side[y][x][0] + lv_side[y][x][1]);
                        }
            if (!a && !level[b] && find_shaft(s, k, H, b > 0)) {
                for (int y = 0; y < H; y++)
                    for (int x = x0; x < x0 + w; x++)
                        if (lv_kind[y][x] == stairs[k].kind && lv_reg[y][x] == k + 1)
                            for (int e = 0; e < 2; e++) {
                                int i = west ? x + e - x0 : x0 + w - x - e;
                                lv_side[y][x][e] = i < 1 ? 0 : -8.0f * (float)(i - 1);
                                lv_lo[y][x] = lv_hi[y][x] = 0;
                            }
                have_levels = 1;
                continue;
            }
            /* One that climbs as its picture does, a px for a px, is straight. */
            if (!flight_fits(s, k, la, lb, H))
                continue;
            flight[k].on = 1, flight[k].la = la, flight[k].lb = lb;
            have_levels = 1;
            continue;
        }
        /* The dark rows of the picture are the steps' fronts. */
        static float lum[8 * T];
        int y0 = 8 * stairs[k].y0, y1 = 8 * stairs[k].y1 + 8;
        for (int r = y0; r < y1; r++) {
            float sum = 0, n = 0;
            for (int x = stairs[k].x0; x <= stairs[k].x1; x++)
                for (int u = 1; u < 8 && lv_kind[r / 8][x] == L_STAIR && lv_reg[r / 8][x] == k + 1; u += 3)
                    for (int l = 0; l < 2; l++) {
                        float rgb[3];
                        const ct_scene_layer *L = layer_of(s, l);
                        if (!L || !map_pixel(s, L, 8 * x + u, r, rgb))
                            continue;
                        sum += 0.3f * rgb[0] + 0.55f * rgb[1] + 0.15f * rgb[2];
                        n++;
                        break;
                    }
            lum[r] = n > 0 ? sum / n : 0;
        }
        for (int x = stairs[k].x0; x <= stairs[k].x1; x++)
            for (int y = stairs[k].y0; y <= stairs[k].y1; y++) {
                if (lv_kind[y][x] != L_STAIR || lv_reg[y][x] != k + 1)
                    continue;
                int e = y, fronts = 0;
                while (e + 1 < H && lv_kind[e + 1][x] == L_STAIR && lv_reg[e + 1][x] == k + 1)
                    e++;
                for (int r = 8 * y; r < 8 * e + 8; r++) {
                    float m = 0, n = 0;
                    for (int j = -4; j < 4; j++)
                        if (r + j >= y0 && r + j < y1) {
                            m += lum[r + j];
                            n++;
                        }
                    fronts += lv_riser[r / 8][x][r & 7] = lum[r] < m / n;
                }
                float each = fronts ? (lb - la) / (float)fronts : 0, h = lb;
                for (int r = 8 * y; r < 8 * e + 8; r++) {
                    if (!(r & 7))
                        lv_hi[r / 8][x] = h;
                    h -= lv_riser[r / 8][x][r & 7] ? each : 0;
                    if ((r & 7) == 7)
                        lv_lo[r / 8][x] = h;
                }
                y = e;
            }
    }
    if (!have_levels)
        return;
    /* What is no floor to walk on lies as the nearest; a wall, and what
       stands, on what is south of it. */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            set[y][x] = lv_kind[y][x] == L_FLOOR || lv_kind[y][x] >= L_STAIR;
    for (int pass = 1; pass <= 4; pass++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                for (int k = 0; k < 4 && !set[y][x] && lv_kind[y][x] == L_NONE; k++) {
                    int u = x + (k == 0) - (k == 1), v = y + (k == 3) - (k == 2);
                    if (u < 0 || v < 0 || u >= W || v >= H || !set[v][u] || set[v][u] > pass || lv_kind[v][u] >= L_EAST)
                        continue;
                    float h = k == 3 ? lv_hi[v][u] : lv_lo[v][u];
                    if (lv_bar[y][x] && k < 2 && u + 2 * (x - u) >= 0 && u + 2 * (x - u) < W)
                        for (int j = 1; j <= 2; j++) {   /* a banister: the higher side's */
                            int o = x + (k ? j : -j);
                            if (o >= 0 && o < W && lv_kind[y][o] == L_FLOOR && lv_hi[y][o] > h)
                                h = lv_hi[y][o];
                        }
                    lv_lo[y][x] = lv_hi[y][x] = h;
                    set[y][x] = (uint8_t)(pass + 1);
                }
    /* (a low wall along the map's lower edge has no such thing: it stands on
       the sunken yard behind it, or at the foot of the stairs close by) */
    for (int x = 0; x < W; x++) {
        int y = H - 1, n = 0;
        while (y > 0 && lv_kind[y][x] == L_NONE && !set[y][x])
            y--;
        if (y == H - 1 || lv_kind[y][x] != L_WALL)
            continue;
        while (y - n > 0 && lv_kind[y - n][x] == L_WALL)
            n++;
        float h = n <= 3 && set[y - n][x] ? lv_lo[y - n][x] : 0;
        for (int d = -4; d <= 4 && h >= 0; d++)
            if (x + d >= 0 && x + d < W && lv_kind[y][x + d] == L_STAIR)
                h = lv_lo[y][x + d];
        if (h < 0)
            lv_lo[y + 1][x] = lv_hi[y + 1][x] = h;
    }
    for (int x = 0; x < W; x++)
        for (int y = H - 2; y >= 0; y--)
            if (lv_kind[y][x] == L_WALL)
                lv_lo[y][x] = lv_hi[y][x] = 8.0f * roundf(lv_hi[y + 1][x] / 8.0f);
    /* (the wall behind a straight flight stands in one line) */
    for (int k = 0; k < n_st; k++)
        for (int x = stairs[k].x0; flight[k].on == 1 && x <= stairs[k].x1; x++)
            for (int y = flight[k].top[x] - 1; y >= 0 && lv_kind[y][x] == L_WALL; y--)
                lv_lo[y][x] = lv_hi[y][x] = flight[k].back - 8.0f * (float)flight[k].top[x];
    find_rails(s, W, H);
    for (int l = 0; l < 2; l++)
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                spot *p = &spots[l][y][x];
                /* (a cutout: as where its foot is) */
                int f = p->kind == 'f' && p->loose == 2 ? p->z / 8 - 1 : y;
                f = f < y ? y : f >= H ? H - 1 : f;
                int16_t up = (int16_t)(lv_kind[f][x] == L_STAIR ? lv_lo[f][x] : lv_hi[f][x]);
                if (!p->kind || rails[l][y][x] > 1)
                    continue;
                if (in_shaft[y][x])
                    up = 0;
                for (int r = y; r <= f && p->kind == 'f' && p->loose == 2 && !in_shaft[y][x]; r++)   /* (and so does its banister) */
                    if (lv_kind[r][x] >= L_EAST && flight[lv_reg[r][x] - 1].on == 1) {
                        float front = flight[lv_reg[r][x] - 1].front;
                        if (fabsf((float)p->z + 0.5f * (lv_side[r][x][0] + lv_side[r][x][1]) - front) < 30)
                            up = (int16_t)(front - (float)p->z);
                        break;
                    }
                p->h = (int16_t)(p->h + up);
                p->z = (int16_t)(p->z ? p->z + up : 0);
            }
    find_stairwells(s, n_st);
}

/* The floor's height at map px (x, y). */
static float ground_at(const ct_scene *s, float x, float y)
{
    int u = (int)floorf(x / 8), v = (int)floorf(y / 8);
    if (!have_levels || u < 0 || v < 0 || u >= 2 * s->map_w || v >= 2 * s->map_h)
        return 0;
    if (have_terrain)
        return terrain_at(s, x, y);
    float t = y / 8 - (float)v, e = x / 8 - (float)u;
    if (lv_kind[v][u] >= L_EAST)
        return lv_side[v][u][0] + (lv_side[v][u][1] - lv_side[v][u][0]) * e;
    return lv_hi[v][u] + (lv_lo[v][u] - lv_hi[v][u]) * t;
}

/* A tile of stairs: its px rows as treads and fronts. */
static void emit_steps(build_ctx *c, int l, int x, int y, uint32_t flags)
{
    const ct_scene_layer *L = layer_of(c->s, l);
    uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
    int fronts = 0;
    for (int r = 0; r < 8; r++)
        fronts += lv_riser[y][x][r];
    float each = fronts ? (lv_hi[y][x] - lv_lo[y][x]) / (float)fronts : 0, h = lv_hi[y][x];
    for (int r = 0; r < 8;) {
        int n = r + 1, up = lv_riser[y][x][r];
        while (n < 8 && lv_riser[y][x][n] == up)
            n++;
        float h1 = h - (up ? each * (float)(n - r) : 0), c4[4][3];
        for (int j = 0; j < 4; j++) {
            c4[j][0] = 8.0f * (float)(x + (j & 1));
            c4[j][1] = (j < 2 ? h : h1) + (l ? goes_over(c->s, x, y) ? 0.12f : 0.0f : 0.06f);
            c4[j][2] = (float)(8 * y + (j < 2 ? r : n)) + (j < 2 ? h : h1) + (up && !l ? 0.06f : 0.0f);
        }
        if (s3d_emit_corners(c->m, c4, pack(L, e, up ? S3D_N_SOUTH : S3D_N_UP, flags), 0, 0))
            return;
        s3d_vertex *q = &c->m->v[c->m->nv - 4];
        for (int j = 0; j < 4; j++) {
            q[j].u = (float)(e & 0x4000 ? 8 - 8 * (j & 1) : 8 * (j & 1));
            q[j].v = (float)(j < 2 ? r : n);
            q[j].v = e & 0x8000 ? 8 - q[j].v : q[j].v;
        }
        h = h1;
        r = n;
    }
}

/* The sides of stairs and of floors that lie higher than what is beside them. */
static void emit_level_sides(build_ctx *c)
{
    const ct_scene *s = c->s;
    int W = 2 * s->map_w, H = 2 * s->map_h;
    const float NOWHERE = -1e6f;
    static float at[T + 32][T];   /* the ground's height by where it is */
    static int16_t of[T + 32][T];
    if (!have_levels || have_terrain)
        return;
    for (int z = 0; z < T + 32; z++)
        for (int x = 0; x < T; x++)
            at[z][x] = NOWHERE, of[z][x] = -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (lv_kind[y][x] == L_WALL || lv_kind[y][x] == L_NONE || (lv_kind[y][x] >= L_EAST && flight[lv_reg[y][x] - 1].on))
                continue;
            float h = 0.5f * (lv_lo[y][x] + lv_hi[y][x]);
            int z0 = (int)(((float)(8 * y) + lv_hi[y][x]) / 8), z1 = (int)ceilf(((float)(8 * y + 8) + lv_lo[y][x]) / 8);
            for (int z = z0; z < z1 && z < T + 32; z++)
                if (h > at[z][x]) {
                    at[z][x] = h;
                    of[z][x] = (int16_t)y;
                }
        }
    /* Where a floor and the wall under its south edge do not quite meet. */
    for (int y = 1; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (in_shaft[y][x] || lv_kind[y][x] != L_WALL || (lv_kind[y - 1][x] != L_FLOOR && lv_kind[y - 1][x] != L_NONE))
                continue;
            const spot *w = NULL;
            int l = spots[0][y - 1][x].kind == '_' && !spots[0][y - 1][x].loose && coverage(s, 0, x, y - 1) >= 60 ? 0 : 1;
            for (int k = 0; k < 2 && !w; k++)
                if (spots[k][y][x].kind == 'f' && spots[k][y][x].loose != 2)
                    w = &spots[k][y][x];
            const ct_scene_layer *L = layer_of(s, l);
            if (!w || !L || spots[l][y - 1][x].kind != '_')
                continue;
            float h = lv_lo[y - 1][x], z = (float)(8 * y) + h, c4[4][3];
            if (fabsf((float)w->z - z) < 2 || fabsf((float)w->z - z) > 64)
                continue;
            for (int j = 0; j < 4; j++) {
                c4[j][0] = 8.0f * (float)(x + (j & 1));
                c4[j][1] = j < 2 ? h : (float)(w->h + 8);
                c4[j][2] = j < 2 ? z : (float)w->z;
            }
            uint16_t e = L->tiles[(y - 1) * CT_SCENE_STRIDE + x];
            if (!tile_empty(s, L, e) &&
                s3d_emit_corners(c->m, c4, pack(L, e, S3D_N_UP, S3D_RAISED), (e & 0x4000) != 0, (e & 0x8000) != 0))
                return;
        }
    /* A floor and, next to it in the picture, one that lies higher: between
       them is floor the higher one hid. More of the same. */
    for (int x = 0; x < W; x++)
        for (int y = 0; y + 1 < H; y++) {
            int z0 = y + 1 + lv_lo[y][x] / 8, z1 = y + 1 + lv_lo[y + 1][x] / 8, flat_ = lv_lo[y][x] == lv_hi[y][x] && !in_shaft[y][x] && !in_shaft[y + 1][x];
            for (int k = 0; k < 2 && flat_; k++) {
                int kind = lv_kind[y + k][x], a = spots[0][y + k][x].kind, b = spots[1][y + k][x].kind;
                flat_ = (kind == L_FLOOR || kind == L_NONE) && (a == '_' || b == '_');
            }
            if (!flat_ || z1 <= z0 || z1 > z0 + 8)
                continue;
            for (int z = z0; z < z1 && z < T + 32; z++) {
                static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1};
                int row = (z - z0) & 1 && y > 0 && lv_lo[y - 1][x] == lv_lo[y][x] && (spots[0][y - 1][x].kind == '_' || spots[1][y - 1][x].kind == '_') ? y - 1 : y;
                int m = spots[0][row][x].kind == '_' && (coverage(s, 0, x, row) >= 60 || spots[1][row][x].kind != '_') ? 0 : 1;
                const float o[3] = {8.0f * (float)x, lv_lo[y][x], 8.0f * (float)z};
                if (layer_of(s, m) && !tile_empty(s, layer_of(s, m), layer_of(s, m)->tiles[row * CT_SCENE_STRIDE + x]))
                    emit_tile(c, m, x, row, o, X, Z, S3D_N_UP, S3D_OPAQUE);
            }
        }
    static const float V[3] = {0, -1, 0};
    for (int z = 0; z < T + 32; z++)
        for (int x = 0; x < W; x++)
            for (int d = -1; d <= 1; d += 2) {
                if (at[z][x] == NOWHERE || x + d < 0 || x + d >= W)
                    continue;
                float to = at[z][x + d];
                int j = 1;
                while (to == NOWHERE && ++j <= 9 && x + j * d >= 0 && x + j * d < W)
                    to = at[z][x + j * d];
                if (to == NOWHERE || at[z][x] - to < 5)
                    continue;
                int y = of[z][x], l = spots[0][y][x].kind == '_' && coverage(s, 0, x, y) >= 48 ? 0 : 1;
                if (!layer_of(s, l) || tile_empty(s, layer_of(s, l), layer_of(s, l)->tiles[y * CT_SCENE_STRIDE + x]))
                    continue;
                /* What the higher floor hid of the lower one: more of the same. */
                for (int k = 1, e = x + j * d; k < j; k++) {
                    static const float X[3] = {1, 0, 0}, Z[3] = {0, 0, 1};
                    int from = e + d * ((j - k) & 1), row = of[z][e];
                    if (from < 0 || from >= W || lv_kind[row][from] != L_FLOOR)
                        from = e;
                    int m = spots[0][row][from].kind == '_' && coverage(s, 0, from, row) >= 60 ? 0 : 1;
                    float o[3] = {(float)(8 * (x + k * d)), to, (float)(8 * z)};
                    if (lv_kind[row][from] == L_FLOOR && layer_of(s, m))
                        emit_tile(c, m, from, row, o, X, Z, S3D_N_UP, S3D_OPAQUE);
                }
                for (float h = at[z][x]; h > to; h -= 8) {
                    float o[3] = {(float)(8 * (x + (d > 0))), h, (float)(8 * (z + (d > 0)))}, u[3] = {0, 0, (float)-d};
                    emit_tile(c, l, x, y, o, u, V, d > 0 ? S3D_N_EAST : S3D_N_WEST, S3D_RAISED);
                }
            }
}
