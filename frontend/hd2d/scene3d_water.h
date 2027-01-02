/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What the water of a map does, for the shader (part of scene3d.c): for each
 * pixel of the picture the way it runs and how fast (r, g; 128: it stands),
 * how near the foot of a fall is (b) and how far the shore (a: 255 at 4 px
 * inland, 8 less each px out; 0: no water near). The shore is the art's own:
 * which pixels are water, not which tiles (wet_pixels). Water runs
 * towards the falls it goes over; what no fall drains stands. */
enum { W_DRY, W_WATER, W_FALL };
static int foot_sea[2];   /* the sea past a place's foot: the row it begins at, how many rows (scene3d_border.h) */
static uint8_t water_kind[T][T];
static uint8_t water_map[T][T][4];
enum { WPX = 8 * T };
static uint8_t water_px[WPX][WPX][4];
static int water_any = 2;   /* 1: the last map had some */
static int wet_due[4], water_due;   /* the part of the picture that has some, to be looked at closely (s3d_water_map) */

/* How far each tile is from the ones that are 0, over water alone (px). */
static void water_far(float d[T][T], int W, int H, int any)
{
    static const int8_t at[4][2] = {{-1, 0}, {0, -1}, {-1, -1}, {1, -1}};
    for (int pass = 0; pass < 6; pass++)
        for (int i = 0; i < W * H; i++) {
            int j = pass & 1 ? W * H - 1 - i : i, x = j % W, y = j / W, r = pass & 1 ? -1 : 1;
            if (!any && water_kind[y][x] != W_WATER)
                continue;
            for (int k = 0; k < 4; k++) {
                int u = x + r * at[k][0], v = y + r * at[k][1];
                if (u < 0 || v < 0 || u >= W || v >= H || (!any && water_kind[v][u] != W_WATER))
                    continue;
                d[y][x] = fminf(d[y][x], d[v][u] + (k < 2 ? 8.0f : 11.3f));
            }
        }
}

/* The color that shows at map px (x, y) where the ground lies: -1: none. */
static int ground_color(const ct_scene *s, int x, int y)
{
    int tx = x >> 3, ty = y >> 3, first = goes_over(s, tx, ty), c;
    for (int k = 0; k < 2; k++) {
        int l = first ? !k : k;
        const ct_scene_layer *L = layer_of(s, l);
        /* (what stands there isn't the ground) */
        if (!L || L->bpp != 4 || (shaped && !have_terrain && spots[l][ty][tx].kind && spots[l][ty][tx].kind != '_') || (c = map_color(s, L, x, y)) < 0)
            continue;
        return c;
    }
    return -1;
}

/* All of a tile's; 0xFFFF: none. */
static void ground_colors(const ct_scene *s, int tx, int ty, uint16_t out[64])
{
    int first = goes_over(s, tx, ty);
    memset(out, 0xFF, 64 * sizeof *out);
    if (tx >= 2 * s->map_w || ty >= 2 * s->map_h)
        return;
    for (int k = 1; k >= 0; k--) {   /* back to front */
        int l = first ? !k : k;
        const ct_scene_layer *L = layer_of(s, l);
        if (!L || L->bpp != 4 || (shaped && !have_terrain && spots[l][ty][tx].kind && spots[l][ty][tx].kind != '_'))
            continue;
        uint16_t e = L->tiles[ty * CT_SCENE_STRIDE + tx];
        const uint16_t *pal = &s->cgram[(L->pal_base + (e >> 10 & 7) * 16) & 0xFF];
        for (int y = 0; y < 8; y++) {
            uint32_t a = (uint32_t)(L->chr_base + (e & 0x3FF) * 16 + (e & 0x8000 ? 7 - y : y));
            unsigned w0 = s->vram[a & S3D_ADDR_MASK], w1 = s->vram[(a + 8) & S3D_ADDR_MASK];
            for (int x = 0; x < 8; x++) {
                int sh = e & 0x4000 ? x : 7 - x;
                unsigned c = (w0 >> sh & 1) | (w0 >> (sh + 8) & 1) << 1 | (w1 >> sh & 1) << 2 | (w1 >> (sh + 8) & 1) << 3;
                if (c)
                    out[8 * y + x] = pal[c] & 0x7FFF;
            }
        }
    }
}

static float warm_water;   /* how much of the open water is as warm as wood: with the sun low over it */
float s3d_warm_water(void) { return warm_water; }

/* Which pixels are water. Its colors are learnt from where there is nothing
   else; what has them, in one piece with that, is water, as far as it goes:
   to the art's own edge, in a tile of sand and out of the next one. */
static void wet_pixels(const ct_scene *s, int X0, int Y0, int X1, int Y1)
{
    static uint16_t col[WPX][WPX];
    static uint8_t is[WPX][WPX], to[WPX][WPX];
    static int in_[32768], out_[32768], st[WPX * WPX];
    static uint16_t d[2][WPX][WPX];   /* 1/512 px */
    int n_in = 0, n_out = 0;
    memset(in_, 0, sizeof in_);
    memset(out_, 0, sizeof out_);
    static uint8_t inner[T][T];   /* water, with none but water about it */
    for (int ty = Y0 >> 3; ty <= Y1 >> 3; ty++)
        for (int tx = X0 >> 3; tx <= X1 >> 3; tx++) {
            inner[ty][tx] = water_kind[ty][tx] == W_WATER;
            for (int j = 0; j < 9; j++) {
                int u = tx + j % 3 - 1, v = ty + j / 3 - 1;
                inner[ty][tx] &= u < 0 || v < 0 || u >= 2 * s->map_w || v >= 2 * s->map_h || water_kind[v][u] != W_DRY;
            }
        }
    for (int ty = Y0 >> 3; ty <= Y1 >> 3; ty++)
        for (int tx = X0 >> 3; tx <= X1 >> 3; tx++) {
            int k = water_kind[ty][tx], all = inner[ty][tx];
            uint16_t c64[64];
            ground_colors(s, tx, foot_sea[1] && ty >= foot_sea[0] ? foot_sea[0] - 1 : ty, c64);
            for (int i = 0; i < 64; i++) {
                int c = c64[i];
                col[8 * ty + (i >> 3)][8 * tx + (i & 7)] = (uint16_t)c;
                if (c == 0xFFFF)
                    continue;
                if (all)
                    in_[c]++, n_in++;
                else if (k == W_DRY)
                    out_[c]++, n_out++;
            }
        }
    int warm = 0;
    for (int c = 0; c < 32768 && n_in; c++)
        warm += (c & 31) >= (c >> 10 & 31) + 3 ? in_[c] : 0;
    warm_water = n_in ? (float)warm / (float)n_in : 0;
    for (int y = Y0; y <= Y1; y++)
        for (int x = X0; x <= X1; x++) {
            int c = col[y][x], k = water_kind[y >> 3][x >> 3], r = c & 31, g_ = c >> 5 & 31, u = c >> 10 & 31;
            int blue = u > r + 2 && u >= g_ - 1;
            if (c == 0xFFFF)
                is[y][x] = 0;
            else if (k == W_FALL)
                is[y][x] = r - u < 7;
            else if (n_in > 600) {   /* more at home in the water than on land */
                float a = (float)in_[c] / (float)n_in, b_ = (float)out_[c] / (float)(n_out + 1);
                is[y][x] = a > 0.002f && a > (blue ? 0.7f : 2.0f) * b_;
                is[y][x] |= blue && k == W_WATER && b_ < 0.01f;
            } else {
                is[y][x] = blue && k == W_WATER;
            }
        }
    /* Planks: what is no water's color and warm, and the slots between them:
       a bridge lies over the water, with all that is drawn on that. */
    static uint8_t deck[WPX][WPX], wide[WPX][WPX];
    enum { SLOT = 3 };
    memset(wide, 0, sizeof wide);
    for (int y = Y0; y <= Y1; y++)
        for (int x = X0; x <= X1; x++) {
            int c = col[y][x];
            deck[y][x] = !is[y][x] && c != 0xFFFF && water_kind[y >> 3][x >> 3] != W_FALL && (c & 31) >= (c >> 10 & 31) + 3 && (c & 31) >= 6;
        }
    for (int axis = 0; axis < 2; axis++)   /* closed along either way */
        for (int y = Y0; y <= Y1; y++)
            for (int x = X0; x <= X1; x++) {
                int near_[2] = {deck[y][x], deck[y][x]};
                for (int s_ = 0; s_ < 2; s_++)
                    for (int i = 1; i <= SLOT && !near_[s_]; i++) {
                        int u = axis ? x : x + (s_ ? i : -i), v = axis ? y + (s_ ? i : -i) : y;
                        near_[s_] = u >= X0 && v >= Y0 && u <= X1 && v <= Y1 && deck[v][u];
                    }
                wide[y][x] |= near_[0] && near_[1];
            }
    /* Glints, dither and specks of dirt are neither shore nor land. */
    for (int pass = 0; pass < 2; pass++) {
        static int down[WPX + 5];   /* of each column, the five about this row */
        memset(down, 0, sizeof down);
        for (int v = Y0; v < Y0 + 2 && v <= Y1; v++)
            for (int x = X0; x <= X1; x++)
                down[x + 2] += is[v][x];
        for (int y = Y0; y <= Y1; y++) {
            for (int x = X0; x <= X1 && y + 2 <= Y1; x++)
                down[x + 2] += is[y + 2][x];
            for (int x = X0; x <= X1 && y - 3 >= Y0; x++)
                down[x + 2] -= is[y - 3][x];
            int rows = (y + 2 < Y1 ? y + 2 : Y1) - (y - 2 > Y0 ? y - 2 : Y0) + 1, n = down[X0 + 2] + (X0 < X1 ? down[X0 + 3] : 0);
            for (int x = X0; x <= X1; x++) {
                n += x + 2 <= X1 ? down[x + 4] : 0;
                n -= x - 3 >= X0 ? down[x - 1] : 0;
                int all = rows * ((x + 2 < X1 ? x + 2 : X1) - (x - 2 > X0 ? x - 2 : X0) + 1);
                to[y][x] = is[y][x] ? 3 * n >= all : 2 * n > all + 2;
            }
        }
        memcpy(is, to, sizeof is);
    }
    for (int y = Y0; y <= Y1; y++)         /* (specks of it are none) */
        for (int x = X0; x <= X1; x++) {
            int n = 0;
            for (int k = 0; k < 25 && wide[y][x] && is[y][x]; k++) {
                int u = x + k % 5 - 2, v = y + k / 5 - 2;
                n += u >= X0 && v >= Y0 && u <= X1 && v <= Y1 && wide[v][u];
            }
            if (n >= 13)
                is[y][x] = 0;
        }
    /* Pieces too small, or with no tile that is all water near, are some blue thing. */
    for (int y = Y0; y <= Y1; y++)
        for (int x = X0; x <= X1; x++) {
            if (is[y][x] != 1)
                continue;
            int n = 0, from = 0, wet = 0;
            st[n++] = y * WPX + x;
            is[y][x] = 2;
            while (from < n) {
                int q = st[from++], qx = q % WPX, qy = q / WPX;
                wet += water_kind[qy >> 3][qx >> 3] != W_DRY;
                for (int k = 0; k < 4; k++) {
                    int u = qx + (k == 0) - (k == 1), v = qy + (k == 2) - (k == 3);
                    if (u < X0 || v < Y0 || u > X1 || v > Y1 || is[v][u] != 1)
                        continue;
                    is[v][u] = 2;
                    st[n++] = v * WPX + u;
                }
            }
            for (int k = 0; k < n && (n < 220 || 2 * wet < n); k++)
                is[st[k] / WPX][st[k] % WPX] = 0;
        }
    /* How far in, and how far out. */
    enum { ONE = 512, SLANT = 724, FAR_ = 99 * ONE };
    for (int w = 0; w < 2; w++) {
        for (int y = Y0; y <= Y1; y++)
            for (int x = X0; x <= X1; x++)
                d[w][y][x] = (is[y][x] != 0) == w ? 0 : FAR_;
        for (int pass = 0; pass < 2; pass++)
            for (int j = 0; j <= Y1 - Y0; j++) {
                int y = pass ? Y1 - j : Y0 + j, r = pass ? 1 : -1;
                uint16_t *a = d[w][y];
                if (j) {   /* from the row before, then along this one */
                    const uint16_t *b = d[w][y + r];
                    for (int x = X0; x <= X1; x++) {
                        int m = b[x] + ONE, p = (x > X0 ? b[x - 1] : FAR_) + SLANT, q = (x < X1 ? b[x + 1] : FAR_) + SLANT;
                        m = p < m ? p : m;
                        m = q < m ? q : m;
                        a[x] = (uint16_t)(m < a[x] ? m : a[x]);
                    }
                }
                int m = FAR_;
                for (int i = 0; i <= X1 - X0; i++) {
                    int x = pass ? X1 - i : X0 + i;
                    m += ONE;
                    m = a[x] < m ? a[x] : m;
                    a[x] = (uint16_t)m;
                }
            }
    }
    for (int y = Y0; y <= Y1; y++) {
        static float row[T + 1][3];
        float fy = ((float)y + 0.5f) / 8 - 0.5f;
        int ty = (int)fy, uy = ty + 1 < T ? ty + 1 : ty;
        fy = fy < 0 ? 0 : fy - (float)ty;
        for (int tx = X0 > 8 ? (X0 >> 3) - 1 : 0; tx <= (X1 >> 3) + 1; tx++)
            for (int k = 0; k < 3; k++)
                row[tx][k] = tx < T ? (float)water_map[ty][tx][k] * (1 - fy) + (float)water_map[uy][tx][k] * fy : row[T - 1][k];
        for (int x = X0; x <= X1; x++) {
            float in2 = is[y][x] ? (float)d[0][y][x] / ONE - 0.5f : 0.5f - (float)d[1][y][x] / ONE;   /* px from the edge, < 0: on land */
            int at = x - 4 < 0 ? 0 : x - 4, tx = at >> 3;
            float fx = x < 4 ? 0 : ((float)(at & 7) + 0.5f) / 8;
            for (int k = 0; k < 3; k++)
                water_px[y][x][k] = (uint8_t)(row[tx][k] * (1 - fx) + row[tx + 1][k] * fx + 0.5f);
            float a = 1 - ((in2 > -4 ? in2 : -4) + 4) / 32;
            water_px[y][x][3] = (uint8_t)(255 * (a < 0.004f ? 0.004f : a));   /* (0 is for: none at all) */
        }
    }
}

/* A tile of still, nearly black water (ct_scene.water 2). */
static int dark_pool(const ct_scene *s, int x, int y)
{
    for (int k = 0; k < 16; k++) {
        int c = ground_color(s, 8 * x + 2 * (k & 3), 8 * y + 2 * (k >> 2));
        if (c < 0 || (c & 31) > 1 || (c >> 5 & 31) < 3 || (c >> 5 & 31) > 5 || (c >> 10 & 31) < 1 || (c >> 10 & 31) > 5)
            return 0;
    }
    return 1;
}

static void find_water(const ct_scene *s)
{
    static float lip[T][T], foot[T][T], shore[T][T], vx[2][T][T], vy[2][T][T];
    int W = 2 * s->map_w, H = 2 * s->map_h, n = 0;
    memset(water_map, 0, sizeof water_map);
    water_due = 0;
    int had = water_any, X0 = W, Y0 = H, X1 = 0, Y1 = 0;
    water_any = had ? 2 : 0;   /* (2: none, but the last one's has to go) */
    for (int y = 0; y < T; y++)
        for (int x = 0; x < T; x++) {
            water_map[y][x][0] = water_map[y][x][1] = 128;
            if (x >= W || y >= H)
                continue;
            if (have_terrain)
                water_kind[y][x] = ter_art[y][x] == A_WATER ? W_WATER : ter_art[y][x] == A_FALL ? W_FALL : W_DRY;
            if (s->water == 2 && water_kind[y][x] == W_DRY && dark_pool(s, x, y))
                water_kind[y][x] = W_WATER;
            if (have_terrain && foot_sea[1] && y >= foot_sea[0])   /* (past the place's foot: emit_foot) */
                water_kind[y][x] = y < foot_sea[0] + foot_sea[1] && ter_art[foot_sea[0] - 1][x] == A_WATER ? W_WATER : W_DRY;
            n += water_kind[y][x] != W_DRY;
            if (water_kind[y][x] != W_DRY) {
                X0 = x < X0 ? x : X0, X1 = x > X1 ? x : X1;
                Y0 = y < Y0 ? y : Y0, Y1 = y > Y1 ? y : Y1;
            }
        }
    if (!n)
        return;
    water_any = 1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int k = water_kind[y][x];
            int down = y + 1 < H && water_kind[y + 1][x] == W_FALL, up = y > 0 && water_kind[y - 1][x] == W_FALL;
            lip[y][x] = k == W_WATER && down ? 0.0f : 9e3f;
            foot[y][x] = (k == W_WATER && up) || (k == W_FALL && y + 1 < H && water_kind[y + 1][x] == W_WATER) ? 0.0f : 9e3f;
            shore[y][x] = k == W_DRY ? 0.0f : 9e3f;
        }
    water_far(lip, W, H, 0);
    water_far(foot, W, H, 1);
    water_far(shore, W, H, 1);
    memset(vx, 0, sizeof vx);
    memset(vy, 0, sizeof vy);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (water_kind[y][x] != W_WATER || lip[y][x] > 8e3f)
                continue;
            float gx = 0, gy = lip[y][x] < 1 ? 1.0f : 0.0f, amt = 1.15f - lip[y][x] / 170.0f;
            for (int k = 0; k < 9; k++) {   /* down the distance */
                int u = x + k % 3 - 1, v = y + k / 3 - 1;
                if (u < 0 || v < 0 || u >= W || v >= H || water_kind[v][u] != W_WATER)
                    continue;
                float d = lip[y][x] - lip[v][u];
                gx += d * (float)(u - x);
                gy += d * (float)(v - y);
            }
            float r = sqrtf(gx * gx + gy * gy);
            amt = amt < 0 ? 0 : amt > 1 ? 1 : amt;
            vx[0][y][x] = r > 0.01f ? gx / r * amt : 0;
            vy[0][y][x] = r > 0.01f ? gy / r * amt : 0;
        }
    for (int pass = 0; pass < 6; pass++)   /* no corners in it */
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                float a = 0, b = 0, w = 0;
                for (int k = 0; k < 9; k++) {
                    int u = x + k % 3 - 1, v = y + k / 3 - 1;
                    if (u < 0 || v < 0 || u >= W || v >= H || water_kind[v][u] != W_WATER)
                        continue;
                    a += vx[pass & 1][v][u];
                    b += vy[pass & 1][v][u];
                    w++;
                }
                vx[~pass & 1][y][x] = w > 0 ? a / w : 0;   /* (dry tiles too: read between tiles) */
                vy[~pass & 1][y][x] = w > 0 ? b / w : 0;
            }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t *m = water_map[y][x];
            m[0] = (uint8_t)(128.0f + 127.0f * vx[0][y][x]);
            m[1] = (uint8_t)(128.0f + 127.0f * vy[0][y][x]);
            m[2] = (uint8_t)(255.0f * fmaxf(0, 1 - foot[y][x] / 44.0f));
            m[3] = (uint8_t)(255.0f * fmaxf(0, 1 - shore[y][x] / 32.0f));
        }
    X0 = X0 > 2 ? X0 - 2 : 0, Y0 = Y0 > 2 ? Y0 - 2 : 0;
    X1 = X1 + 2 < W ? X1 + 2 : W - 1, Y1 = Y1 + 2 < H ? Y1 + 2 : H - 1;
    memcpy(wet_due, (const int[4]){8 * X0, 8 * Y0, 8 * X1 + 7, 8 * Y1 + 7}, sizeof wet_due);
    water_due = 1;
}

int s3d_is_water(int x, int y)
{
    return x >= 0 && y >= 0 && x < 8 * T && y < 8 * T && water_kind[y / 8][x / 8] != W_DRY;
}

static const ct_scene *without_chests(const ct_scene *s);
const uint8_t *s3d_water_map(const ct_scene *s)
{
    if (!water_any)
        return NULL;
    for (int k = 0; k < WPX * WPX; k++)
        memcpy(water_px[k / WPX][k % WPX], (const uint8_t[4]){128, 128, 0, 255}, 4);
    if (water_due)
        wet_pixels(s->mode == CT_SCENE_FIELD ? without_chests(s) : s, wet_due[0], wet_due[1], wet_due[2], wet_due[3]);
    water_due = 0;
    water_any &= 1;
    return &water_px[0][0][0];
}

static float spills[10][4];
static int n_spills;
static uint32_t sewer_of = ~0u;
int s3d_sewer_ready(const ct_scene *s)
{
    if (sewer_of != s->map_id)
        s3d_sewer_map(s);
    return 1;
}

const uint8_t *s3d_sewer_map(const ct_scene *s)
{
    const ct_scene_layer *under = layer_of(s, 0), *sheet = layer_of(s, 1);
    memset(water_px, 0, sizeof water_px);
    n_spills = 0;
    sewer_of = s->map_id;
    if (!under || !sheet)
        return &water_px[0][0][0];
    int W = 16 * s->map_w, H = 16 * s->map_h;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int e = sheet->tiles[(y >> 3) * CT_SCENE_STRIDE + (x >> 3)] & 0x3FF;
            if (e == 0x3FA && !(x & 7) && !(y & 7) && n_spills < 10)
                spills[n_spills][0] = (float)x + 8, spills[n_spills++][1] = (float)y + 2;
            /* (where a pipe spills its drops are drawn in the sheet, with gaps) */
            if ((e == 0x3CA || e == 0x3CB || e == 0x3DA || e == 0x3DB || e == 0x3EA || e == 0x3EB) && map_color(s, sheet, x, y) >= 0)
                water_px[y][x][3] = 100;   /* (running down) */
            if (!((e >= 0x3B4 && e <= 0x3B6 && map_color(s, sheet, x, y) >= 0) || e == 0x3FA || e == 0x3FB))
                continue;
            int c = map_color(s, under, x, y);
            uint8_t *m = water_px[y][x];
            m[0] = c < 0 ? 0 : (uint8_t)(255 * (9 * (c & 31) + 17 * (c >> 5 & 31) + 6 * (c >> 10 & 31)) / (32 * 31));
            m[3] = 255;
            if (!y || water_px[y - 1][x][3] != 255)
                m[1] = m[0] > 20 ? 255 : 0;
            else
                m[1] = water_px[y - 1][x][1] > 8 ? (uint8_t)(water_px[y - 1][x][1] - 8) : 0;
            /* and the wall above it, upside down */
            int d = (255 - m[1]) / 8, up = y - 2 * d - 2;
            if (m[1] && d < 20 && up >= 0 && water_px[up][x][3] != 255 && (c = map_color(s, under, x, up)) >= 0) {
                int lum = 255 * (9 * (c & 31) + 17 * (c >> 5 & 31) + 6 * (c >> 10 & 31)) / (32 * 31);
                m[0] = (uint8_t)((m[0] + lum) / 2);
            }
        }
    for (int pass = 0; pass < 2; pass++)   /* how far the bank is */
        for (int i = 0; i < W * H; i++) {
            int j = pass ? W * H - 1 - i : i, x = j % W, y = j / W, r = pass ? 1 : -1, near_ = 0;
            uint8_t *m = water_px[y][x];
            if (m[3] != 255) {
                m[2] = 255;
                continue;
            }
            static const int8_t to[4][3] = {{1, 0, 8}, {0, 1, 8}, {1, 1, 11}, {-1, 1, 11}};
            for (int k = 0; k < 4; k++) {
                int u = x + r * to[k][0], v = y + r * to[k][1];
                int there = u < 0 || v < 0 || u >= W || v >= H ? 0 : water_px[v][u][2];
                near_ = there - to[k][2] > near_ ? there - to[k][2] : near_;
            }
            m[2] = (uint8_t)(near_ > m[2] ? near_ : m[2]);
        }
    return &water_px[0][0][0];
}

float s3d_sewer_at(float x, float y)
{
    if (x < 0 || y < 0 || x >= WPX || y >= WPX || water_px[(int)y][(int)x][3] != 255)
        return -1;
    return (float)(255 - water_px[(int)y][(int)x][2]) / 8;
}

int s3d_sewer_spills(float at[][4], int most)
{
    int n = n_spills < most ? n_spills : most;
    memcpy(at, spills, (size_t)n * sizeof *spills);
    return n;
}
