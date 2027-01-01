/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The little lamps, buttons and screens drawn into a place's machines (part of
 * scene3d.c: included there). The shader lets each such pixel shine; here is
 * where enough of them are together to light what is around them. The same
 * rule in both: strong red, green, cyan or blue, no gold and no paint. */
static float panel_px(const float *c)
{
    float hi = fmaxf(c[0], fmaxf(c[1], c[2])), lo = fminf(c[0], fminf(c[1], c[2]));
    if (hi < 0.50f || hi - lo < 0.55f * hi || (c[0] >= c[1] && c[1] > 0.45f * c[0] && c[2] < c[1]))
        return 0;
    return hi;
}

int s3d_find_panels(const ct_scene *s, const s3d_mesh *map, s3d_panel *out, int max)
{
    static struct { uint8_t known, n, x, y, r, g, b; } seen[8 * 1024];
    static struct { float x, y, n, c[3]; int l, px, py, most; } at[S3D_PANELS];
    int n = 0, kept = 0;
    if (!s->panels || s->mode != CT_SCENE_FIELD || !s->vram || !s->cgram)
        return 0;
    for (int l = 0; l < 2; l++) {
        const ct_scene_layer *L = layer_of(s, l);
        if (!L || L->bpp != 4)
            continue;
        memset(seen, 0, sizeof seen);
        for (int y = 0; y < 2 * s->map_h; y++)
            for (int x = 0; x < 2 * s->map_w; x++) {
                uint16_t e = L->tiles[y * CT_SCENE_STRIDE + x];
                int k = (e & 0x3FF) | (e >> 10 & 7) << 10, hid = 0;
                if (!seen[k].known) {
                    float sum[3] = {0}, px = 0, py = 0;
                    int m = 0;
                    for (int i = 0; i < 64; i++) {
                        float c[3];
                        if (!map_pixel(s, L, 8 * x + (i & 7), 8 * y + (i >> 3), c) || panel_px(c) <= 0)
                            continue;
                        px += (float)(e & 0x4000 ? 7 - (i & 7) : i & 7), py += (float)(e & 0x8000 ? 7 - (i >> 3) : i >> 3);
                        for (int j = 0; j < 3; j++)
                            sum[j] += c[j];
                        m++;
                    }
                    seen[k].known = 1;
                    if (m > 1) {
                        seen[k].n = (uint8_t)m, seen[k].x = (uint8_t)(px / (float)m + 0.5f), seen[k].y = (uint8_t)(py / (float)m + 0.5f);
                        seen[k].r = (uint8_t)(255 * sum[0] / (float)m), seen[k].g = (uint8_t)(255 * sum[1] / (float)m), seen[k].b = (uint8_t)(255 * sum[2] / (float)m);
                    }
                }
                if (!seen[k].n)
                    continue;
                int X = 8 * x + (e & 0x4000 ? 7 - seen[k].x : seen[k].x), Y = 8 * y + (e & 0x8000 ? 7 - seen[k].y : seen[k].y);
                if (l) {   /* (the front layer's picture over it) */
                    float c[3];
                    hid = layer_of(s, 0) && map_pixel(s, layer_of(s, 0), X, Y, c);
                }
                if (hid)
                    continue;
                float c[3] = {(float)seen[k].r / 255, (float)seen[k].g / 255, (float)seen[k].b / 255}, w = (float)seen[k].n;
                int j = 0;
                for (; j < n; j++) {
                    float dx = at[j].x / at[j].n - (float)X, dy = at[j].y / at[j].n - (float)Y;
                    if (dx * dx + dy * dy < 22 * 22)
                        break;
                }
                if (j == n) {
                    if (n == S3D_PANELS)
                        continue;
                    memset(&at[n++], 0, sizeof at[0]);
                }
                at[j].x += w * (float)X, at[j].y += w * (float)Y, at[j].n += w;
                for (int i = 0; i < 3; i++)
                    at[j].c[i] += w * c[i];
                if (seen[k].n > at[j].most)
                    at[j].most = seen[k].n, at[j].l = l, at[j].px = X, at[j].py = Y;
            }
    }
    for (int j = 0; j < n && kept < max; j++) {
        s3d_panel *p = &out[kept];
        if (at[j].n < 4 || !s3d_find_point(map, (float)at[j].px + 0.5f, (float)at[j].py + 0.5f, p->at))
            continue;
        float top = fmaxf(at[j].c[0], fmaxf(at[j].c[1], at[j].c[2]));
        for (int i = 0; i < 3; i++)
            p->c[i] = at[j].c[i] / top;
        p->at[1] += 3, p->at[2] += 5;   /* (off the plate they are in) */
        p->amt = fminf(0.30f + at[j].n / 90.0f, 1.0f);
        p->layer = at[j].l, p->x = at[j].px, p->y = at[j].py;
        kept++;
    }
    return kept;
}

/* How bright the one at (x, y) is just now: the art lets some blink. */
float s3d_panel_on(const ct_scene *s, const s3d_panel *p)
{
    const ct_scene_layer *L = layer_of(s, p->layer);
    float on = 0, c[3];
    for (int k = 0; k < 9 && L; k++)
        if (map_pixel(s, L, p->x + k % 3 - 1, p->y + k / 3 - 1, c))
            on = fmaxf(on, panel_px(c));
    return on;
}
