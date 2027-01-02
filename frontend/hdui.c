/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * port: the game's interface as real elements (hdui.h). */
#include "hdui.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "stb_truetype.h"   /* the implementation is in hdtext_ttf.c */

#define W SCHED_WIDTH
#define H SCHED_HEIGHT
#define M 8                       /* room for tiles hanging over the left and top edges */
enum { MAXT = 8192, MAXPANEL = 32, OBJ_LAYER = 4 };

static struct {
    stbtt_fontinfo info;
    int ok;
    float cap;                    /* cap height, font units */
} F;
static int opacity = 78;
static hdui_button_fn button_fn;

int hdui_set_font(const uint8_t *data, size_t n)
{
    F.ok = 0;
    int off = data && n > 64 ? stbtt_GetFontOffsetForIndex(data, 0) : -1;
    if (off < 0 || !stbtt_InitFont(&F.info, data, off))
        return -1;
    int x0, y0, x1, y1;
    if (!stbtt_GetCodepointBox(&F.info, 'H', &x0, &y0, &x1, &y1) || y1 <= 0)
        return -1;
    F.cap = (float)y1;
    F.ok = 1;
    return 0;
}
void hdui_set_opacity(int percent) { opacity = percent < 0 ? 0 : percent > 100 ? 100 : percent; }
void hdui_set_buttons(hdui_button_fn fn) { button_fn = fn; }

/* ---- drawing: 8-bit premultiplied, over ---- */

typedef struct { float r, g, b, a; } color;
static uint8_t *ov, *base;        /* the overlay; its panels alone */
static size_t ov_cap;
static int ow, oh, S;
static int oy0;                   /* the console row of the overlay's top */

static inline void put(uint8_t *buf, int x, int y, color c, float cov)
{
    if (x < 0 || y < 0 || x >= ow || y >= oh)
        return;
    int a = (int)(c.a * cov * 256.0f + 0.5f);
    if (a <= 0)
        return;
    uint8_t *d = buf + ((size_t)y * (size_t)ow + (size_t)x) * 4;
    int k = 256 - a;
    d[0] = (uint8_t)(((int)(c.r * 255.0f) * a + d[0] * k) >> 8);
    d[1] = (uint8_t)(((int)(c.g * 255.0f) * a + d[1] * k) >> 8);
    d[2] = (uint8_t)(((int)(c.b * 255.0f) * a + d[2] * k) >> 8);
    d[3] = (uint8_t)((255 * a + d[3] * k) >> 8);
}

static float sat(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
static color mixc(color a, color b, float t)
{
    return (color){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t,
                   a.a + (b.a - a.a) * t};
}

/* Distance to a rounded rectangle's edge, px (inside < 0). */
static float round_dist(float x, float y, float x0, float y0, float x1, float y1, float r)
{
    float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    float qx = fabsf(x - cx) - (x1 - x0) * 0.5f + r, qy = fabsf(y - cy) - (y1 - y0) * 0.5f + r;
    float ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0;
    return sqrtf(ax * ax + ay * ay) + (qx > qy ? (qx < 0 ? qx : 0) : (qy < 0 ? qy : 0)) - r;
}

/* A rounded rectangle, top color to bottom color (console px). */
static void round_rect(uint8_t *buf, float x0, float y0, float x1, float y1, float r, color a, color b)
{
    x0 *= S, x1 *= S, y0 = (y0 - oy0) * S, y1 = (y1 - oy0) * S, r *= S;
    float half = fminf(x1 - x0, y1 - y0) * 0.5f;
    r = r > half ? half : r;
    for (int y = (int)floorf(y0); y < (int)ceilf(y1); y++) {
        color c = mixc(a, b, sat(((float)y - y0) / (y1 - y0)));
        for (int x = (int)floorf(x0); x < (int)ceilf(x1); x++) {
            float cov = 1.0f;
            if (x < x0 + r + 1 || x > x1 - r - 2 || y < y0 + r + 1 || y > y1 - r - 2)
                cov = sat(0.5f - round_dist((float)x + 0.5f, (float)y + 0.5f, x0, y0, x1, y1, r));
            put(buf, x, y, c, cov);
        }
    }
}

typedef struct { int x0, y0, x1, y1, broken, over; } panel;

/* A window: soft shade around it, glass, a thin light edge, gold along the top. */
static void draw_panel(const panel *p, color tint)
{
    float x0 = ((float)p->x0 + 1.0f) * (float)S, x1 = ((float)p->x1 - 1.0f) * (float)S;
    float y0 = ((float)(p->y0 - oy0) + 1.0f) * (float)S, y1 = ((float)(p->y1 - oy0) - 1.0f) * (float)S;
    float r = 5.0f * (float)S, e = 0.55f * (float)S, sh = 3.0f * (float)S;
    float op = p->over ? fmaxf((float)opacity / 100.0f, 0.93f) : (float)opacity / 100.0f;
    color top = {0.085f + 0.16f * tint.r, 0.110f + 0.16f * tint.g, 0.165f + 0.16f * tint.b, op};
    color bot = {0.030f + 0.07f * tint.r, 0.042f + 0.07f * tint.g, 0.075f + 0.07f * tint.b,
                 op + (1.0f - op) * 0.35f};
    color line0 = {0.93f, 0.80f, 0.52f, 0.85f}, line1 = {0.55f, 0.63f, 0.76f, 0.45f};
    r = fminf(r, fminf(x1 - x0, y1 - y0) * 0.5f);
    int yy0 = (int)(y0 - sh), yy1 = (int)(y1 + sh), xx0 = (int)(x0 - sh), xx1 = (int)(x1 + sh);
    for (int y = yy0 < 0 ? 0 : yy0; y < yy1 && y < oh; y++) {
        float t = sat(((float)y - y0) / (y1 - y0));
        color fill = mixc(top, bot, sqrtf(t)), line = mixc(line0, line1, sat(t * 2.2f));
        int inner = y > y0 + r && y < y1 - r;
        for (int x = xx0 < 0 ? 0 : xx0; x < xx1 && x < ow; x++) {
            if (inner && x > x0 + e + 2 && x < x1 - e - 2) {   /* the middle: one color a row */
                put(base, x, y, fill, 1.0f);
                continue;
            }
            if (y > y0 + e + 2 && y < y1 - e - 2 && x > x0 + r && x < x1 - r) {
                put(base, x, y, fill, 1.0f);
                continue;
            }
            float d = round_dist((float)x + 0.5f, (float)y + 0.5f, x0, y0, x1, y1, r);
            if (d > 0.5f) {
                float k = 1.0f - d / sh;
                if (k > 0.0f)
                    put(base, x, y, (color){0, 0, 0, 0.30f}, k * k);
                continue;
            }
            float in = sat(0.5f - d), edge = in * sat(0.5f + (d + e));
            put(base, x, y, fill, in);
            put(base, x, y, line, edge);
        }
    }
}

/* ---- letters ---- */

typedef struct { uint32_t ch; int size; int w, h, ox, oy; uint8_t *px; } glyph;
static glyph cache[1024];
static int cache_scale;

static void cache_clear(void)
{
    for (size_t k = 0; k < sizeof cache / sizeof *cache; k++)
        free(cache[k].px);
    memset(cache, 0, sizeof cache);
}

/* Signs of the game's font that few fonts have, drawn here where this one
   lacks them: a note, a heart, the sign of infinity. */
static int own_sign(uint32_t ch)
{
    return (ch == 0x266A || ch == 0x2661 || ch == 0x221E) && !stbtt_FindGlyphIndex(&F.info, (int)ch);
}

static float off_line(float x, float y, float ax, float ay, float bx, float by)
{
    float dx = bx - ax, dy = by - ay, k = sat(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy));
    return hypotf(x - ax - k * dx, y - ay - k * dy);
}

/* How far (x, y) is from being in the sign, in capitals; y up from the line. */
static float sign_off(uint32_t ch, float x, float y)
{
    if (ch == 0x266A) {
        float u = 0.94f * (x - 0.27f) + 0.34f * (y - 0.13f), v = (-0.34f * (x - 0.27f) + 0.94f * (y - 0.13f)) * 1.45f;
        float d = (hypotf(u, v) - 0.245f) * 0.8f;
        d = fminf(d, off_line(x, y, 0.485f, 0.16f, 0.485f, 1.02f) - 0.045f);
        d = fminf(d, off_line(x, y, 0.49f, 1.00f, 0.62f, 0.80f) - 0.062f);
        d = fminf(d, off_line(x, y, 0.62f, 0.80f, 0.76f, 0.63f) - 0.052f);
        return fminf(d, off_line(x, y, 0.76f, 0.63f, 0.74f, 0.44f) - 0.036f);
    }
    if (ch == 0x2661) {
        float u = (fabsf(x - 0.5f)), a = hypotf(u - 0.215f, y - 0.66f) - 0.235f;
        float in = fmaxf(0.745f * u - 0.667f * (y - 0.02f) + 0.0f, y - 0.66f);   /* under the two rounds: down to a point */
        return fminf(a, in);
    }
    return fabsf(hypotf(fabsf(x - 0.55f) - 0.245f, y - 0.45f) - 0.20f) - 0.055f;
}

static void draw_sign(glyph *g, uint32_t ch, float cap)
{
    g->w = (int)ceilf(cap * 1.15f) + 1;
    g->h = (int)ceilf(cap * 1.15f) + 2;
    g->ox = (int)(0.14f * cap);
    g->oy = 1 - g->h;
    g->px = calloc((size_t)g->w * (size_t)g->h, 1);
    if (!g->px)
        g->w = g->h = 0;
    for (int y = 0; y < g->h; y++)
        for (int x = 0; x < g->w; x++)
            g->px[y * g->w + x] = (uint8_t)(255.0f * sat(0.5f - cap * sign_off(ch, ((float)x + 0.5f) / cap, ((float)(g->h - 1 - y) - 0.5f) / cap)));
}

/* Glyph ch with capitals `size` / 16 texels high, a little bolder than the font. */
static const glyph *glyph_of(uint32_t ch, int size)
{
    unsigned h = (ch * 2654435761u ^ (unsigned)size * 40503u) >> 7;
    glyph *g = NULL;
    for (unsigned k = 0; k < 1024; k++) {
        g = &cache[(h + k) & 1023];
        if (!g->size || (g->ch == ch && g->size == size))
            break;
        g = NULL;
    }
    if (!g) {
        cache_clear();
        g = &cache[h & 1023];
    }
    if (g->size)
        return g;
    g->ch = ch;
    g->size = size;
    float cap = (float)size / 16.0f, sc = cap / F.cap;
    if (own_sign(ch)) {
        draw_sign(g, ch, cap);
        return g;
    }
    int x0, y0, x1, y1, bold = (int)lrintf(cap * 0.035f);
    stbtt_GetCodepointBitmapBox(&F.info, (int)ch, sc, sc, &x0, &y0, &x1, &y1);
    int w = x1 - x0, hh = y1 - y0;
    if (w <= 0 || hh <= 0)
        return g;
    g->w = w + bold;
    g->h = hh;
    g->ox = x0;
    g->oy = y0;
    g->px = calloc((size_t)g->w * (size_t)hh, 1);
    if (!g->px) {
        g->w = g->h = 0;
        return g;
    }
    stbtt_MakeCodepointBitmap(&F.info, g->px, w, hh, g->w, sc, sc, (int)ch);
    for (int y = 0; y < hh && bold; y++)
        for (int x = g->w - 1; x > 0; x--)
            for (int b = 1; b <= bold && b <= x; b++) {
                uint8_t *p = g->px + y * g->w + x;
                p[0] = p[-b] > p[0] ? p[-b] : p[0];
            }
    return g;
}

static float advance(uint32_t ch, uint32_t next, float cap)
{
    if (own_sign(ch))
        return 1.2f * cap;
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&F.info, (int)ch, &adv, &lsb);
    int k = next ? stbtt_GetCodepointKernAdvance(&F.info, (int)ch, (int)next) : 0;
    return (float)(adv + k) * cap / F.cap + cap * 0.045f;
}

static int bare;   /* text on the picture itself: a dark edge all round */
static void draw_glyph(const glyph *g, float px, int by, color c, float shade)
{
    int x0 = (int)lrintf(px) + g->ox, y0 = by + g->oy;
    int d = S / 3 > 1 ? S / 3 : 1;
    for (int pass = 0; pass < 2; pass++)
        for (int y = 0; y < g->h; y++)
            for (int x = 0; x < g->w; x++) {
                int v = g->px[y * g->w + x];
                if (!v)
                    continue;
                if (!pass) {
                    for (int k = 0; bare && k < 8; k++) {
                        static const int8_t at[8][2] = {{2, 0}, {-2, 0}, {0, 2}, {0, -2}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
                        put(ov, x0 + x + at[k][0] * d / 2, y0 + y + at[k][1] * d / 2, (color){0, 0, 0, 0.30f * shade}, (float)v / 255.0f);
                    }
                    put(ov, x0 + x + d, y0 + y + d, (color){0, 0, 0, 0.75f * shade}, (float)v / 255.0f);
                    put(ov, x0 + x, y0 + y + d, (color){0, 0, 0, 0.35f * shade}, (float)v / 255.0f);
                } else {
                    put(ov, x0 + x, y0 + y, c, (float)v / 255.0f);
                }
            }
}

/* n letters from console x to at most x1, on console baseline by, capitals
   cap console px high; right: ending at x1. */
static void draw_text(const uint32_t *s, int n, float x, float x1, float by, float cap, color c, int align)
{
    float cp = cap * (float)S, w = 0;
    for (int k = 0; k < n; k++)
        w += advance(s[k], k + 1 < n ? s[k + 1] : 0, cp);
    float room = (x1 - x) * (float)S, f = w > room && room > 0 ? room / w : 1.0f;
    if (f < 0.80f) {   /* too tight to only close it up: smaller */
        cp *= f / 0.80f;
        f = 0.80f;
        w = 0;
        for (int k = 0; k < n; k++)
            w += advance(s[k], k + 1 < n ? s[k + 1] : 0, cp);
    }
    float pen = x * (float)S;
    if (align)
        pen += (room - w * f) * (align == 2 ? 0.5f : 1.0f);
    int size = (int)lrintf(cp * 16.0f), b = (int)lrintf((by - (float)oy0) * (float)S);
    for (int k = 0; k < n; k++) {
        if (s[k] != ' ')
            draw_glyph(glyph_of(s[k], size), pen, b, c, c.a);
        pen += advance(s[k], k + 1 < n ? s[k + 1] : 0, cp) * f;
    }
}

static int has(uint32_t ch) { return ch == ' ' || (ch && (own_sign(ch) || stbtt_FindGlyphIndex(&F.info, (int)ch))); }

/* The picture of console button b around (cx, cy), `size` console px; returns its half width. */
static float draw_button(int b, float cx, float cy, float size)
{
    int n = 0;
    const char *label = NULL;
    const uint8_t *px = button_fn ? button_fn(b, &n, &label) : NULL;
    if (px && n > 0) {
        int d = (int)lrintf(size * (float)S), x0 = (int)lrintf(cx * (float)S) - d / 2;
        int y0 = (int)lrintf((cy - (float)oy0) * (float)S) - d / 2;
        for (int y = 0; y < d; y++)
            for (int x = 0; x < d; x++) {
                float u = ((float)x + 0.5f) * (float)n / (float)d - 0.5f, v = ((float)y + 0.5f) * (float)n / (float)d - 0.5f;
                int a = (int)floorf(u), e = (int)floorf(v);
                float fu = u - (float)a, fv = v - (float)e, s = 0;
                for (int j = 0; j < 2; j++)
                    for (int i = 0; i < 2; i++)
                        if (a + i >= 0 && a + i < n && e + j >= 0 && e + j < n)
                            s += (float)px[(e + j) * n + a + i] * (i ? fu : 1 - fu) * (j ? fv : 1 - fv);
                put(ov, x0 + x, y0 + y, (color){0.97f, 0.97f, 1.0f, 1}, s / 255.0f);
            }
        return size * 0.5f;
    }
    uint32_t s[16];
    int k = 0;
    char one[2] = {(char)b, 0};
    for (label = label && *label ? label : one; label[k] && k < 16; k++)
        s[k] = (uint32_t)(unsigned char)label[k];
    float w = 0, cp = 6.0f;
    for (int i = 0; i < k; i++)
        w += advance(s[i], 0, cp);
    round_rect(ov, cx - w / 2 - 3, cy - 5.5f, cx + w / 2 + 3, cy + 5.5f, 2.5f, (color){0.95f, 0.95f, 1, 0.95f},
               (color){0.80f, 0.82f, 0.9f, 0.95f});
    draw_text(s, k, cx - w / 2, cx + w / 2 + 2, cy + 3, cp, (color){0.08f, 0.1f, 0.16f, 1}, 0);
    return w / 2 + 3;
}

/* ---- the frame ---- */

static ct_ui_tile tl[MAXT];
static int nt;
static uint16_t at[OBJ_LAYER][H + 2 * M][W + 2 * M];   /* layer, y + M, x + M -> 1 + tile */
static uint16_t of_px[W * H];                          /* the tile each pixel shows, + 1 */
static uint8_t out_px[W * H * 4], out_layers[W * H];
static panel panels[MAXPANEL];
static int n_panels;
static uint64_t last_hash, last_base;
static unsigned gen;

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    for (size_t k = 0; k < n; k++)
        h = (h ^ b[k]) * 0x100000001B3ull;
    return h;
}

static ct_ui_tile *tile_at(int l, int x, int y)
{
    if (x < -M || y < -M || x >= W + M || y >= H + M || !at[l][y + M][x + M])
        return NULL;
    return &tl[at[l][y + M][x + M] - 1];
}

/* Pixels that are no interface (4 and up): a spell's, in the interface's layer; 2: nothing to be seen. */
static const uint8_t *not_ui;
void hdui_set_mask(const uint8_t *mask) { not_ui = mask; }
/* The names of places on the world map, which are sprites: only where the
   picture under them is drawn anew (the 3D view). */
static int names_on;
void hdui_set_names(int on) { names_on = on; }

static void gather(const sched_prov_px *prov)
{
    memset(at, 0, sizeof at);
    nt = 0;
    int16_t obj[128];
    memset(obj, -1, sizeof obj);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const sched_prov_px *p = &prov[y * W + x];
            of_px[y * W + x] = 0;
            if (!(p->flags & SCHED_PROV_BPP) || (not_ui && (not_ui[y * W + x] >= 4 || not_ui[y * W + x] == 2)))
                continue;
            int o = p->flags & SCHED_PROV_OBJ, last = o ? p->size - 1 : 7;
            int tx = x - (p->flags & SCHED_PROV_HFLIP ? last - p->u : p->u);
            int ty = y - (p->flags & SCHED_PROV_VFLIP ? last - p->v : p->v);
            int k = -1;
            if (o)
                k = obj[p->index & 127];
            else if (p->index < OBJ_LAYER && tx >= -M && ty >= -M && tx < W + M && ty < H + M)
                k = at[p->index][ty + M][tx + M] - 1;
            else
                continue;
            if (k < 0) {
                if (nt >= MAXT)
                    continue;
                k = nt++;
                tl[k] = (ct_ui_tile){.x = (int16_t)tx, .y = (int16_t)ty, .pal = p->pal,
                                     .chr = (uint16_t)(p->chr + (o ? p->name * 16 : 0)),
                                     .layer = o ? OBJ_LAYER : p->index,
                                     .bpp = p->flags & SCHED_PROV_BPP, .flags = p->flags};
                if (o)
                    obj[p->index & 127] = (int16_t)k;
                else
                    at[p->index][ty + M][tx + M] = (uint16_t)(k + 1);
            }
            of_px[y * W + x] = (uint16_t)(k + 1);
        }
}

static int is_window(const ct_ui_tile *t) { return t && (t->kind == CT_UI_FRAME || t->kind == CT_UI_FILL); }

/* The windows, from their top left corners. */
static void find_panels(void)
{
    n_panels = 0;
    static uint8_t in[MAXT];
    memset(in, 0, sizeof in);
    for (int k = 0; k < nt && n_panels < MAXPANEL; k++) {
        const ct_ui_tile *c = &tl[k];
        if (c->kind != CT_UI_FRAME || c->part != (CT_UI_TOP | CT_UI_LEFT))
            continue;
        panel p = {c->x, c->y, c->x + 8, c->y + 8, 0, 0};
        int end = 0;
        for (int x = c->x + 8; x < W && !end; x += 8) {
            const ct_ui_tile *t = tile_at(c->layer, x, c->y);
            if (t && t->kind == CT_UI_FRAME && t->part == (CT_UI_TOP | CT_UI_LEFT))
                break;
            if (t && t->kind == CT_UI_FRAME && (t->part & CT_UI_TOP)) {
                p.x1 = x + 8;
                end = t->part & CT_UI_RIGHT;
            } else {
                p.broken++;
            }
        }
        if (!end && p.x1 >= W - 8)
            p.x1 = W + 8;   /* goes on past the edge */
        end = 0;
        for (int y = c->y + 8; y < H && !end; y += 8) {
            const ct_ui_tile *t = tile_at(c->layer, c->x, y);
            if (t && t->kind == CT_UI_FRAME && t->part == (CT_UI_TOP | CT_UI_LEFT))
                break;
            if (t && t->kind == CT_UI_FRAME && (t->part & CT_UI_LEFT)) {
                p.y1 = y + 8;
                end = t->part & CT_UI_BOTTOM;
            } else {
                p.broken++;
            }
        }
        if (!end && p.y1 >= H - 8)
            p.y1 = H + 8;
        if (p.x1 - p.x0 < 16 || p.y1 - p.y0 < 16)
            continue;
        panels[n_panels++] = p;
        for (int j = 0; j < nt; j++)
            in[j] |= is_window(&tl[j]) && tl[j].x >= p.x0 && tl[j].x < p.x1 && tl[j].y >= p.y0 && tl[j].y < p.y1;
    }
    /* What is left (a window opening, or half off the screen): its bounds, row by row joined. */
    for (int k = 0; k < nt && n_panels < MAXPANEL; k++) {
        if (in[k] || !is_window(&tl[k]))
            continue;
        panel p = {tl[k].x, tl[k].y, tl[k].x + 8, tl[k].y + 8, 100, 0};
        for (int grown = 1; grown;) {
            grown = 0;
            for (int j = 0; j < nt; j++) {
                const ct_ui_tile *t = &tl[j];
                if (in[j] || !is_window(t) || t->x > p.x1 || t->x + 8 < p.x0 || t->y > p.y1 || t->y + 8 < p.y0)
                    continue;
                in[j] = 1;
                p.x0 = t->x < p.x0 ? t->x : p.x0;
                p.y0 = t->y < p.y0 ? t->y : p.y0;
                p.x1 = t->x + 8 > p.x1 ? t->x + 8 : p.x1;
                p.y1 = t->y + 8 > p.y1 ? t->y + 8 : p.y1;
                grown = 1;
            }
        }
        if (p.x1 - p.x0 >= 16 && p.y1 - p.y0 >= 8)
            panels[n_panels++] = p;
    }
    /* Whole ones over those they cover. */
    for (int a = 1; a < n_panels; a++)
        for (int b = a; b > 0 && panels[b].broken > panels[b - 1].broken; b--) {
            panel t = panels[b];
            panels[b] = panels[b - 1];
            panels[b - 1] = t;
        }
    for (int a = 1; a < n_panels; a++)
        for (int b = 0; b < a; b++)
            panels[a].over |= panels[a].x0 < panels[b].x1 && panels[b].x0 < panels[a].x1 &&
                              panels[a].y0 < panels[b].y1 && panels[b].y0 < panels[a].y1;
}

static color cg(const sched_vmem *m, int index)
{
    unsigned v = m->cgram[index & 0xFF];
    return (color){(float)(v & 31) / 31.0f, (float)(v >> 5 & 31) / 31.0f, (float)(v >> 10 & 31) / 31.0f, 1.0f};
}

/* The brightest color a tile uses: its letters'. */
static color ink(const sched_vmem *m, const ct_ui_tile *t)
{
    color best = {0.8f, 0.8f, 0.8f, 1};
    float bl = -1;
    unsigned seen = 0;
    for (int y = 0; y < 8; y++) {
        unsigned w0 = m->vram[(t->chr + y) & 0x7FFF], w1 = t->bpp > 1 ? m->vram[(t->chr + 8 + y) & 0x7FFF] : 0;
        for (int x = 0; x < 8; x++)
            seen |= 1u << ((w0 >> x & 1) | (w0 >> (x + 8) & 1) << 1 | (w1 >> x & 1) << 2 | (w1 >> (x + 8) & 1) << 3);
    }
    for (int k = 1; k < 16; k++)
        if (seen >> k & 1) {
            color c = cg(m, t->pal + k);
            float l = c.r * 0.3f + c.g * 0.6f + c.b * 0.1f;
            if (l > bl) {
                bl = l;
                best = c;
            }
        }
    float top = fmaxf(best.r, fmaxf(best.g, best.b));
    if (top > 0.80f)   /* white: full; grey stays grey (what can't be chosen) */
        best = (color){sat(best.r / top * 0.97f), sat(best.g / top * 0.97f), sat(best.b / top * 0.97f), 1};
    else
        best = (color){sat(best.r * 1.25f + 0.08f), sat(best.g * 1.25f + 0.08f), sat(best.b * 1.25f + 0.10f), 1};
    return best;
}

static int is_digit(uint32_t c) { return c >= '0' && c <= '9'; }

/* A number that ends at x1: its digits all as wide as each other, so that the
   rows of a column stand exactly under one another. */
static void draw_number(const uint32_t *s, int n, float x, float x1, float by, float cap, color c)
{
    for (int k = 0; k < n; k++)
        if (!is_digit(s[k])) {
            draw_text(s, n, x, x1, by, cap, c, 1);
            return;
        }
    float wide = 0;
    for (uint32_t d = '0'; d <= '9'; d++) {
        float w = advance(d, 0, cap * (float)S) / (float)S;
        wide = w > wide ? w : wide;
    }
    wide = wide > 8 ? 8 : wide;
    for (int k = 0; k < n; k++)
        draw_text(&s[k], 1, x1 - wide * (float)(n - k), x1 - wide * (float)(n - k - 1), by, cap, c, 2);
}

static int panel_of(const ct_ui_tile *t)
{
    for (int k = n_panels - 1; k >= 0; k--)
        if (t->x + 4 >= panels[k].x0 && t->x + 4 < panels[k].x1 && t->y + 4 >= panels[k].y0 && t->y + 4 < panels[k].y1)
            return k;
    return -1;
}

/* A run of one fixed-width row: words keep together, numbers keep their place. */
static void draw_run(const ct_ui_tile *const *t, int n, color c)
{
    /* Rows only 8 px apart: letters that leave some room. */
    float cap = 7.0f;
    for (int k = 0; k < n; k++)
        for (int d = -10; d <= 10; d++)
            if (abs(d) >= 5) {
                const ct_ui_tile *q = tile_at(t[k]->layer, t[k]->x, t[k]->y + d);
                cap = q && q->kind == CT_UI_TEXT && abs(d) < 10 ? 6.0f : cap;
            }
    int singles = 0, words = 0;
    for (int a = 0; a < n;) {
        int b = a;
        while (b + 1 < n && t[b + 1]->x == t[b]->x + 8)
            b++;
        singles += a == b;
        words++;
        a = b + 1;
    }
    int grid = words >= 3 && singles == words;   /* a table of letters */
    for (int a = 0; a < n;) {
        int b = a;
        if (t[a]->ch == ' ') {   /* between two columns */
            a++;
            continue;
        }
        while (b + 1 < n && t[b + 1]->x == t[b]->x + 8 && !(t[b + 1]->ch == ' ' && is_digit(t[b]->ch)))
            b++;
        int num = 0;
        for (int k = a; k <= b; k++)
            num |= is_digit(t[k]->ch);
        /* words after it, one space apart */
        while (!grid && !num && b + 1 < n && t[b + 1]->x == t[b]->x + 16) {
            int e = b + 1, d = is_digit(t[e]->ch);
            while (e + 1 < n && t[e + 1]->x == t[e]->x + 8)
                d |= is_digit(t[++e]->ch);
            if (d || panel_of(t[e]) != panel_of(t[a]))
                break;
            b = e;
        }
        uint32_t s[64];
        int m = 0;
        for (int k = a; k <= b && m < 63; k++) {
            if (k > a && t[k]->x > t[k - 1]->x + 8)
                s[m++] = ' ';
            s[m++] = t[k]->ch;
        }
        float x0 = t[a]->x, x1 = t[b]->x + 8;
        /* Digits next to some in another color: each in its place. */
        const ct_ui_tile *l = tile_at(t[a]->layer, t[a]->x - 8, t[a]->y), *r = tile_at(t[b]->layer, t[b]->x + 8, t[b]->y);
        if (num && ((l && l->kind == CT_UI_TEXT && l->ch != ' ') || (r && r->kind == CT_UI_TEXT && r->ch != ' '))) {
            for (int k = a; k <= b; k++)
                draw_text(&t[k]->ch, 1, (float)t[k]->x - 1, (float)t[k]->x + 9, (float)t[k]->y + 7, cap, c, 2);
        } else if (grid)
            draw_text(s, m, x0 - 2, x1 + 2, (float)t[a]->y + 7, 7.0f, c, 2);
        else if (num)
            draw_number(s, m, x0, x1, (float)t[a]->y + 7, cap, c);
        else
            draw_text(s, m, x0, x1, (float)t[a]->y + 7, cap, c, 0);
        a = b + 1;
    }
}

static void draw_fixed(const sched_vmem *m)
{
    for (int k = 0; k < nt; k++) {
        const ct_ui_tile *t = &tl[k];
        if (t->kind == CT_UI_BUTTON) {
            draw_button((int)t->ch, (float)t->x + 4, (float)t->y + 4, 13.0f);
            continue;
        }
        if (t->kind == CT_UI_SMALL) {
            const ct_ui_tile *q = tile_at(t->layer, t->x - 8, t->y);
            if (q && q->kind == CT_UI_SMALL)
                continue;
            uint32_t s[4];
            int n = 0;
            for (q = t; q && q->kind == CT_UI_SMALL && n < 4; q = tile_at(t->layer, t->x + 8 * n, t->y))
                s[n++] = q->ch;
            /* Over a column of numbers it ends where they do. */
            const ct_ui_tile *under = NULL;
            for (int d = 5; d <= 12 && !under; d++)
                for (int i = 0; i < n && !under; i++) {
                    under = tile_at(t->layer, t->x + 8 * i, t->y + d);
                    under = under && under->kind == CT_UI_TEXT && is_digit(under->ch) ? under : NULL;
                }
            float end = (float)(t->x + 8 * n);
            for (q = under; q && q->kind == CT_UI_TEXT && is_digit(q->ch); q = tile_at(q->layer, q->x + 8, q->y))
                end = (float)q->x + 8;
            draw_text(s, n, end - (float)(8 * n), end, (float)t->y + 7.5f, 4.6f, (color){0.90f, 0.78f, 0.52f, 1}, 1);
            continue;
        }
        if (t->kind != CT_UI_TEXT)
            continue;
        const ct_ui_tile *l = tile_at(t->layer, t->x - 8, t->y), *l2 = tile_at(t->layer, t->x - 16, t->y);
        if ((l && l->kind == CT_UI_TEXT && l->pal == t->pal) ||
            (!(l && l->kind == CT_UI_TEXT) && l2 && l2->kind == CT_UI_TEXT && l2->pal == t->pal))
            continue;
        const ct_ui_tile *run[40];
        int n = 0;
        for (const ct_ui_tile *q = t; q && n < 40;) {
            run[n++] = q;
            const ct_ui_tile *a = tile_at(q->layer, q->x + 8, q->y), *b = tile_at(q->layer, q->x + 16, q->y);
            q = a && a->kind == CT_UI_TEXT ? a : b && b->kind == CT_UI_TEXT ? b : NULL;
            if (q && q->pal != t->pal)
                q = NULL;
        }
        bare = panel_of(t) < 0 && !n_panels;
        draw_run(run, n, ink(m, t));
        bare = 0;
    }
}

/* ---- lines of the text engine ---- */

typedef struct { int n, y, name; color c; ct_text_glyph g[CT_TEXT_GLYPHS]; } line;
static line lines[24];
static int n_lines;

static void read_lines(const sched_vmem *m)
{
    static uint8_t px[H + 4 * M][W + 2 * M];
    n_lines = 0;
    int any = 0;
    for (int k = 0; k < nt; k++) {
        if (tl[k].kind != CT_UI_LINE)
            continue;
        if (!any)
            memset(px, 0, sizeof px);
        any = 1;
        int big = tl[k].layer == OBJ_LAYER;   /* (a sprite of 16 x 16) */
        for (int q = 0; q < (big ? 4 : 1); q++)
            for (int y = 0; y < 8; y++) {
                unsigned w = m->vram[(tl[k].chr + 16 * (q & 1) + 256 * (q >> 1) + y) & 0x7FFF];
                int py = tl[k].y + M + 8 * (q >> 1) + y, px_ = tl[k].x + M + 8 * (q & 1);
                for (int x = 0; x < 8 && py >= 0 && py < H + 4 * M && px_ >= 0 && px_ + x < W + 2 * M; x++)
                    px[py][px_ + x] = (w >> (7 - x) & 1) && (w >> (15 - x) & 1);
            }
    }
    if (!any)
        return;
    for (int k = 0; k < nt; k++) {   /* rows from the top: tl is in the picture's order */
        if (tl[k].kind != CT_UI_LINE)
            continue;
        int y = tl[k].y + M, left = 0, name = tl[k].layer == OBJ_LAYER;
        for (int v = 0; v < (name ? 16 : 8) && !left; v++)
            left = memchr(px[y + v], 1, W + 2 * M) != NULL;
        if (!left)
            continue;   /* read already */
        static const int8_t tops[] = {4, -4, 0, 1, 2, 3, 5, 6, 7};
        line *l = &lines[n_lines];
        int n = -1, top = 0;
        for (size_t j = 0; j < sizeof tops && n <= 0; j++) {
            top = y + tops[j];
            if (top >= 0)
                n = ct_ui_line(px[top], W + 2 * M, W + 2 * M, l->g, CT_TEXT_GLYPHS);
        }
        int bad = n <= 0;
        for (int j = 0; j < n && !bad; j++)
            bad = !has(l->g[j].ch);
        if (bad || n_lines >= 23) {   /* not letters: as they are */
            for (int j = 0; j < nt; j++)
                if (tl[j].kind == CT_UI_LINE && tl[j].y == tl[k].y)
                    tl[j].kind = CT_UI_ART;
            memset(px[y], 0, (name ? 16 : 8) * sizeof px[0]);
            continue;
        }
        memset(px[top], 0, 12 * sizeof px[0]);
        for (int j = 0; j < n; j++)
            l->g[j].x = (int16_t)(l->g[j].x - M);
        l->n = n;
        l->y = top - M;
        l->name = name;
        l->c = name ? (color){0.97f, 0.97f, 0.97f, 1} : ink(m, &tl[k]);
        n_lines++;
    }
}

static int word_is(const uint32_t *s, int n, const char *w)
{
    for (int k = 0; k < n; k++)
        if (!w[k] || s[k] != (uint32_t)(unsigned char)w[k])
            return 0;
    return !w[n];
}

static void draw_lines(void)
{
    for (int i = 0; i < n_lines; i++) {
        const line *l = &lines[i];
        if (l->name) {   /* (all of it at once, around its middle) */
            uint32_t s[2 * CT_TEXT_GLYPHS];
            int n = 0;
            for (int k = 0; k < l->n; k++) {
                if (k && l->g[k].x > l->g[k - 1].x + l->g[k - 1].w + 1)
                    s[n++] = ' ';
                s[n++] = l->g[k].ch;
            }
            float mid = 0.5f * (float)(l->g[0].x + l->g[l->n - 1].x + l->g[l->n - 1].w);
            draw_text(s, n, mid - 70, mid + 70, (float)l->y + 11, 8.0f, l->c, 2);
            continue;
        }
        struct { int a, b; } wd[CT_TEXT_GLYPHS];
        int nw = 0;
        for (int a = 0; a < l->n;) {
            int b = a;
            while (b + 1 < l->n && l->g[b + 1].x <= l->g[b].x + l->g[b].w + 1)
                b++;
            wd[nw].a = a;
            wd[nw++].b = b;
            a = b + 1;
        }
        for (int j = 0; j < nw; j++) {
            uint32_t s[CT_TEXT_GLYPHS];
            int n = 0;
            for (int k = wd[j].a; k <= wd[j].b; k++)
                s[n++] = l->g[k].ch;
            /* "the A Button": its picture on the controller in use */
            if (j + 1 < nw) {
                uint32_t u[CT_TEXT_GLYPHS];
                int nu = 0;
                for (int k = wd[j + 1].a; k <= wd[j + 1].b; k++)
                    u[nu++] = l->g[k].ch;
                int stop = nu > 6 && !((u[nu - 1] | 32) >= 'a' && (u[nu - 1] | 32) <= 'z');
                int but = word_is(u, nu - stop, "Button") || word_is(u, nu - stop, "button");
                int b = n == 1 && strchr("ABXYLR", (int)s[0]) ? (int)s[0]
                        : word_is(s, n, "Start") || word_is(s, n, "START") ? 'S'
                        : word_is(s, n, "Select") || word_is(s, n, "SELECT") ? 'E' : 0;
                if (but && b) {
                    float x0 = l->g[wd[j].a].x;
                    float hw = draw_button(b, x0 + 7, (float)l->y + 4.5f, 14.0f);
                    if (stop)
                        draw_text(&u[nu - 1], 1, x0 + 8 + hw, x0 + 20 + hw, (float)l->y + 8, 8.0f, l->c, 0);
                    j++;
                    continue;
                }
            }
            float x0 = l->g[wd[j].a].x, x1 = l->g[wd[j].b].x + l->g[wd[j].b].w;
            draw_text(s, n, x0, x1, (float)l->y + 8, 8.0f, l->c, 0);
        }
    }
}

/* ---- gauges, the pointer, pictures ---- */

static void draw_gauges(void)
{
    for (int k = 0; k < nt; k++) {
        if (tl[k].kind != CT_UI_GAUGE_END || tl[k].part != CT_UI_LEFT)
            continue;
        int n = 0, full = 0;
        const ct_ui_tile *t;
        while ((t = tile_at(tl[k].layer, tl[k].x + 8 * (n + 1), tl[k].y)) && t->kind == CT_UI_GAUGE) {
            full += t->part;
            n++;
        }
        if (!n)
            continue;
        float x0 = (float)tl[k].x + 5, x1 = (float)tl[k].x + 8 * (float)n + 11, y = (float)tl[k].y + 4;
        float f = (float)full / (8.0f * (float)n);
        round_rect(ov, x0 - 0.6f, y - 2.6f, x1 + 0.6f, y + 2.6f, 2.6f, (color){0.75f, 0.80f, 0.90f, 0.55f},
                   (color){0.55f, 0.60f, 0.72f, 0.55f});
        round_rect(ov, x0, y - 2.0f, x1, y + 2.0f, 2.0f, (color){0.02f, 0.03f, 0.06f, 0.92f},
                   (color){0.06f, 0.08f, 0.13f, 0.92f});
        if (f > 0.0f) {
            float e = x0 + (x1 - x0) * f;
            e = e < x0 + 3 ? x0 + 3 : e;
            color a = f >= 1.0f ? (color){1.0f, 0.90f, 0.55f, 1} : (color){0.45f, 0.85f, 1.0f, 1};
            color b = f >= 1.0f ? (color){0.92f, 0.62f, 0.18f, 1} : (color){0.12f, 0.45f, 0.85f, 1};
            round_rect(ov, x0, y - 2.0f, e, y + 2.0f, 2.0f, a, b);
        }
    }
}

/* The pointer at (x, y) (its right end, its middle): a gold arrow, and the row it is on lit up. */
static void draw_pointer(float x, float y)
{
    float to = 0;
    const panel *in = NULL;
    for (int k = 0; k < n_panels; k++)
        if (x >= (float)panels[k].x0 && x < (float)panels[k].x1 && y >= (float)panels[k].y0 && y < (float)panels[k].y1)
            in = &panels[k];
    for (int go = 1; go;) {   /* the words from here on, with no wide gap */
        go = 0;
        for (int k = 0; k < nt; k++) {
            const ct_ui_tile *t = &tl[k];
            if ((t->kind == CT_UI_TEXT || t->kind == CT_UI_ART) && t->layer != OBJ_LAYER && (float)t->y < y + 3 &&
                (float)t->y + 8 > y - 3 && (float)t->x < (to > 0 ? to + 9 : x + 14) && (float)t->x + 8 > (to > 0 ? to : x)) {
                to = (float)t->x + 8;
                go = 1;
            }
        }
    }
    if (to > x && in) {
        to = fminf(to + 4, (float)in->x1 - 4);
        int a = (int)(x * (float)S), b = (int)(to * (float)S), y0 = (int)((y - 7 - (float)oy0) * (float)S);
        for (int j = 0; j < 14 * S; j++)
            for (int i = a; i < b; i++) {
                float u = (float)(i - a) / (float)(b - a), v = fabsf((float)j / (7.0f * (float)S) - 1.0f);
                put(ov, i, y0 + j, (color){0.95f, 0.78f, 0.42f, 0.30f}, (1 - u) * sat((1.0f - v) * 6.0f));
            }
    }
    float cy = (y - (float)oy0) * (float)S, tip = (x + 1) * (float)S, len = 7.0f * (float)S, half = 4.6f * (float)S;
    for (int pass = 0; pass < 2; pass++)
        for (int j = (int)-half - 1; j <= (int)half + 1; j++)
            for (int i = 0; i <= (int)len + 1; i++) {   /* i: from the tip back */
                float d = (float)i * half / len - fabsf((float)j);
                if ((float)i > len * 0.62f)   /* notched at the back */
                    d = fminf(d, fabsf((float)j) - ((float)i - len * 0.62f) * half / (len * 0.38f) * 0.8f + 0.5f);
                if (d <= 0)
                    continue;
                int xx = (int)tip - i, yy = (int)cy + j, o = S / 2;
                if (!pass)
                    put(ov, xx + o, yy + o, (color){0, 0, 0, 0.45f}, sat(d));
                else
                    put(ov, xx, yy, mixc((color){1.0f, 0.93f, 0.66f, 1}, (color){0.90f, 0.60f, 0.20f, 1},
                                         sat(((float)j + half) / (2 * half))), sat(d));
            }
}

static void draw_pointers(void)
{
    for (int k = 0; k < nt; k++) {
        const ct_ui_tile *t = &tl[k];
        if (t->kind != CT_UI_HAND)
            continue;
        if (t->layer == OBJ_LAYER)
            draw_pointer((float)t->x + 14, (float)t->y + 5);
        else if (t->part == 0)
            draw_pointer((float)t->x + 15, (float)t->y + 11);
        else if (t->part == 1 && !tile_at(t->layer, t->x - 8, t->y))
            draw_pointer((float)t->x + 7, (float)t->y + 11);
    }
}

/* The up and down arrows by a list: triangles. */
static void draw_arrow(const ct_ui_tile *t)
{
    float cx = ((float)t->x + 8) * (float)S, cy = ((float)(t->y - oy0) + 8) * (float)S, h = 3.2f * (float)S;
    int up = t->part & CT_UI_TOP;
    for (int j = (int)-h; j <= (int)h; j++)
        for (int i = (int)(-1.4f * h); i <= (int)(1.4f * h); i++) {
            float from = up ? (float)j + h : h - (float)j;   /* 0 at the tip */
            float d = from * 0.68f - fabsf((float)i);
            if (d > 0)
                put(ov, (int)cx + i, (int)cy + j, (color){1.0f, 0.85f, 0.50f, 1}, sat(d));
        }
}

static int is_art(int k, int screen)
{
    if (!k)
        return 0;
    const ct_ui_tile *t = &tl[k - 1];
    if (t->layer == OBJ_LAYER)
        return screen == CT_UI_PAGE && t->kind != CT_UI_HAND && t->kind != CT_UI_ARROW;
    return t->kind == CT_UI_ART;
}

static void draw_art(const uint8_t *bgrx, int screen)
{
    for (int y = 0; y < H; y++) {
        int yo = (y - oy0) * S;
        if (yo < 0 || yo >= oh)
            continue;
        for (int x = 0; x < W; x++) {
            if (!is_art(of_px[y * W + x], screen))
                continue;
            const uint8_t *p = bgrx + (y * W + x) * 4;
            for (int j = 0; j < S; j++) {
                uint8_t *d = ov + ((size_t)(yo + j) * (size_t)ow + (size_t)(x * S)) * 4;
                for (int i = 0; i < S; i++, d += 4)
                    d[0] = p[2], d[1] = p[1], d[2] = p[0], d[3] = 255;
            }
        }
    }
}

int hdui_frame(const sched_prov_px *prov, const sched_vmem *m, const uint8_t *bgrx,
               const uint8_t *layers, int brightness, int scale, unsigned extra, hdui_result *r)
{
    memset(r, 0, sizeof *r);
    r->bgrx = bgrx;
    r->layers = layers;
    if (!F.ok || !prov || !m || !ct_ui_available())
        return CT_UI_SCENE;
    scale = scale < 1 ? 1 : scale > 10 ? 10 : scale;
    gather(prov);
    int screen = ct_ui_tiles(tl, nt);
    for (int k = 0; k < nt && screen == CT_UI_SCENE && names_on; k++)
        if (tl[k].kind == CT_UI_LINE && tl[k].layer == OBJ_LAYER) {
            read_lines(m);
            if (!n_lines)
                break;
            screen = CT_UI_BOXES;
            r->names = 1;
        }
    if (screen == CT_UI_SCENE)
        return screen;
    for (int k = 0; k < nt; k++)
        if ((tl[k].kind == CT_UI_TEXT) && !has(tl[k].ch))
            tl[k].kind = CT_UI_ART;
    if (!r->names)
        read_lines(m);
    find_panels();

    /* The picture without it: the page empty, a window's place dark. */
    memcpy(out_px, bgrx, sizeof out_px);
    memcpy(out_layers, layers, sizeof out_layers);
    uint64_t h = 0xCBF29CE484222325ull;
    double lit = 0, ref = 0;   /* the interface's pixels against their colors: how far it has faded */
    int y0 = H, y1 = 0;
    double tr = 0, tg = 0, tb = 0;
    int tn = 0;
    int clear = screen == CT_UI_PAGE || (!n_panels && !r->names);   /* (the credits' letters stand on nothing) */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int i = y * W + x, k = of_px[i];
            int ui = screen == CT_UI_PAGE || (k && tl[k - 1].kind != CT_UI_NONE);
            if (!ui)
                continue;
            y0 = y < y0 ? y : y0;
            if (k && tl[k - 1].layer != OBJ_LAYER && !(prov[i].layer & 8)) {
                unsigned c = m->cgram[prov[i].cidx];
                lit += bgrx[i * 4] + bgrx[i * 4 + 1] + bgrx[i * 4 + 2];
                ref += ((c & 31) + (c >> 5 & 31) + (c >> 10 & 31)) * 255.0 / 31.0;
            }
            y1 = y + 1;
            if (k && tl[k - 1].kind == CT_UI_FILL) {
                tr += bgrx[i * 4 + 2], tg += bgrx[i * 4 + 1], tb += bgrx[i * 4];
                tn++;
            }
            if (is_art(k, screen))
                h = (h ^ (uint64_t)(bgrx[i * 4] | bgrx[i * 4 + 1] << 8 | bgrx[i * 4 + 2] << 16) ^ (uint64_t)i << 24) *
                    0x100000001B3ull;
            out_px[i * 4] = clear ? 0 : 26;
            out_px[i * 4 + 1] = clear ? 0 : 17;
            out_px[i * 4 + 2] = clear ? 0 : 13;
            out_layers[i] = 5;   /* the backdrop */
        }
    r->screen = screen;
    r->bgrx = out_px;
    r->layers = out_layers;
    if (y1 <= y0)
        return screen;
    y0 = y0 > 4 ? y0 - 4 : 0;
    y1 = y1 < H - 4 ? y1 + 4 : H;

    /* The window's own color, roughly, tints the glass (the game lets the player pick one). */
    /* (Its brightness register may already hold the next lines' value: a fight blanks the last ones.) */
    if (ref > 0)
        brightness = (int)(lit / ref * 15.0 + 0.5);
    float bright = (float)(brightness < 0 ? 0 : brightness > 15 ? 15 : brightness) / 15.0f;
    color tint = {0.35f, 0.38f, 0.42f, 1};
    if (tn && bright > 0.5f)
        tint = (color){(float)((int)(tr / tn / 16) * 16) / 255.0f, (float)((int)(tg / tn / 16) * 16) / 255.0f,
                       (float)((int)(tb / tn / 16) * 16) / 255.0f, 1};

    int par[4] = {scale, opacity, y0, y1};
    uint64_t hb = fnv(fnv(0xCBF29CE484222325ull, par, sizeof par), panels, (size_t)n_panels * sizeof *panels);
    hb = fnv(hb, &tint, sizeof tint);
    for (int k = 0; k < nt; k++)
        if (tl[k].kind > CT_UI_ART && tl[k].kind != CT_UI_FRAME && tl[k].kind != CT_UI_FILL && tl[k].kind != CT_UI_BACK) {
            const ct_ui_tile *t = &tl[k];
            uint32_t v[4] = {(uint32_t)(uint16_t)t->x << 16 | (uint16_t)t->y, t->ch,
                             (uint32_t)(t->kind << 24 | t->part << 16 | t->pal << 8 | t->layer), t->chr};
            h = fnv(h, v, sizeof v);
        }
    /* A window another one covers in part: its edge is under that one, not at its first letter. */
    for (int k = 0; k < nt; k++)
        if (tl[k].kind == CT_UI_TEXT) {
            int w = panel_of(&tl[k]);
            if (w >= 0 && tl[k].x < panels[w].x0 + 3)
                panels[w].x0 = tl[k].x - 6;
        }
    for (int l = 0; l < n_lines; l++)
        h = fnv(fnv(h, &lines[l].y, sizeof lines[l].y), lines[l].g, (size_t)lines[l].n * sizeof lines[l].g[0]);
    h = fnv(h, m->cgram, 256);   /* the background palettes */
    int b16 = (int)(bright * 15.0f + 0.5f);
    h = fnv(fnv(fnv(h, &hb, sizeof hb), &extra, sizeof extra), &b16, sizeof b16);
    r->x = 0;
    r->y = (float)y0;
    r->cw = W;
    r->ch = (float)(y1 - y0);
    r->w = W * scale;
    r->h = (y1 - y0) * scale;
    if (ov && h == last_hash) {
        r->rgba = ov;
        r->gen = gen;
        return screen;
    }
    size_t need = (size_t)r->w * (size_t)r->h * 4;
    if (need > ov_cap) {
        free(ov);
        free(base);
        ov = malloc(need);
        base = malloc(need);
        ov_cap = ov && base ? need : 0;
        last_base = 0;
        if (!ov_cap)
            return CT_UI_SCENE;
    }
    if (cache_scale != scale)
        cache_clear();
    cache_scale = scale;
    ow = r->w, oh = r->h, S = scale, oy0 = y0;
    if (hb != last_base) {
        memset(base, 0, need);
        for (int k = 0; k < n_panels; k++)
            draw_panel(&panels[k], tint);
        last_base = hb;
    }
    memcpy(ov, base, need);
    draw_art(bgrx, screen);
    draw_gauges();
    draw_pointers();
    draw_fixed(m);
    draw_lines();
    for (int k = 0; k < nt; k++)
        if (tl[k].kind == CT_UI_ARROW)
            draw_arrow(&tl[k]);
    if (b16 < 15)   /* fading in or out with the console's picture */
        for (size_t k = 0; k < need; k++)
            ov[k] = (uint8_t)((ov[k] * b16) / 15);
    last_hash = h;
    r->rgba = ov;
    r->gen = ++gen;
    return screen;
}
