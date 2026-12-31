/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What the water of a map does, for the shader (part of scene3d.c): for each
 * tile of the picture the way it runs and how fast (r, g; 128: it stands),
 * how near the foot of a fall is (b) and how near the shore (a). Water runs
 * towards the falls it goes over; what no fall drains stands. */
enum { W_DRY, W_WATER, W_FALL };
static uint8_t water_kind[T][T];
static uint8_t water_map[T][T][4];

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

static void find_water(const ct_scene *s)
{
    static float lip[T][T], foot[T][T], shore[T][T], vx[2][T][T], vy[2][T][T];
    int W = 2 * s->map_w, H = 2 * s->map_h, n = 0;
    memset(water_map, 0, sizeof water_map);
    for (int y = 0; y < T; y++)
        for (int x = 0; x < T; x++) {
            water_map[y][x][0] = water_map[y][x][1] = 128;
            if (x >= W || y >= H)
                continue;
            if (have_terrain)
                water_kind[y][x] = ter_art[y][x] == A_WATER ? W_WATER : ter_art[y][x] == A_FALL ? W_FALL : W_DRY;
            n += water_kind[y][x] != W_DRY;
        }
    if (!n)
        return;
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
}

int s3d_is_water(int x, int y)
{
    return x >= 0 && y >= 0 && x < 8 * T && y < 8 * T && water_kind[y / 8][x / 8] != W_DRY;
}

const uint8_t *s3d_water_map(void)
{
    return &water_map[0][0][0];
}
