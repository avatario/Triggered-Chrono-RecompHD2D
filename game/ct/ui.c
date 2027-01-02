/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What the tiles of the game's own interface are (runtime/module.h
 * ct_ui_tile), for a renderer that draws it as real elements: windows,
 * text, gauges, the hand. Only tile numbers and the text encoding are
 * here; the pictures stay in the ROM.
 *
 * - Dialogue, shops and battles draw their windows on BG1: corners, edges
 *   and fill are VRAM words $1F00-$1FFF, a second fill $4FC0-$4FFF. The
 *   menu program draws them on BG2: $3DC0-$3EFF, over a page of
 *   $3A00-$3A3F, and its choice of icons over them $3A40-$3ACF.
 * - The menu font is 8x8, BG1, 4 bits per pixel: tile number $A0-$F3 is
 *   the same encoding as the dialogue's text (text.c), at VRAM $0A00.
 * - The battle font is BG3's, 2 bits per pixel: $5D00 + 8 * (code - $A0);
 *   thin digits $5B98 on, a colon $5AF8, HP and MP from $5B20, the wait
 *   gauge $5AE8 (left end), $5B38-$5B78 (0-8 px full), $5AF0 (right end),
 *   the hand $5B00-$5B18.
 * - Everything else written on BG3 is lines of the text engine, with
 *   letters of any width: read back by comparing them with the 12x12 font
 *   ($FF2060, $FF3860, widths at $C260E6). */
#include <string.h>

#include "bus.h"
#include "module.h"
#include "sched.h"

int ct_game_ui(ct_ui_tile *t, int n);
int ct_game_ui_line(const uint8_t *px, int w, int stride, ct_text_glyph *g, int max);
uint32_t ct_text_unicode(uint8_t code);   /* text.c */

enum { FONT_LEFT = 0x3F2060, FONT_RIGHT = 0x3F3860, WIDTHS = 0x0260E6, LETTERS = 84 };

/* A window's tiles in their order: the top's corners and edge, the sides,
   the bottom's, then the fill. */
static void window(ct_ui_tile *t, unsigned k)
{
    static const uint8_t part[12] = {
        CT_UI_TOP | CT_UI_LEFT, CT_UI_TOP, CT_UI_TOP, CT_UI_TOP | CT_UI_RIGHT,
        CT_UI_LEFT, CT_UI_RIGHT, CT_UI_LEFT, CT_UI_RIGHT,
        CT_UI_BOTTOM | CT_UI_LEFT, CT_UI_BOTTOM, CT_UI_BOTTOM, CT_UI_BOTTOM | CT_UI_RIGHT};
    t->part = k < 12 ? part[k] : 0;
    t->kind = k < 12 ? CT_UI_FRAME : CT_UI_FILL;
}

static void page_tile(ct_ui_tile *q)
{
    unsigned c = q->chr;
    q->kind = CT_UI_ART;
    if (q->layer == 4) {   /* sprites: the hand, a list's arrows */
        if (c == 0x4200)
            q->kind = CT_UI_HAND;
        else if (c == 0x4220) {
            q->kind = CT_UI_ARROW;
            q->part = q->flags & 8 ? CT_UI_BOTTOM : CT_UI_TOP;
        }
    } else if (q->layer == 1 && c >= 0x3DC0 && c < 0x3F00) {
        window(q, (c - 0x3DC0) >> 4);
    } else if (q->layer == 1 && c >= 0x3A00 && c < 0x3A40) {
        q->kind = CT_UI_BACK;
    } else if (q->layer == 1 && c >= 0x3A40 && c < 0x3AD0) {   /* a window over the others */
        static const uint8_t part[9] = {
            CT_UI_TOP | CT_UI_LEFT, CT_UI_TOP, CT_UI_TOP | CT_UI_RIGHT, CT_UI_LEFT, CT_UI_RIGHT,
            CT_UI_BOTTOM | CT_UI_LEFT, CT_UI_BOTTOM, CT_UI_BOTTOM | CT_UI_RIGHT, 0};
        q->part = part[(c - 0x3A40) >> 4];
        q->kind = q->part ? CT_UI_FRAME : CT_UI_FILL;
    } else if (q->layer == 0 && c >= 0x0A00 && c < 0x0F40) {
        q->ch = ct_text_unicode((uint8_t)(c >> 4));
        q->kind = q->ch ? CT_UI_TEXT : CT_UI_ART;
    } else if (q->layer == 2) {
        q->kind = CT_UI_LINE;
    }
}

static void fight_tile(ct_ui_tile *q)
{
    unsigned c = q->chr;
    q->kind = CT_UI_ART;
    if (c >= 0x5D00 && c < 0x5D00 + 8 * LETTERS) {
        q->ch = ct_text_unicode((uint8_t)(0xA0 + ((c - 0x5D00) >> 3)));
        q->kind = q->ch ? CT_UI_TEXT : CT_UI_ART;
    } else if (c >= 0x5B98 && c < 0x5B98 + 80) {
        q->ch = '0' + ((c - 0x5B98) >> 3);
        q->kind = CT_UI_TEXT;
    } else if (c == 0x5AF8) {
        q->ch = ' ';   /* a colon between HP and MP, which have their own headings */
        q->kind = CT_UI_TEXT;
    } else if (c == 0x5B20 || c == 0x5B28 || c == 0x5B30) {
        q->ch = c == 0x5B20 ? 'H' : c == 0x5B28 ? 'M' : 'P';
        q->kind = CT_UI_SMALL;
    } else if (c == 0x5AE8 || c == 0x5AF0) {
        q->kind = CT_UI_GAUGE_END;
        q->part = c == 0x5AE8 ? CT_UI_LEFT : CT_UI_RIGHT;
    } else if (c >= 0x5B38 && c <= 0x5B78) {
        q->kind = CT_UI_GAUGE;
        q->part = (uint8_t)((c - 0x5B38) >> 3);
    } else if (c >= 0x5B00 && c < 0x5B20) {
        q->kind = CT_UI_HAND;
        q->part = (uint8_t)((c - 0x5B00) >> 3);
    } else if (c >= 0x5800 && c < 0x5A80 && (q->y < 48 || q->y >= 168)) {
        q->kind = CT_UI_LINE;   /* what a move does, in the window at the top, or at the foot with the menu up there */
    }
}

/* The settings page lists what each button does, one letter for a button,
   in a column: from "Confirm" down. */
static void button_names(ct_ui_tile *t, int n)
{
    static const char first[] = "Confirm";
    for (int k = 0; k < n; k++) {
        if (t[k].kind != CT_UI_TEXT || t[k].ch != 'C')
            continue;
        int same = 0, col = 0;
        for (int j = 0; j < n; j++) {
            int c = (t[j].x - t[k].x) / 8;
            if (t[j].kind != CT_UI_TEXT || t[j].y != t[k].y || c < 0)
                continue;
            if (c < 7)
                same += t[j].ch == (uint32_t)first[c];
            else
                col = t[j].x;
        }
        if (same < 7 || !col)
            continue;
        for (int j = 0; j < n; j++)
            if (t[j].kind == CT_UI_TEXT && t[j].x == col && t[j].y >= t[k].y && strchr("ABXYLRS", (int)t[j].ch)) {
                t[j].kind = CT_UI_BUTTON;
                t[j].ch = t[j].ch == 'S' ? 'E' : t[j].ch;   /* S: Select */
            }
        return;
    }
}

/* The credits are written with a font of their own on the third layer: the
   capitals and a full stop, the same again smaller. It is there when its A is. */
static uint32_t credits_letter(unsigned chr)
{
    static const uint16_t A[8] = {0x2810, 0x4438, 0xEA2C, 0x4284, 0x02FC, 0x4284, 0x4284, 0};
    const sched_vmem *m = chr >= 0x5000 && chr < 0x51E0 && !(chr & 7) ? sched_prov_mem() : NULL;
    if (!m || memcmp(m->vram + 0x5008, A, sizeof A))
        return 0;
    unsigned k = (chr - 0x5000) / 8;
    return k >= 1 && k <= 26 ? 'A' + k - 1 : k >= 32 && k <= 57 ? 'A' + k - 32 : k == 27 || k == 58 ? '.' : 0;
}

int ct_game_ui(ct_ui_tile *t, int n)
{
    static const uint8_t battle_nmi[4] = {0x5C, 0x7C, 0xE7, 0xD1};   /* JML $D1E77C: a fight runs */
    int menu = 0, box = 0, fight = !memcmp(bus_wram() + 0x0500, battle_nmi, sizeof battle_nmi);
    for (int k = 0; k < n; k++) {
        unsigned c = t[k].chr;
        menu += t[k].layer == 1 && c >= 0x3DC0 && c < 0x3F00;
        box += t[k].layer == 0 && c >= 0x1F00 && c < 0x2000;
    }
    /* Without a window the same tile numbers are parts of maps. */
    static const uint8_t menu_nmi[4] = {0x5C, 0x0E, 0x84, 0xC2};   /* JML $C2840E: the menu program runs */
    int page = !memcmp(bus_wram() + 0x0500, menu_nmi, sizeof menu_nmi);
    /* The world map writes the name of the place the party stands at with up to
       six sprites of 16 x 16. */
    static const uint8_t world_nmi[4] = {0x5C, 0x5E, 0x01, 0xC2};   /* JML $C2015E */
    int world = !memcmp(bus_wram() + 0x0500, world_nmi, sizeof world_nmi);
    int screen = page && menu >= 12 ? CT_UI_PAGE : box >= 12 ? CT_UI_BOXES : CT_UI_SCENE;
    for (int k = 0; k < n; k++) {
        ct_ui_tile *q = &t[k];
        unsigned c = q->chr;
        q->kind = CT_UI_NONE;
        q->part = 0;
        q->ch = 0;
        if (world && q->layer == 4 && c >= 0x1E00 && c < 0x1EC0)
            q->kind = CT_UI_LINE;
        else if (screen == CT_UI_SCENE && !world && q->layer == 2 && (q->ch = credits_letter(c)) != 0)
            q->kind = CT_UI_TEXT;
        else if (screen == CT_UI_PAGE)
            page_tile(q);
        else if (screen == CT_UI_BOXES && q->layer == 0 && c >= 0x1F00 && c < 0x2000)
            window(q, (c - 0x1F00) >> 4);
        else if (screen == CT_UI_BOXES && q->layer == 0 && c >= 0x4FC0 && c < 0x5000)
            q->kind = CT_UI_FILL;
        else if (screen == CT_UI_BOXES && q->layer == 2 && fight)
            fight_tile(q);
        else if (screen == CT_UI_BOXES && q->layer == 2 && c >= 0x5800 && c < 0x6000)
            q->kind = CT_UI_LINE;
    }
    if (screen == CT_UI_PAGE)
        button_names(t, n);
    for (int k = 0; k < n && screen == CT_UI_SCENE; k++)
        if (t[k].kind == CT_UI_TEXT)
            return CT_UI_BOXES;
    return screen;
}

/* The font's letters, one bit per pixel (the letter without its edge). */
static uint16_t font[LETTERS][12];
static uint8_t font_x0[LETTERS], font_x1[LETTERS];   /* first column, last + 1 */
static int have_font;

static void load_font(void)
{
    const uint8_t *rom = bus_rom();
    for (unsigned k = 0; k < LETTERS; k++) {
        unsigned code = 0xA0 + k, all = 0;
        for (unsigned y = 0; y < 12; y++) {
            const uint8_t *l = rom + FONT_LEFT + 24 * code + 2 * y;
            const uint8_t *r = rom + FONT_RIGHT + 24 * (code / 2) + 2 * y;
            unsigned left = l[0] & l[1], right = r[0] & r[1];
            right = code & 1 ? right & 15 : right >> 4;
            font[k][y] = (uint16_t)(left << 4 | right);   /* bit 11: column 0 */
            all |= font[k][y];
        }
        font_x0[k] = font_x1[k] = 0;
        for (int x = 0; x < 12; x++)
            if (all >> (11 - x) & 1) {
                if (!font_x1[k])
                    font_x0[k] = (uint8_t)x;
                font_x1[k] = (uint8_t)(x + 1);
            }
    }
    have_font = 1;
}

/* Read one line: 12 rows of w pixels (1: the letters' color). Returns the
   number of letters, or -1 when some of it isn't this font's. */
int ct_game_ui_line(const uint8_t *px, int w, int stride, ct_text_glyph *g, int max)
{
    if (!have_font)
        load_font();
    int n = 0;
    for (int x = 0; x < w;) {
        int any = 0;
        for (int y = 0; y < 12 && !any; y++)
            any = px[y * stride + x];
        if (!any) {
            x++;
            continue;
        }
        int best = -1, best_px = 0;
        for (int k = 0; k < LETTERS; k++) {
            int cw = font_x1[k] - font_x0[k], count = 0, ok = cw > 0;
            for (int y = 0; y < 12 && ok; y++)
                for (int c = 0; c < cw && ok; c++) {
                    int want = font[k][y] >> (11 - font_x0[k] - c) & 1;
                    int have = x + c < w && px[y * stride + x + c];
                    ok = want == have;
                    count += want;
                }
            if (ok && count > best_px) {
                best = k;
                best_px = count;
            }
        }
        if (best < 0 || n >= max)
            return -1;
        g[n].ch = ct_text_unicode((uint8_t)(0xA0 + best));
        g[n].x = (int16_t)(x - font_x0[best]);
        g[n].w = bus_rom()[WIDTHS + best];
        n++;
        x += font_x1[best] - font_x0[best];
    }
    return n;
}
