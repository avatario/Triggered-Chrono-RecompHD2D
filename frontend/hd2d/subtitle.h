/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The line below the game's name when it is played in 3D (part of hd2d.c):
 * cut like the name's own letters, from worn gold into its red. The name is
 * known by a few of its pixels; how far it has faded, so has this. */
static const struct { const char *row[11]; } sub_art[] = {
    /* 2 */ {{"..####..", ".######.", "###..###", "##...###", ".....###", "....###.", "...###..", "..###...", ".###...#", "########", "########"}},
    /* D */ {{"#######..", ".#######.", ".###.####", ".###..###", ".###..###", ".###..###", ".###..###", ".###..###", ".###.####", ".#######.", "#######.."}},
    /* - */ {{"....", "....", "....", "....", "....", "####", "####", "....", "....", "....", "...."}},
    /* H */ {{"#####.#####", ".###...###.", ".###...###.", ".###...###.", ".#########.", ".#########.", ".###...###.", ".###...###.", ".###...###.", ".###...###.", "#####.#####"}},
    /* R */ {{"########..", ".###.####.", ".###..###.", ".###..###.", ".###.####.", ".#######..", ".######...", ".###.###..", ".###.####.", ".###..####", "#####..###"}},
    /* e */ {{"........", "........", "........", "#######.", ".##...#.", ".##.#...", ".####...", ".##.#...", ".##.....", ".##...##", "########"}},
    /* m */ {{"..........", "..........", "..........", "###....###", ".###..###.", ".########.", ".########.", ".##.##.##.", ".##.##.##.", ".##....##.", "####..####"}},
    /* a */ {{".........", ".........", ".........", "...###...", "...###...", "..##.##..", "..##.##..", "..#####..", ".##...##.", ".##...##.", "####.####"}},
    /* k */ {{".........", ".........", ".........", "####.###.", ".##..##..", ".##.##...", ".####....", ".#####...", ".##.###..", ".##..###.", "####.####"}},
};
enum { SUB_W = 128, SUB_H = 13, SUB_X = 74, SUB_Y = 111 };

static const uint8_t *subtitle(const uint8_t *bgrx, const uint8_t **layers)
{
    static uint8_t px[4 * SCHED_WIDTH * SCHED_HEIGHT], ly[SCHED_WIDTH * SCHED_HEIGHT], on[SUB_H][SUB_W];
    static const int16_t name[][5] = {{156, 60, 132, 0, 66}, {135, 60, 132, 0, 66}, {68, 79, 148, 0, 74}, {175, 100, 74, 8, 33}, {201, 86, 57, 16, 24}};   /* x, y, and its color there at full light */
    static int wide;
    static float come;
    int n = (int)(sizeof name / sizeof *name);
    float lit = 0, full = 0;
    for (int k = 0; k < n; k++) {
        const uint8_t *p = bgrx + 4 * (name[k][1] * SCHED_WIDTH + name[k][0]);
        lit += p[0] + p[1] + p[2], full += name[k][2] + name[k][3] + name[k][4];
    }
    lit /= full;
    int is = lit > 0.04f && lit < 1.08f;
    for (int k = 0; k < n && is; k++) {
        const uint8_t *p = bgrx + 4 * (name[k][1] * SCHED_WIDTH + name[k][0]);
        for (int c = 0; c < 3; c++)
            is &= fabsf((float)p[2 - c] - lit * (float)name[k][2 + c]) < 13;
    }
    static const uint8_t dark[][2] = {{10, 10}, {128, 16}, {20, 150}, {100, 150}, {150, 200}, {180, 60}, {100, 117}, {160, 117}, {60, 130}};
    for (size_t k = 0; k < sizeof dark / sizeof *dark && is; k++) {
        const uint8_t *p = bgrx + 4 * (dark[k][1] * SCHED_WIDTH + dark[k][0]);
        is = p[0] + p[1] + p[2] < 24;
    }
    if (!is) {
        come = 0;
        return bgrx;
    }
    come = fminf(come + 1.0f / 70, 1);
    if (!wide) {   /* "2D-HD Remake" */
        static const int8_t text[] = {0, 1, 2, 3, 1, -1, 4, 5, 6, 7, 8, 5};
        for (size_t k = 0; k < sizeof text; k++) {
            if (text[k] < 0) {
                wide += 6;
                continue;
            }
            const char *const *r = sub_art[text[k]].row;
            int w = (int)strlen(r[0]);
            for (int y = 0; y < 11; y++)
                for (int x = 0; x < w; x++)
                    on[y + 1][wide + x + 1] = r[y][x] == '#';
            wide += w + 1;
        }
    }
    memcpy(px, bgrx, sizeof px);
    if (*layers)
        memcpy(ly, *layers, sizeof ly);
    for (int y = 0; y < SUB_H; y++)
        for (int x = 0; x < wide + 2 && x < SUB_W; x++) {
            int o = on[y][x], by = 0;
            for (int k = 0; k < 4 && !o; k++) {
                int u = x + (k == 0) - (k == 1), v = y + (k == 2) - (k == 3);
                by += u >= 0 && v >= 0 && u < SUB_W && v < SUB_H && on[v][u];
            }
            if (!o && !by)
                continue;
            /* Worn gold at its left, the red at its right, as they meet in the name. */
            static const float gold[4][3] = {{148, 115, 66}, {115, 82, 41}, {90, 66, 24}, {165, 132, 74}}, red[3] = {140, 0, 66};
            uint32_t h = (uint32_t)((x / 2) * 7919 + (y / 2 + x / 5) * 104729) * 2654435761u;
            float u = (float)x / (float)wide, go = fminf(fmaxf((u - 0.16f) / 0.50f + 0.18f * ((float)(h >> 20 & 15) / 15 - 0.5f), 0), 1);
            float in_ = fminf(fmaxf(come * 1.5f - 0.5f * u, 0), 1) * lit * (o ? 1 : 0.11f * (float)by + 0.10f);
            int at = (SUB_Y + y) * SCHED_WIDTH + SUB_X + x;
            for (int c = 0; c < 3; c++) {
                float v = gold[h >> 28 & 3][c] * (1 - go) + red[c] * go;
                px[4 * at + 2 - c] = (uint8_t)fmaxf(px[4 * at + 2 - c], v * in_);
            }
            ly[at] = ly[name[0][1] * SCHED_WIDTH + name[0][0]];
        }
    if (*layers)
        *layers = ly;
    return px;
}
