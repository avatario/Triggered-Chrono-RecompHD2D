// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dark that lies about wicked places (scene3d_air.h): one sheet, as high
// as a waist, over all the floor there is, which who walks through it drives apart. A small flow on a grid
// that goes with the view: who moves pushes it, it has to go round them and
// so curls; it carries the sheet's thickness, and how far its picture has
// been dragged. What is torn open closes from its edges, in some seconds.
enum { FW = 144, FH = 104, FC = 4, FB = 2, BW = FW / FB, BH = FH / FB };   /* cells of 4 px; floor and mesh by 8 */
typedef float fog_field[FH][FW];
static fog_field f_u, f_v, f_d, f_ox, f_oy, f_new[5], f_p, f_w;
static struct fog_block { float on, y[4]; uint8_t is; } fb[BH][BW], fb_new[BH][BW];   /* is there floor: eased; how high, at its corners */
static int fog_x0, fog_y0, fog_live, fog_at;
static float fog_age, fog_was[64][2], fog_go[64][2];
static int fog_n;

static int fog_here(void)   /* the dark; or mist, or the fog of a foggy day, which are pale */
{
    return low_fog && (air_is == AIR_WISPS || air_is == AIR_FOG || air_is == AIR_MIST);
}
static void fog_clear(void)
{
    fog_live = 0;
}
static void fog_shift(int dx, int dy)   /* by blocks */
{
    static fog_field t;
    float (*all[5])[FW] = {f_u, f_v, f_d, f_ox, f_oy};
    for (int n = 0; n < 5; n++) {
        for (int y = 0; y < FH; y++)
            for (int x = 0; x < FW; x++) {
                int a = x + dx * FB, b = y + dy * FB;
                t[y][x] = a >= 0 && b >= 0 && a < FW && b < FH ? all[n][b][a] : n == 2 ? 1.0f : 0.0f;
            }
        memcpy(all[n], t, sizeof t);
    }
    for (int y = 0; y < BH; y++)
        for (int x = 0; x < BW; x++) {
            int a = x + dx, b = y + dy;
            fb_new[y][x] = a >= 0 && b >= 0 && a < BW && b < BH ? fb[b][a] : (struct fog_block){0};
        }
    memcpy(fb, fb_new, sizeof fb);
}
/* Something taller than the fog that the map's own ground doesn't tell of: it
   fills in round that. */
static int fog_stands(const ct_scene *s, float x, float y)
{
    const int16_t *p = s->prism;
    return p[4] && x > (float)p[0] - 3 && x < (float)p[2] + 3 && y > (float)p[1] - 3 && y < (float)p[3] + 3;
}
/* Floor right here, be it next to a wall, a step or a door; not the plain
   filling past the walls (scene3d_air.h, floor_there). */
static int fog_floor(const ct_scene *s, float x, float y)
{
    int cx = (int)x >> 4, cy = (int)y >> 4;
    float hue = 0, c[3];
    if (fog_stands(s, x, y))
        return 0;
    if (x < 4 || y < 4 || cx >= s->map_w || cy >= s->map_h)
        return 0;
    if (s->sky && air_is != AIR_WISPS)   /* (outside it lies over all there is, water too) */
        return !seen_ || seen_(x, y) >= 0.5f;
    const ct_scene_cell *q = &s->cells[cy * CT_SCENE_MAX_CELLS + cx];
    if ((q->cls != CT_CELL_FLOOR && q->cls != CT_CELL_FLAT && q->cls != CT_CELL_STAIRS) || s3d_is_water((int)x, (int)y) || !ground_mean(s, x, y, c) || c[0] + c[1] + c[2] < 0.10f || (seen_ && seen_(x, y) < 0.5f))
        return 0;
    int c_[16], same = 0;
    for (int j = 0; j < 16; j++) {
        int p = c_[j] = s3d_color_at(s, (int)x + 2 * (j % 4) - 3, (int)y + 2 * (j / 4) - 3), n = 0;
        hue = fmaxf(hue, p < 0 ? 0 : (float)abs((p & 31) - (p >> 10 & 31)));
        for (int k = 0; k <= j; k++)
            n += c_[k] == p;
        same = n > same ? n : same;
    }
    return same <= 11 || (same == 16 && hue >= 3);   /* (or a plain carpet) */
}
/* A pit, say: floor not far off on every side of it. */
static int fog_over(int x, int y, int *from)
{
    static const signed char way[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (int k = 0; k < 4; k++) {
        int n = 1;
        for (; n <= 6; n++) {
            int a = x + n * way[k][0], b = y + n * way[k][1];
            if (a < 0 || b < 0 || a >= BW || b >= BH)
                return 0;
            if (fb[b][a].is) {
                *from = k ? *from : b * BW + a;
                break;
            }
        }
        if (n > 6)
            return 0;
    }
    return 1;
}
static void fog_step(const ct_scene *s, float dt)
{
    int wx = ((int)look[0] - FW * FC / 2) & ~(FC * FB - 1), wy = ((int)(look[2] - look[1]) - FH * FC / 2 - 24) & ~(FC * FB - 1);
    dt = fminf(dt, 0.034f);
    if (!fog_live) {
        memset(f_u, 0, sizeof f_u), memset(f_v, 0, sizeof f_v), memset(f_ox, 0, sizeof f_ox), memset(f_oy, 0, sizeof f_oy), memset(fb, 0, sizeof fb);
        for (int y = 0; y < FH; y++)
            for (int x = 0; x < FW; x++)
                f_d[y][x] = 1;
        fog_x0 = wx, fog_y0 = wy, fog_live = 1, fog_age = 0, fog_n = 0, fog_at = 0;
    }
    if (wx != fog_x0 || wy != fog_y0) {
        fog_shift((wx - fog_x0) / (FC * FB), (wy - fog_y0) / (FC * FB));
        fog_x0 = wx, fog_y0 = wy;
    }
    fog_age += dt;
    for (int n = 0; n < 230; n++) {   /* some of the floor each time: all of it in a quarter of a second */
        int x = fog_at % BW, y = fog_at / BW, half_ = FC * FB / 2;
        float mx = (float)(fog_x0 + x * FC * FB + half_), my = (float)(fog_y0 + y * FC * FB + half_), h = s3d_floor_at(s, mx, my);
        fb[y][x].is = (uint8_t)fog_floor(s, mx, my);
        for (int i = 0; i < 4; i++) {   /* (a slope goes on; a ledge is a ledge) */
            float e = s3d_floor_at(s, mx + (float)(i & 1 ? half_ : -half_), my + (float)(i >> 1 ? half_ : -half_));
            fb[y][x].y[i] = fabsf(e - h) < 6 ? e : h;
        }
        fog_at = (fog_at + 1) % (BW * BH);
    }
    for (int y = 0; y < BH; y++)
        for (int x = 0; x < BW; x++) {
            int from = 0, on = fb[y][x].is || (!fog_stands(s, (float)(fog_x0 + x * FC * FB + FC), (float)(fog_y0 + y * FC * FB + FC)) && fog_over(x, y, &from));
            if (on && !fb[y][x].is)
                for (int i = 0; i < 4; i++)
                    fb[y][x].y[i] = fb[from / BW][from % BW].y[1];
            fb[y][x].on += fminf(1.6f * dt, 1) * ((float)on - fb[y][x].on);
        }
    /* Who walks there. */
    int known = fog_n;
    fog_n = s->n_objects < 64 ? s->n_objects : 64;
    for (int j = 0; j < fog_n; j++) {
        float x = (float)s->object[j].x, y = (float)s->object[j].y, gx = 0, gy = 0;
        if (j < known && dt > 0)
            gx = (x - fog_was[j][0]) / dt, gy = (y - fog_was[j][1]) / dt;
        else
            fog_go[j][0] = fog_go[j][1] = 0;
        fog_was[j][0] = x, fog_was[j][1] = y;
        if (!s->object[j].n_pieces || fabsf(gx) + fabsf(gy) > 700)   /* (put elsewhere, not gone there) */
            gx = gy = 0;
        fog_go[j][0] += 0.25f * (gx - fog_go[j][0]), fog_go[j][1] += 0.25f * (gy - fog_go[j][1]);
        gx = fog_go[j][0], gy = fog_go[j][1];
        float fast = sqrtf(gx * gx + gy * gy), cx = (x - (float)fog_x0) / FC, cy = (y - 3 - (float)fog_y0) / FC, go = fminf(fast / 70, 1);
        if (fast < 6)
            continue;
        for (int b = (int)cy - 6; b <= (int)cy + 6; b++)
            for (int a = (int)cx - 6; a <= (int)cx + 6; a++) {
                if (a < 1 || b < 1 || a >= FW - 1 || b >= FH - 1)
                    continue;
                float dx = (float)a - cx, dy = ((float)b - cy) * 1.25f, r2 = dx * dx + dy * dy, near_ = expf(-r2 / 5.0f), r = sqrtf(r2) + 0.3f;
                float k = fminf(14 * dt, 1) * near_, out_ = 26 * go;
                f_u[b][a] += k * (0.95f * gx + out_ * dx / r - f_u[b][a]);
                f_v[b][a] += k * (0.95f * gy + out_ * dy / r - f_v[b][a]);
                f_d[b][a] -= fminf(9.0f * dt * go * expf(-r2 / 4.2f), 1) * f_d[b][a];
            }
    }
    for (int k = 0; k < n_glooms; k++) {   /* what rises out of it stirs it a little */
        float cx = (glooms[k].x - (float)fog_x0) / FC, cy = (glooms[k].y - (float)fog_y0) / FC, way = glooms[k].seed < 0.5f ? -1.0f : 1.0f;
        for (int b = (int)cy - 5; b <= (int)cy + 5; b++)
            for (int a = (int)cx - 5; a <= (int)cx + 5; a++)
                if (a > 0 && b > 0 && a < FW - 1 && b < FH - 1) {
                    float dx = (float)a - cx, dy = (float)b - cy, g = fminf(1.6f * dt, 1) * expf(-(dx * dx + dy * dy) / 8);
                    f_u[b][a] += g * (-7 * way * dy - f_u[b][a]), f_v[b][a] += g * (7 * way * dx - f_v[b][a]);
                }
    }
    /* Its eddies kept alive, and the walls that hold it. */
    for (int y = 1; y < FH - 1; y++)
        for (int x = 1; x < FW - 1; x++)
            f_w[y][x] = 0.5f * (f_v[y][x + 1] - f_v[y][x - 1] - f_u[y + 1][x] + f_u[y - 1][x]);
    for (int y = 2; y < FH - 2; y++)
        for (int x = 2; x < FW - 2; x++) {
            float gx = fabsf(f_w[y][x + 1]) - fabsf(f_w[y][x - 1]), gy = fabsf(f_w[y + 1][x]) - fabsf(f_w[y - 1][x]), l = sqrtf(gx * gx + gy * gy) + 1e-2f;
            f_u[y][x] += 2.6f * dt * gy / l * f_w[y][x], f_v[y][x] -= 2.6f * dt * gx / l * f_w[y][x];
        }
    float keep = expf(-0.75f * dt);
    for (int y = 0; y < FH; y++)
        for (int x = 0; x < FW; x++) {
            float on = keep * (0.15f + 0.85f * fb[y / FB][x / FB].on);
            if (!x || !y || x == FW - 1 || y == FH - 1)
                on = 0;
            f_u[y][x] *= on, f_v[y][x] *= on;
        }
    for (int y = 1; y < FH - 1; y++)
        for (int x = 1; x < FW - 1; x++)
            f_w[y][x] = 0.5f * (f_u[y][x + 1] - f_u[y][x - 1] + f_v[y + 1][x] - f_v[y - 1][x]);
    for (int n = 0; n < 14; n++)   /* (it can't pile up: it has to go round) */
        for (int y = 1; y < FH - 1; y++)
            for (int x = 1; x < FW - 1; x++)
                f_p[y][x] += 1.5f * (0.25f * (f_p[y][x - 1] + f_p[y][x + 1] + f_p[y - 1][x] + f_p[y + 1][x] - f_w[y][x]) - f_p[y][x]);
    for (int y = 1; y < FH - 1; y++)
        for (int x = 1; x < FW - 1; x++)
            f_u[y][x] -= 0.5f * (f_p[y][x + 1] - f_p[y][x - 1]), f_v[y][x] -= 0.5f * (f_p[y + 1][x] - f_p[y - 1][x]);
    /* All of it goes along; what is torn grows together from where it is whole. */
    float back = expf(-0.34f * dt);
    for (int y = 0; y < FH; y++)
        for (int x = 0; x < FW; x++) {
            float sx = f_u[y][x] * dt, sy = f_v[y][x] * dt, a = fminf(fmaxf((float)x - sx / FC, 0), FW - 1.001f), b = fminf(fmaxf((float)y - sy / FC, 0), FH - 1.001f);
            int i = (int)a, j = (int)b;
            float fx = a - (float)i, fy = b - (float)j, w0 = (1 - fx) * (1 - fy), w1 = fx * (1 - fy), w2 = (1 - fx) * fy, w3 = fx * fy;
#define AT_(f) (w0 * f[j][i] + w1 * f[j][i + 1] + w2 * f[j + 1][i] + w3 * f[j + 1][i + 1])
            f_new[0][y][x] = AT_(f_u), f_new[1][y][x] = AT_(f_v);
            f_new[3][y][x] = (AT_(f_ox) - sx) * back, f_new[4][y][x] = (AT_(f_oy) - sy) * back;
            float d = AT_(f_d), all = 0;
#undef AT_
            if (x && y && x < FW - 1 && y < FH - 1)
                all = f_d[y][x - 1] + f_d[y][x + 1] + f_d[y - 1][x] + f_d[y + 1][x] - 4 * f_d[y][x];
            d += dt * (0.22f * all + 0.55f * d * (1 - d) + 0.012f * (1 - d));
            f_new[2][y][x] = fminf(fmaxf(d, 0), 1);
        }
    memcpy(f_u, f_new[0], sizeof f_u), memcpy(f_v, f_new[1], sizeof f_v), memcpy(f_d, f_new[2], sizeof f_d), memcpy(f_ox, f_new[3], sizeof f_ox), memcpy(f_oy, f_new[4], sizeof f_oy);
}
static float fog_thick(int x, int y)   /* (of the cells about it: the mesh is the coarser) */
{
    float all = 0;
    for (int b = -1; b <= 1; b++)
        for (int a = -1; a <= 1; a++)
            all += (float)((2 - abs(a)) * (2 - abs(b))) * f_d[y + b < 0 ? 0 : y + b][x + a < 0 ? 0 : x + a];
    return all / 16;
}
/* Outside it has no walls to end at: it thins out over two blocks, and lies
   smooth over ledges. At the mesh's corners. */
static float fo_on[BH + 1][BW + 1], fo_y[BH + 1][BW + 1];
static void fog_soft(void)
{
    static float a_[BH + 1][BW + 1], h_[BH + 1][BW + 1];
    for (int y = 0; y <= BH; y++)
        for (int x = 0; x <= BW; x++) {
            float on = 0, h = 0;
            for (int i = x - 3; i < x + 3; i++)
                if (i >= 0 && i < BW && y < BH)
                    on += fb[y][i].on, h += fb[y][i].on * 0.25f * (fb[y][i].y[0] + fb[y][i].y[1] + fb[y][i].y[2] + fb[y][i].y[3]);
            a_[y][x] = on, h_[y][x] = h;
        }
    for (int y = 0; y <= BH; y++)
        for (int x = 0; x <= BW; x++) {
            float on = 0, h = 0;
            for (int j = y - 3; j < y + 3; j++)
                if (j >= 0 && j < BH)
                    on += a_[j][x], h += h_[j][x];
            fo_y[y][x] = on > 0.01f ? h / on : 0, fo_on[y][x] = ease((on / 36 - 0.5f) * 2);
        }
}
static float fog_end(int x, int y)   /* the grid may end within a wide view: softly */
{
    int a = x < BW - 1 - x ? x : BW - 1 - x, b = y < BH - 1 - y ? y : BH - 1 - y;
    return ease((float)(a < b ? a : b) / 5);
}
static void fog_draw(void)
{
    static const signed char at[6][2] = {{0, 0}, {1, 0}, {0, 1}, {0, 1}, {1, 0}, {1, 1}};
    float show = (0.4f + 0.6f * calm) * ease((fog_age - 0.2f) / 2);
    if (!fog_live || show < 0.01f)
        return;
    int pale = air_is != AIR_WISPS;
    float col[3] = {0, 0, 0};
    if (pale)
        airy(air_is == AIR_MIST && now && now->life & CT_LIFE_HUMID ? (const float[3]){0.90f, 0.93f, 0.84f} : (const float[3]){0.80f, 0.85f, 0.90f}, col);
    int open = pale;
    if (open)
        fog_soft();
    for (int y = 0; y < BH - 1; y++)
        for (int x = 0; x < BW - 1 && nq < MAX_Q; x++) {
            if (fb[y][x].on < 0.02f || (open && fo_on[y][x] + fo_on[y][x + 1] + fo_on[y + 1][x] + fo_on[y + 1][x + 1] < 0.02f))
                continue;
            for (int i = 0; i < 6; i++) {
                int a = x + at[i][0], b = y + at[i][1];
                float px = (float)(fog_x0 + a * FC * FB), py = (float)(fog_y0 + b * FC * FB), h = open ? fo_y[b][a] : fb[y][x].y[2 * at[i][1] + at[i][0]], thick = fog_thick(a * FB, b * FB);
                float roll = 1.8f * sinf(0.045f * px + 0.5f * clock_) + 1.5f * sinf(0.061f * py - 0.43f * clock_ + 0.02f * px);   /* (it heaves; lower where it is thin) */
                if (pale)
                    roll = 1 + 1.7f * roll;
                quads[6 * nq + i] = (s3d_drop){px, h + (12 + roll) * (0.35f + 0.65f * thick), py + h, px + f_ox[b * FB][a * FB], py + f_oy[b * FB][a * FB],
                                               thick, fog_end(a, b) * (open ? fo_on[b][a] : fb[y][x].on), show, pale ? Q_MIST : Q_GLOOM_FOG, col[0], col[1], col[2]};
            }
            nq++;
        }
}
