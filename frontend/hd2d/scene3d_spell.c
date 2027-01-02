/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_spell.h. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "scene3d_ice.h"
#include "scene3d_spell.h"

enum { W = 320, H = 288, X0 = 32, Y0 = 32,      /* the screen with a margin */
       MAX_SEEN = 64, MAX_LIVE = 72, MAX_MOTES = 900, MAX_TRIS = 9000, MAX_SHAPES = 8, MAX_MARKS = 6, MAX_SPOTS = 200, SW = 128, SH = 112,
       K_SPARK = 4, K_HALO = 5, K_BOLT = 41, K_GLINT = 52, K_ORB = 53, K_RIBBON = 54, K_FIRE = 55,
       K_RING = 22, K_FACET = 40, K_DARK = 58, K_DOME = 59, K_SMOKE = 60, K_WATER = 61, K_STREAM = 62, K_BEAM = 63 };
enum { NOTHING, FIRE, GLINT, ORB, RING, GAS };
/* What a mote is: a spark, a sparkle that rises, a drop, a flake, cold breath, smoke, dark smoke, a ring on wet ground. */
enum { SPARK, SPARKLE, DROP, FLAKE, BREATH, SMOKE, SHADE, RIPPLE, FLAME };
enum { DOME = 1, BEAM, CLOUD, NIGHT, LASER, PRISM };     /* (NIGHT: a figure of straight lines, all black) */
typedef struct { int what, who; float x, y, w, h, n, col[3]; } seen_;       /* screen px: its middle, its size */
typedef struct {
    int what, who, of, cast;        /* of: CT_SPELL_*, one; cast: about the one who makes it, before it strikes */
    float x, y, w, h, col[3];       /* as seen; eased */
    float gone, age, amt, seed, at[3], px;  /* in the world; px: how large a console px is there */
} live_;
typedef struct { float x[3], v[3], col[3], size, t, life, seed, pull; int is; } mote;
typedef struct { int what, of; float x, y, w, h, col[3], gone, age, amt, seed, at[3], to[3]; int black; } shape_;      /* (to: a beam's other end; until it is in the world both are screen px) */    /* a light or a dark the console cuts out: screen px, its middle and foot */

static seen_ seen[MAX_SEEN];
static int n_seen;
static live_ live[MAX_LIVE];
static mote motes[MAX_MOTES];
static int next_mote, n_tris, n_spots, spots_of;
static shape_ shapes[MAX_SHAPES];
static s3d_mark marks[MAX_MARKS];
static float mark_life[MAX_MARKS], spots[MAX_SPOTS][2], spots_col[3], struck_at[3], dark_now;
static int of_, by_, struck, last_of;      /* this move: of what, whose, whether it has struck */
static uint8_t taken[CT_SCENE_MAX_OBJECTS];
static float clock_, ground_, hole_[5], hole_on, hole_col[3];    /* a light over all but a round place: its middle, how far it has got (screen px) */
static int berg_, now_;
static uint32_t map_, rnd_ = 0x51ED270Bu;
static s3d_drop out_[3 * MAX_TRIS];

static float rnd(void)
{
    rnd_ ^= rnd_ << 13;
    rnd_ ^= rnd_ >> 17;
    rnd_ ^= rnd_ << 5;
    return (float)(rnd_ >> 8) / 16777216.0f;
}

/* ---- what the console shows ---- */
static uint16_t pic[H][W];      /* color + 1 */
static uint8_t done[H][W];

static void paint(const ct_scene *s, const ct_scene_object *o)
{
    memset(pic, 0, sizeof pic);
    for (int j = o->n_pieces - 1; j >= 0; j--) {
        int e = o->piece[j] & 127;
        unsigned w0 = s->oam[2 * e], w1 = s->oam[2 * e + 1], hi = s->oam[0x100 + e / 8] >> (2 * (e % 8));
        int size = s->obj_size[hi >> 1 & 1], x = (int)(w0 & 0xFF) - (hi & 1 ? 256 : 0), y = (int)(w0 >> 8);
        if (y >= 224)
            y -= 256;
        if (s->sprite_gone[e / 32] >> (e % 32) & 1)
            continue;
        for (int v = 0; v < size; v++)
            for (int u = 0; u < size; u++) {
                int cx = w1 & 0x4000 ? size - 1 - u : u, cy = w1 & 0x8000 ? size - 1 - v : v, px = x + u + X0, py = y + v + Y0;
                if (px < 0 || py < 0 || px >= W || py >= H)
                    continue;
                unsigned t = ((((w1 & 0xFF) >> 4) + (unsigned)(cy >> 3)) & 15) << 4 | ((w1 + (unsigned)(cx >> 3)) & 15);
                unsigned a = s->obj_chr[w1 >> 8 & 1] + t * 16 + (unsigned)(cy & 7), sh = 7u - (unsigned)(cx & 7);
                unsigned p = s->vram[a & 0x7FFF] >> sh, q = s->vram[(a + 8) & 0x7FFF] >> sh;
                unsigned i = (p & 1) | (p >> 8 & 1) << 1 | (q & 1) << 2 | (q >> 8 & 1) << 3;
                if (i)
                    pic[py][px] = (uint16_t)((s->cgram[128 + (w1 >> 9 & 7) * 16 + i] & 0x7FFF) + 1);
            }
    }
}

/* One piece of it, all that hangs together from (x, y) on. */
static int blood_;
static void piece(int k, int x, int y, seen_ *q)
{
    static int todo[W * H];
    int n = 0, x0 = x, x1 = x, y0 = y, y1 = y, edge = 0;
    double c[3] = {0}, wt = 0, warm = 0, red = 0, dark = 0, green = 0, foul = 0;
    todo[n++] = y * W + x, done[y][x] = 1;
    for (int i = 0; i < n; i++) {
        int u = todo[i] % W, v = todo[i] / W, in = 0;
        uint16_t w = (uint16_t)(pic[v][u] - 1);
        double r = (w & 31) / 31.0, g = (w >> 5 & 31) / 31.0, b = (w >> 10 & 31) / 31.0, m = fmax(r, fmax(g, b)), sat = m - fmin(r, fmin(g, b)), a = 0.01 + m * (0.02 + sat * sat);
        c[0] += a * r, c[1] += a * g, c[2] += a * b, wt += a;
        warm += r > 0.5 && r >= g && r > b + 0.28;
        red += r > 0.5 && g < 0.62 * r && b < 0.5 * r;
        green += g > r && g > b + 0.12, foul += (g > r && g > b + 0.12) || (r > 0.2 && b < 0.5 * r);
        dark += m < 0.25;
        x0 = u < x0 ? u : x0, x1 = u > x1 ? u : x1, y0 = v < y0 ? v : y0, y1 = v > y1 ? v : y1;
        for (int j = 0; j < 9; j++) {
            int p = u + j % 3 - 1, t = v + j / 3 - 1;
            if (p < 0 || t < 0 || p >= W || t >= H || !pic[t][p])
                continue;
            in++;
            if (!done[t][p])
                done[t][p] = 1, todo[n++] = t * W + p;
        }
        edge += in < 9;
    }
    float most = (float)fmax(c[0], fmax(c[1], c[2])) + 1e-6f;
    for (int i = 0; i < 3; i++)     /* (pure: light is that, and gets paler by itself where there is much of it) */
        c[i] = wt * 0.95 * pow(c[i] / most, 1.5);
    float w = (float)(x1 - x0 + 1), h = (float)(y1 - y0 + 1), fill = (float)n / (w * h);
    /* (its color: what most of it is, not the white of its glints) */
    *q = (seen_){NOTHING, k, (float)(x0 + x1 + 1) / 2 - X0, (float)(y0 + y1 + 1) / 2 - Y0, w, h, (float)n, {(float)(c[0] / wt), (float)(c[1] / wt), (float)(c[2] / wt)}};
    if (now_ & CT_SPELL_DARK && red > 0.9 * n && c[1] < 0.12 * c[0] && c[2] < 0.12 * c[0])
        blood_ += n;        /* (drops, as they are drawn) */
    float lum = most / (float)wt, aspect = w / h;
    int hollow = 0;     /* nothing about its middle */
    for (int j = -2; j <= 2; j++)
        for (int i = -2; i <= 2; i++)
            hollow += !pic[(y0 + y1) / 2 + j * (int)h / 10][(x0 + x1) / 2 + i * (int)w / 10];
    if (w >= 12 && h >= 9 && aspect > 0.55f && aspect < 2.6f && ((hollow >= 22 && fill < 0.64f) || (w >= 16 && fill < 0.45f && edge > 0.85f * (float)n)))
        q->what = RING;
    else if (n >= 40 && green > 0.08 * n && foul > 0.7 * n && fill > 0.4f && !(now_ & CT_SPELL_MEND))
        q->what = GAS;      /* (foul air: green, of rust about its edges) */
    else if (n <= 90 && w <= 17 && h <= 17 && fill < 0.56f && lum > 0.55f)
        q->what = GLINT;
    else if (warm > 0.62 * n && red > 0.16 * n && n >= 12)
        q->what = FIRE;
    else if (n <= 90 && w <= 17 && h <= 17 && fill < 0.60f && lum > 0.45f)
        q->what = GLINT;
    else if (n >= 9 && w <= 22 && h <= 22 && aspect > 0.72f && aspect < 1.4f && fill > 0.66f && dark < 0.3 * n)
        q->what = ORB;
    else if (n < 9 && lum > 0.3f)
        q->what = GLINT;
}

void s3d_spell_look(const ct_scene *s)
{
    n_seen = 0, now_ = s->spell;
    memset(taken, 0, sizeof taken);
    if (!s->battle || s->mode != CT_SCENE_FIELD || !s->oam || !s->vram || !s->cgram)
        return;
    for (int k = 0; k < s->n_objects; k++) {
        const ct_scene_object *o = &s->object[k];
        if (o->fx != CT_FX_SHINE || !o->lights || o->top || !o->n_pieces)
            continue;
        paint(s, o);
        memset(done, 0, sizeof done);
        blood_ = 0;
        int from = n_seen;
        float all = 0, known = 0, fire = 0, gas = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if (pic[y][x] && !done[y][x] && n_seen < MAX_SEEN) {
                    seen_ *q = &seen[n_seen++];
                    piece(k, x, y, q);
                    all += q->n, known += q->what ? q->n : 0, fire += q->what == FIRE ? q->n : 0, gas += q->what == GAS ? q->n : 0;
                }
        int made = s->spell & ~(CT_SPELL_MEND | CT_SPELL_MIND | CT_SPELL_RAY);
        if ((known < 0.75f * all && gas < 0.4f * all && !made) || (float)blood_ > 0.7f * all) {      /* (a thing: a clock, a heart; its picture stays) */
            n_seen = from;
            continue;
        }
        taken[k] = 1;
        for (int j = from; j < n_seen; j++)
            if (!seen[j].what)
                seen[j].what = gas > 0.4f * all ? GAS : fire > 0.5f * all ? FIRE : made && seen[j].n > 30 ? ORB : GLINT;
    }
}
int s3d_spell_takes(int k) { return k >= 0 && k < CT_SCENE_MAX_OBJECTS && taken[k]; }

/* ---- what there is of it ---- */
static mote *throw_(const float x[3], float out, float up, float size, float life, const float col[3], float pull)
{
    /* (is: a spark; whoever throws another thing says so) */
    mote *q = &motes[next_mote++ % MAX_MOTES];
    float way = 6.28319f * rnd();
    *q = (mote){.x = {x[0], x[1], x[2]}, .v = {out * cosf(way), up, out * sinf(way)}, .col = {col[0], col[1], col[2]},
                .size = size, .life = life, .seed = rnd(), .pull = pull};
    return q;
}

static const float pale[3] = {0.78f, 0.90f, 1.0f}, sea[3] = {0.20f, 0.52f, 0.72f}, ember[3] = {1, 0.55f, 0.16f};

/* On the ground: one place for what falls close together. */
static void mark_(int is, const float x[3], float r, float add)
{
    int at = -1;
    for (int k = 0; k < MAX_MARKS; k++)
        if (marks[k].amt > 0.01f && marks[k].is == is && hypotf(marks[k].x - x[0], marks[k].z - x[2]) < 0.7f * (marks[k].r + r))
            at = k;
    if (at < 0) {
        at = 0;
        for (int k = 1; k < MAX_MARKS; k++)
            if (marks[k].amt < marks[at].amt)
                at = k;
        marks[at] = (s3d_mark){.is = is, .x = x[0], .y = ground_, .z = x[2], .r = 0.5f * r, .amt = 0.011f, .seed = rnd()};
    }
    s3d_mark *q = &marks[at];
    q->r += 0.05f * (fmaxf(q->r, r) - q->r), q->x += 0.03f * (x[0] - q->x), q->z += 0.03f * (x[2] - q->z);
    q->amt = fminf(1, q->amt + add);
    mark_life[at] = is == S3D_MARK_WET ? 1.6f : is == S3D_MARK_FROST ? 1.2f : is == S3D_MARK_DARK ? 0 : 2.0f;
}

/* What a piece is of: the move's one element, or of several the one its color fits. */
static int element(int all, const float *c)
{
    if (!(all & (all - 1)))
        return all;
    float warm = c[0] - c[2];
    if (all & CT_SPELL_FIRE && warm > 0.15f)
        return CT_SPELL_FIRE;
    if (all & CT_SPELL_BOLT && warm > -0.25f)
        return CT_SPELL_BOLT;
    for (int e = 32; e; e >>= 1)
        if (all & e && !(e & (CT_SPELL_FIRE | CT_SPELL_BOLT)))
            return e;
    return all & -all;
}

/* ---- lights and darks the console cuts out of its picture ---- */
static uint8_t cut[SH][SW], seen_cut[SH][SW];
/* One of them from (x, y) on; 0: too small, or all over the picture. */
static int shape_from(const uint8_t *out, int x, int y, int dark, shape_ *q)
{
    static int todo[SW * SH];
    static int row0[SH], row1[SH];
    int n = 0, x0 = x, x1 = x, y0 = y, y1 = y;
    double c[3] = {0}, left = 0;
    todo[n++] = y * SW + x, seen_cut[y][x] = 1;
    for (int k = 0; k < SH; k++)
        row0[k] = SW, row1[k] = -1;
    for (int i = 0; i < n; i++) {
        int u = todo[i] % SW, v = todo[i] / SW;
        const uint8_t *p = &out[(v * 2 * 256 + u * 2) * 4];
        for (int k = 0; k < 3; k++)
            c[k] += p[k] > 128 ? p[k] - 128 : 0;
        left += abs(p[3] - 128);      /* (0: none of the place's light is left) */
        x0 = u < x0 ? u : x0, x1 = u > x1 ? u : x1, y0 = v < y0 ? v : y0, y1 = v > y1 ? v : y1;
        row0[v] = u < row0[v] ? u : row0[v], row1[v] = u > row1[v] ? u : row1[v];
        for (int j = 0; j < 4; j++) {
            int a = u + (j == 0) - (j == 1), b = v + (j == 2) - (j == 3);
            if (a >= 0 && b >= 0 && a < SW && b < SH && cut[b][a] && !seen_cut[b][a])
                seen_cut[b][a] = 1, todo[n++] = b * SW + a;
        }
    }
    int sides = (x0 == 0) + (x1 == SW - 1) + (y0 == 0) + (y1 == SH - 1);
    if (n < 10 || n > SW * SH * (of_ == CT_SPELL_RAY ? 70 : 45) / 100 || sides > (of_ == CT_SPELL_RAY ? 3 : 2))
        return 0;
    int disc = of_ == CT_SPELL_RAY && x1 - x0 > 20 && y1 - y0 > 12 && n > (x1 - x0) * (y1 - y0) * 6 / 10;
    if (of_ == CT_SPELL_RAY && !disc) {      /* its ends: along where it is longest */
        double mx = 0, my = 0, xx = 0, xy = 0, yy = 0, far_ = 0, near_ = 0;
        for (int i = 0; i < n; i++)
            mx += todo[i] % SW, my += todo[i] / SW;
        mx /= n, my /= n;
        for (int i = 0; i < n; i++) {
            double a = todo[i] % SW - mx, b = todo[i] / SW - my;
            xx += a * a, xy += a * b, yy += b * b;
        }
        double way = 0.5 * atan2(2 * xy, xx - yy), cx = cos(way), cy = sin(way);
        for (int i = 0; i < n; i++) {
            double d = (todo[i] % SW - mx) * cx + (todo[i] / SW - my) * cy;
            far_ = d > far_ ? d : far_, near_ = d < near_ ? d : near_;
        }
        if (dark || far_ - near_ < 8)
            return 0;
        float top = (float)fmax(c[0], fmax(c[1], c[2])) + 1e-3f;
        *q = (shape_){.what = LASER, .of = of_, .w = 2 * (float)(far_ - near_), .h = 2 * (float)n / (float)(far_ - near_),
                      .at = {2 * (float)(mx + near_ * cx), 2 * (float)(my + near_ * cy)}, .to = {2 * (float)(mx + far_ * cx), 2 * (float)(my + far_ * cy)},
                      .col = {(float)c[0] / top, (float)c[1] / top, (float)c[2] / top}};
        return 1;
    }
    float w = (float)(x1 - x0 + 1), h = (float)(y1 - y0 + 1), most = (float)fmax(c[0], fmax(c[1], c[2])) + 1e-3f, lean = 0, jag = 0;
    for (int k = y0 + 1; k <= y1; k++)
        lean += fabsf((float)(row0[k] + row1[k]) - (float)(x0 + x1)), jag += fabsf((float)(row1[k] - row0[k]) - (float)(row1[k - 1] - row0[k - 1]));
    lean /= 2 * h * w, jag /= h;
    float wide_ = 0;
    for (int k = y0; k <= y1; k++)
        wide_ += (float)(row1[k] - row0[k] + 1);
    wide_ /= h * w;
    /* (the window along the top hides where it comes from: it begins right under that, all across) */
    int sky = y0 == 0 || (y0 >= 25 && y0 <= 30 && row1[y0] - row0[y0] + 1 >= 0.85f * w && lean < 0.09f && wide_ > 0.85f);
    int shaft = sky && x0 > 0 && x1 < SW - 1 && wide_ > 0.6f && lean < (w < 16 ? 0.20f : 0.12f);      /* (a narrow one turns about) */
    int what = disc ? DOME : (lean < 0.05f || shaft) && sky && h + (float)y0 > 1.1f * w ? BEAM : lean < 0.05f && y0 > 0 && wide_ > 0.66f && (wide_ < 0.97f || (n < 160 && of_ & CT_SPELL_BOLT)) && h < 1.35f * w && jag < 4.5f ? DOME : 0;
    if (dark && of_ & CT_SPELL_DARK && c[0] > 70.0 * n && c[1] + c[2] < 0.25 * c[0])
        return 0;       /* (blood: as the console has it) */
    int black = dark && of_ & CT_SPELL_DARK && left < 24.0 * n;
    if (n < 50 && what != DOME)
        return 0;
    if (!what && black)
        what = NIGHT;
    const float ink[3] = {(float)c[0] / most, (float)c[1] / most, (float)c[2] / most};
    if (!what && !dark && !(element(of_, ink) & (CT_SPELL_WATER | CT_SPELL_ICE | CT_SPELL_DARK)))
        return 0;
    if (!what && dark && !(of_ & CT_SPELL_DARK && jag > 0.4f && wide_ < 0.9f && lean > 0.05f && c[2] > 0))
        return 0;       /* (a figure of straight lines stays as the console has it) */
    *q = (shape_){.what = what ? what : CLOUD, .of = of_, .black = black, .x = (float)(x0 + x1 + 1), .y = 2 * (float)y0 + (what == DOME ? disc ? h : w : 0), .w = 2 * w, .h = 2 * h,
                  .col = {(float)c[0] / most, (float)c[1] / most, (float)c[2] / most}};
    if (what == BEAM)
        q->y = 2 * (float)(y1 + 1);
    /* (only its lower half is left: from its foot, then) */
    if (what == DOME && !disc && h > 6 && row1[y0 + 1] - row0[y0 + 1] + 1 > 0.92f * w && row1[y1 - 1] - row0[y1 - 1] + 1 < 0.8f * w)
        q->y = 2 * (float)(y1 + 1) - 0.55f * w;   /* (lower than round: as its upper half has it) */
    if (!what) {
        spots_of = dark ? of_ : element(of_, ink);
        for (int k = 0; k < 3; k++)
            spots_col[k] = (float)c[k] / most;
        for (int i = (int)(rnd() * 23); i < n && n_spots < MAX_SPOTS; i += n / 150 + 1)
            spots[n_spots][0] = 2.0f * (float)(todo[i] % SW), spots[n_spots++][1] = 2.0f * (float)(todo[i] / SW);
    }
    return 1;
}

int s3d_spell_shapes(const ct_scene *s, uint8_t *out)
{
    int any = 0;
    n_spots = 0;
    for (int k = 0; k < MAX_SHAPES; k++)
        shapes[k].gone += shapes[k].what ? 1.0f / 60 : 0;
    if (!s->battle || (!s->spell && !of_))
        return 0;
    /* (the dark gives no light: what the console has it shed over all the place goes) */
    static float less;
    less += ((of_ & CT_SPELL_DARK ? 0.88f : 0) - less) * 0.2f;
    for (int k = 0; less > 0.01f && k < 256 * 224; k++)
        for (int i = 0; i < 3; i++)
            if (out[4 * k + i] > 128)
                out[4 * k + i] = (uint8_t)(128.5f + (1 - less) * (float)(out[4 * k + i] - 128));
    /* A great dome of every color, over them all. */
    if (of_ & CT_SPELL_MEND) {
        int n = 0, a = 256, b = -1, top_ = 224;
        for (int y = 0; y < 150; y += 2)
            for (int x = 0; x < 256; x += 2)
                if (out[(y * 256 + x) * 4 + 3] < 190)
                    n++, a = x < a ? x : a, b = x > b ? x : b, top_ = y < top_ ? y : top_;
        if (n > 110) {
            int at = 0;
            for (int k = 0; k < MAX_SHAPES; k++)
                at = shapes[k].what == PRISM ? k : shapes[at].what != PRISM && !shapes[k].what ? k : at;
            shape_ *q = &shapes[at];
            if (q->what != PRISM)
                *q = (shape_){.what = PRISM, .of = CT_SPELL_MEND, .seed = rnd()};
            q->x = 0.5f * (float)(a + b + 2), q->w = (float)(b - a + 2), q->y = (float)top_ + 0.60f * q->w, q->h = q->w, q->gone = 0;
            q->col[0] = q->col[1] = q->col[2] = 1;
            for (int k = 0; k < 256 * 224; k++)
                memcpy(&out[4 * k], (const uint8_t[4]){128, 128, 128, 255}, 4);
            return 1;
        }
    }
    /* A light over all the place but for a round part about its middle, which
       grows or shrinks: its rim is a ring of the thing, and it is much fainter itself. */
    int lit_ = 0, x0 = 256, x1 = -1, y0 = 224, a0 = 256, a1 = -1, b0 = 224, b1 = -1;
    double c[3] = {0};
    for (int y = 0; y < 150; y += 2)
        for (int x = 0; x < 256; x += 2) {
            const uint8_t *p = &out[(y * 256 + x) * 4];
            if (p[0] > 138 || p[1] > 138 || p[2] > 138) {
                lit_++, a0 = x < a0 ? x : a0, a1 = x > a1 ? x : a1, b0 = y < b0 ? y : b0, b1 = y > b1 ? y : b1;
                for (int k = 0; k < 3; k++)
                    c[k] += p[k] > 128 ? p[k] - 128 : 0;
            } else
                x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0;
        }
    int pillar = b0 == 0 && a0 > 0 && a1 < 254 && lit_ * 4 > (a1 - a0 + 2) * (b1 - b0 + 2) * 9 / 10;     /* (one straight shaft from above) */
    int over = lit_ > 2200 && !pillar && of_ & (CT_SPELL_FIRE | CT_SPELL_ICE | CT_SPELL_MEND | CT_SPELL_BOLT);
    if (over) {
        float most = (float)fmax(c[0], fmax(c[1], c[2])) + 1e-3f;
        for (int k = 0; k < 3; k++)
            hole_col[k] = (float)c[k] / most;
        if (x1 > x0 + 6) {
            hole_[0] = 0.5f * (float)(x0 + x1 + 2), hole_[2] = 0.5f * (float)(x1 - x0 + 2), hole_[1] = (float)y0 + 0.72f * hole_[2], hole_on = 1;
            any = 1;
        }
    }
    static float dim;
    int blue = of_ & CT_SPELL_ICE && lit_ > 900 && c[2] > 1.25 * c[0], cold = blue && !pillar;
    berg_ |= blue;
    if (cold)
        berg_ = 1, hole_on = 0, over = 1;
    dim = cold ? 1 : dim + ((over ? 0.72f : 0) - dim) * 0.25f;
    for (int k = 0; dim > 0.01f && k < 256 * 224; k++)
        for (int i = 0; i < 3; i++)
            if (out[4 * k + i] > 128)
                out[4 * k + i] = (uint8_t)(128.5f + (1 - dim) * (float)(out[4 * k + i] - 128));
    for (int dark = 1; dark >= 0 && !over; dark--) {
        memset(seen_cut, 0, sizeof seen_cut);
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++) {
                const uint8_t *p = &out[(y * 2 * 256 + x * 2) * 4];
                int top = p[0] > p[1] ? p[0] : p[1];
                cut[y][x] = dark ? p[3] < 200 : p[3] >= 200 && (top > p[2] ? top : p[2]) > 136;
            }
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++) {
                shape_ q;
                if (!cut[y][x] || seen_cut[y][x])
                    continue;
                static uint8_t before[SH][SW];
                memcpy(before, seen_cut, sizeof before);
                if (!shape_from(out, x, y, dark, &q))
                    continue;
                any = 1;
                for (int v = 0; v < SH; v++)
                    for (int u = 0; u < SW; u++)
                        if (seen_cut[v][u] && !before[v][u])
                            for (int b = -3; b < 5; b++)
                                for (int a = -3; a < 5; a++) {
                                    int px = 2 * u + a, py = 2 * v + b;
                                    if (px >= 0 && py >= 0 && px < 256 && py < 224)
                                        memcpy(&out[(py * 256 + px) * 4], (const uint8_t[4]){128, 128, 128, 255}, 4);
                                }
                if (q.what == CLOUD)
                    continue;
                int at = -1, free_ = 0;
                for (int k = 0; k < MAX_SHAPES; k++) {
                    if (!shapes[k].what)
                        free_ = k;
                    else if (shapes[k].what == q.what && shapes[k].gone > 0 && fabsf(shapes[k].x - q.x) < 50)
                        at = k;
                }
                if (at < 0)
                    shapes[at = free_] = q, shapes[at].seed = rnd();
                if (q.what == LASER) {
                    q.age = shapes[at].age, q.seed = shapes[at].seed;
                    shapes[at] = q;
                    continue;
                }
                shape_ *o = &shapes[at];
                o->gone = 0, o->of = q.of, o->black = q.black;
                o->x += 0.5f * (q.x - o->x), o->y += 0.5f * (q.y - o->y), o->w += 0.5f * (q.w - o->w), o->h += 0.5f * (q.h - o->h);
                for (int k = 0; k < 3; k++)
                    o->col[k] += 0.3f * (q.col[k] - o->col[k]);
            }
    }
    return any;
}

int s3d_spell_picture(const ct_scene *s, const uint32_t *px)
{
    enum { PW = 512, PH = 448, PX = 128, PY = 112, CW = PW / 2, CH = PH / 2 };
    static uint8_t on[CH][CW];
    static int todo[CW * CH];
    int all = 0, warm = 0;
    if (!px || !s->battle || !(of_ & (CT_SPELL_FIRE | CT_SPELL_ICE)))
        return 0;
    for (int y = 0; y < CH; y++)
        for (int x = 0; x < CW; x++) {
            const uint8_t *p = (const uint8_t *)&px[2 * y * PW + 2 * x];   /* blue first */
            on[y][x] = px[2 * y * PW + 2 * x] && p[0] + p[1] + p[2] > 90;
            all += on[y][x], warm += on[y][x] && (p[2] > p[0] + 50 || (p[2] > 200 && p[2] >= p[0]));
        }
    if (all < 12)
        return 0;
    if (of_ & CT_SPELL_ICE && warm * 2 < all) {
        berg_ |= all > 900;
        return all > 900 || berg_ > 1;
    }
    if (!(of_ & CT_SPELL_FIRE) || warm * 2 < all)
        return 0;
    for (int y = 0; y < CH; y++)
        for (int x = 0; x < CW; x++) {
            if (!on[y][x])
                continue;
            int n = 0, x0 = x, x1 = x, y0 = y, y1 = y;
            on[y][x] = 0, todo[n++] = y * CW + x;
            for (int i = 0; i < n; i++) {
                int u = todo[i] % CW, v = todo[i] / CW;
                x0 = u < x0 ? u : x0, x1 = u > x1 ? u : x1, y0 = v < y0 ? v : y0, y1 = v > y1 ? v : y1;
                for (int j = 0; j < 9; j++) {
                    int a = u + j % 3 - 1, b = v + j / 3 - 1;
                    if (a >= 0 && b >= 0 && a < CW && b < CH && on[b][a])
                        on[b][a] = 0, todo[n++] = b * CW + a;
                }
            }
            if (n < 8)
                continue;
            /* (several that touch: one for each part of it) */
            int w = 2 * (x1 - x0 + 1), h = 2 * (y1 - y0 + 1), one = w > 102 ? w / 3 : 34, nx = (w + one / 2) / one, ny = (h + one / 2) / one;
            nx = nx < 1 ? 1 : nx, ny = ny < 1 ? 1 : ny;
            for (int k = 0; k < nx * ny && n_seen < MAX_SEEN; k++) {
                float cw = (float)w / (float)nx, ch = (float)h / (float)ny, cx = 2 * (float)x0 + cw * ((float)(k % nx) + 0.5f), cy = 2 * (float)y0 + ch * ((float)(k / nx) + 0.5f);
                int ix = (int)cx, iy = (int)cy;
                if (nx * ny > 1 && !px[iy * PW + ix])
                    continue;
                if (cx - PX < -60 || cx - PX > 316 || cy - PY < -60 || cy - PY > 250)
                    continue;
                seen[n_seen++] = (seen_){FIRE, -1, cx - PX, cy - PY, cw, ch, cw * ch * 0.6f, {1, 0.55f, 0.16f}};
            }
        }
    return 1;
}

/* The ground where the picture has (x, y). */
static void on_ground(const ct_scene *s, float x, float y, float at[3])
{
    at[0] = (float)s->camera_x + x, at[1] = ground_, at[2] = (float)s->camera_y + y + ground_;
}

static void live_step(const ct_scene *s, const s3d_view *v, float stretch, live_ *l)
{
    if (l->who < 0) {       /* from the sky: it stands over the place it will strike */
        on_ground(s, l->x, l->y + 0.3f * l->h, l->at);
        l->at[1] += 6, l->px = 1, struck = 1;
        for (int k = 0; k < 2; k++)
            if (rnd() < 0.5f)
                throw_((const float[3]){l->at[0] + 0.3f * l->w * (rnd() - 0.5f), l->at[1] + 0.4f * l->h * rnd(), l->at[2]}, 14 * rnd(), 30 + 50 * rnd(), 0.6f + 0.9f * rnd(), 0.4f + 0.6f * rnd(), ember, -40);
        if (l->w > 15)
            mark_(S3D_MARK_BURNT, (const float[3]){l->at[0], ground_, l->at[2]}, 15, 0.03f);
        return;
    }
    const ct_scene_object *o = &s->object[l->who];
    float g = s3d_ground(s, l->who), foot[3] = {(float)o->x, g, (float)o->y + g}, fy = (float)(o->y - s->camera_y);
    ground_ = g;
    float dx = (float)s->camera_x + l->x - foot[0], up = fy - l->y, near_ = 5;
    if (l->what == ORB || l->what == GLINT) {
        /* They go round: what is low is before whoever they are about, what is high behind. */
        float r = 30, in = r * r - dx * dx;
        near_ = (up < 20 ? 1.0f : up > 34 ? -1.0f : 1 - (up - 20) / 7) * (in > 0 ? sqrtf(in) : 0) * 0.8f;
    }
    if (l->what == GAS)         /* (before whoever it is about, not in the wall behind) */
        near_ = 8 + 0.35f * l->w;
    l->px = s3d_sprite_place(v, stretch, foot, dx, up, near_, l->at);
    l->at[1] = fmaxf(l->at[1], g + 1);
    if (!l->cast)
        for (int i = 0; i < 3; i++)
            struck_at[i] = struck ? struck_at[i] + 0.1f * (foot[i] - struck_at[i]) : foot[i];
    struck |= !l->cast;
    float way[3] = {0.5f + l->col[0] * 0.5f, 0.5f + l->col[1] * 0.5f, 0.5f + l->col[2] * 0.5f}, r = 0.5f * l->w, a = 6.2832f * rnd();
    const float about[3] = {l->at[0] + r * cosf(a), l->at[1] + 0.3f * l->h * (rnd() - 0.5f), l->at[2] + r * sinf(a)};
    if (l->what == GAS) {       /* it rolls, thins and sinks */
        if (rnd() < 0.10f + 0.006f * l->w) {
            mote *m = throw_(about, 4 + 5 * rnd(), 3 + 7 * rnd(), 0.20f * l->w + 3, 0.9f + 0.8f * rnd(), rnd() < 0.3f ? (const float[3]){0.42f, 0.20f, 0.07f} : (const float[3]){0.30f, 0.42f, 0.09f}, -5);
            m->is = SMOKE;
        }
        return;
    }
    if (l->what == FIRE) {
        for (float n = 0.05f + 0.0006f * l->w * l->h; n > 0; n -= 1)
            if (rnd() < n) {
                float x[3] = {l->at[0] + 0.3f * l->w * (2 * rnd() - 1), l->at[1] + 0.4f * l->h * (rnd() - 0.3f), l->at[2] + 0.3f * l->w * (2 * rnd() - 1)};
                throw_(x, 8 + 20 * rnd(), 26 + 50 * rnd(), 0.6f + 0.8f * rnd(), 0.35f + 0.7f * rnd(), ember, -34);
            }
        if (l->w > 14 && rnd() < 0.10f)
            throw_((const float[3]){l->at[0], l->at[1] + 0.5f * l->h, l->at[2]}, 6, 22 + 10 * rnd(), 0.28f * l->w + 3, 1.1f + 0.6f * rnd(), (const float[3]){0.13f, 0.11f, 0.10f}, 0)->is = SMOKE;
        if (l->w > 12)
            mark_(S3D_MARK_BURNT, (const float[3]){l->at[0], g, foot[2]}, 0.55f * l->w + 6, 0.02f);
        return;
    }
    switch (l->of) {
    case CT_SPELL_WATER:
        for (float n = l->cast ? 0.10f : 0.55f + 0.0012f * l->w * l->h; n > 0; n -= 1)
          if (rnd() < n)
            throw_(about, 12 + 26 * rnd(), 20 + 46 * rnd(), 0.7f + 1.1f * rnd(), 0.9f, sea, -190)->is = DROP;
        if (!l->cast)
            mark_(S3D_MARK_WET, (const float[3]){foot[0], foot[1], foot[2] + 5}, 40, 0.022f);
        return;
    case CT_SPELL_ICE:
        if (rnd() < 0.22f)
            throw_(about, 4 + 5 * rnd(), 4 - 8 * rnd(), 0.5f + 0.5f * rnd(), 1.2f + rnd(), pale, -7)->is = FLAKE;
        if (rnd() < 0.10f)
            throw_(about, 5, 1, 5 + 4 * rnd(), 1.0f + 0.6f * rnd(), pale, -5)->is = BREATH;
        if (!l->cast)
            mark_(S3D_MARK_FROST, foot, 24, 0.010f);
        return;
    case CT_SPELL_DARK:
        if (rnd() < 0.30f)
            throw_(about, 4, 5 + 7 * rnd(), 2.5f + 0.28f * l->w * rnd(), 0.6f + 0.5f * rnd(), (const float[3]){0.10f, 0.05f, 0.17f}, 0)->is = SHADE;
        mark_(S3D_MARK_DARK, (const float[3]){l->at[0], g, l->at[2]}, 16 + l->w, 0.05f);
        return;
    case CT_SPELL_MEND:
        for (float n = l->what == RING ? 0.6f : 0.20f + 0.0008f * l->w * l->h; n > 0; n -= 1)
            if (rnd() < n)
                throw_(about, 3 + 4 * rnd(), 10 + 16 * rnd(), 2.2f + 2.4f * rnd(), 0.6f + 0.7f * rnd(), way, 0)->is = SPARKLE;
        return;
    }
    if (l->what == GLINT && rnd() < 0.16f)
        throw_(l->at, 5 * rnd(), 3 - 9 * rnd(), 0.5f + 0.5f * rnd(), 0.5f + 0.6f * rnd(), way, -10);
    else if (l->what == RING && rnd() < 0.5f)
        throw_(about, 7, 8 * rnd(), 0.6f + 0.5f * rnd(), 0.3f + 0.3f * rnd(), way, -40);
}

void s3d_spell_gate(float x, float y, float w, float h, int black, const float col[3])
{
    shape_ *q = &shapes[black ? 0 : 1];
    if (!q->what)
        *q = (shape_){.x = x, .y = y, .w = 0.3f * w, .h = 0.3f * h, .seed = rnd()};
    q->seed = black ? -1 : q->seed;
    q->what = black ? DOME : BEAM, q->of = black ? CT_SPELL_DARK : CT_SPELL_MEND, q->black = black, q->gone = 0;
    q->x += 0.3f * (x - q->x), q->y += 0.3f * (y - q->y), q->w += 0.3f * (w - q->w), q->h += 0.3f * (h - q->h);
    memcpy(q->col, col, sizeof q->col);
}
static void shape_step(const ct_scene *s, shape_ *q)
{
    const float dt = 1.0f / 60;
    q->age += dt;
    q->amt = fminf(1, q->age / 0.10f) * (1 - fminf(1, fmaxf(0, q->gone - 0.03f) / 0.35f));
    if (q->gone > 0.4f) {
        q->what = NOTHING;
        return;
    }
    if (q->what == LASER) {     /* as high over the ground as the chest it comes from */
        if (q->gone > 0) {
            q->amt = 1 - q->gone / 0.4f;
            return;
        }
        float a[2] = {q->at[0], q->at[1]}, b[2] = {q->to[0], q->to[1]}, px = by_ >= 0 && by_ < s->n_objects ? (float)(s->object[by_].x - s->camera_x) : 128,
              py = by_ >= 0 && by_ < s->n_objects ? (float)(s->object[by_].y - s->camera_y) - 14 : 120;
        int turned = hypotf(a[0] - px, a[1] - py) > hypotf(b[0] - px, b[1] - py);
        ground_ = by_ >= 0 && by_ < s->n_objects ? s3d_ground(s, by_) : ground_;
        on_ground(s, turned ? b[0] : a[0], (turned ? b[1] : a[1]) + 14, q->at), on_ground(s, turned ? a[0] : b[0], (turned ? a[1] : b[1]) + 14, q->to);
        q->at[1] += 14, q->to[1] += 12;
        throw_(q->to, 26, 14 + 30 * rnd(), 0.6f + 0.5f * rnd(), 0.25f + 0.3f * rnd(), q->col, -90);
        return;
    }
    on_ground(s, q->x, q->what == BEAM ? q->y - 0.20f * q->w : q->y, q->at);
    if (q->what == NIGHT) {     /* about whom it is: it hangs over that place */
        float least = 1e9f;
        for (int k = 0; k < s->n_objects && k < 11; k++) {
            float d = fabsf((float)(s->object[k].x - s->camera_x) - 128) + fabsf((float)(s->object[k].y - s->camera_y) - 90), g = s3d_ground(s, k);
            if (k != by_ && (k > 2) != (by_ > 2) && !s->object[k].fx && s->object[k].n_pieces && d < least)
                least = d, q->at[0] = (float)s->object[k].x, q->at[1] = g, q->at[2] = (float)s->object[k].y + g;
        }
        ground_ = q->at[1];
    }
    memcpy(struck_at, q->at, sizeof struck_at), struck = 1;
    if (q->what == DOME && q->black) {     /* (scene3d.frag draws it: all behind it goes black) */
        int at = 0;
        for (int k = 0; k < MAX_MARKS; k++)
            at = marks[k].is == S3D_MARK_HOLE ? k : marks[at].is != S3D_MARK_HOLE && marks[k].amt < marks[at].amt ? k : at;
        marks[at] = (s3d_mark){.is = S3D_MARK_HOLE, .x = q->at[0], .y = q->at[1], .z = q->at[2], .r = 0.5f * q->w, .amt = q->amt, .seed = q->seed};
        mark_life[at] = 0;
    }
    if (q->gone > 0)
        return;
    float R = 0.5f * q->w, a = 6.2832f * rnd(), e = rnd();
    const float rim[3] = {q->at[0] + R * cosf(a), q->at[1] + 2, q->at[2] + R * sinf(a)};
    const float up[3] = {q->at[0] + R * sqrtf(e) * cosf(a), q->at[1] + 3 + 20 * rnd(), q->at[2] + R * sqrtf(e) * sinf(a)};
    int of = element(q->of, q->col);
    if (of == CT_SPELL_DARK && q->black) {
        if (q->what == NIGHT)
            mark_(S3D_MARK_DARK, q->at, 80, 0.06f);
        /* (the last light about it, drawn in) */
        float way = 2 * R * (0.9f + 0.5f * rnd()) + 20, up_ = 0.9f * rnd();
        if (rnd() < 0.55f) {
            mote *m = throw_((const float[3]){q->at[0] + way * cosf(a), q->at[1] + 3 + way * up_ * 0.6f, q->at[2] + way * sinf(a)}, 0, 0, 0.5f + 0.5f * rnd(), 0.9f, (const float[3]){0.55f, 0.50f, 0.80f}, 0);
            m->is = FLAKE;
            for (int i = 0; i < 3; i++)
                m->v[i] = 2.0f * (q->at[i] + (i == 1 ? 8 : 0) - m->x[i]);
        }
    } else if (of == CT_SPELL_DARK) {
        mark_(S3D_MARK_DARK, q->at, 1.5f * R, 0.06f);
        throw_((const float[3]){q->at[0] + 1.25f * R * cosf(a), q->at[1] + 4 + 0.7f * R * rnd(), q->at[2] + 1.25f * R * sinf(a)}, 0, 4, 4 + 0.12f * R, 0.9f, (const float[3]){0.07f, 0.035f, 0.13f}, 0)->is = SHADE;
        mote *m = &motes[(next_mote + MAX_MOTES - 1) % MAX_MOTES];
        m->v[0] = -0.9f * R * cosf(a), m->v[2] = -0.9f * R * sinf(a);       /* (it draws in what is about it) */
    } else if (of == CT_SPELL_FIRE) {
        mark_(S3D_MARK_BURNT, q->at, R, 0.03f);
        throw_(rim, 20, 30 + 40 * rnd(), 0.8f + 0.8f * rnd(), 0.4f + 0.6f * rnd(), ember, -50);
    } else if (of == CT_SPELL_MEND)
        throw_(up, 2, 16 + 18 * rnd(), 2.4f + 2.6f * rnd(), 0.9f + 0.6f * rnd(), (const float[3]){0.5f + 0.5f * q->col[0], 0.5f + 0.5f * q->col[1], 0.5f + 0.5f * q->col[2]}, 0)->is = SPARKLE;
    else if (of == CT_SPELL_BOLT)
        throw_(rim, 10, 24 + 40 * rnd(), 0.7f + 0.6f * rnd(), 0.3f + 0.4f * rnd(), q->col, -60);
}

/* A mass of something, no clean figure: water that comes down, mist that rolls. */
static void cloud_step(const ct_scene *s, const s3d_view *v, float stretch)
{
    if (!n_spots)
        return;
    int near_ = -1;
    float least = 1e9f, mx = 0, my = 0;
    for (int k = 0; k < n_spots; k++)
        mx += spots[k][0] / (float)n_spots, my += spots[k][1] / (float)n_spots;
    for (int k = 0; k < s->n_objects && k < 11; k++) {
        float d = fabsf((float)(s->object[k].x - s->camera_x) - mx) + 0.3f * fabsf((float)(s->object[k].y - s->camera_y) - my);
        if (k != by_ && (k > 2) != (by_ > 2) && !s->object[k].fx && s->object[k].n_pieces && d < least)
            least = d, near_ = k;
    }
    if (near_ < 0)
        return;
    const ct_scene_object *o = &s->object[near_];
    float g = s3d_ground(s, near_), foot[3] = {(float)o->x, g, (float)o->y + g}, fy = (float)(o->y - s->camera_y);
    ground_ = g, struck = 1;
    memcpy(struck_at, foot, sizeof foot);
    for (int k = 0; k < n_spots; k += 1 + (int)(rnd() * (spots_of & CT_SPELL_DARK ? 34 : 9))) {
        float at[3], deep = 90 * (rnd() - 0.5f), up = fy - spots[k][1];
        s3d_sprite_place(v, stretch, foot, (float)s->camera_x + spots[k][0] - foot[0], fmaxf(up, 2), up < 4 ? -up : deep, at);
        at[1] = fmaxf(at[1], g + 2);
        if (spots_of & CT_SPELL_WATER) {
            throw_(at, 8 * rnd(), -40 - 90 * rnd(), 1.6f + 3.6f * rnd() * rnd(), 0.7f, sea, -240)->is = DROP;
            mark_(S3D_MARK_WET, (const float[3]){at[0], g, at[2]}, 34, 0.010f);
        } else if (spots_of & CT_SPELL_ICE)
            throw_(at, 20, 5, 7 + 7 * rnd(), 0.7f + 0.5f * rnd(), pale, 0)->is = BREATH;
        else {
            throw_(at, 10, 4, 9 + 10 * rnd(), 0.6f + 0.5f * rnd(), (const float[3]){0.065f, 0.035f, 0.12f}, 0)->is = SHADE;
            mark_(S3D_MARK_DARK, (const float[3]){at[0], g, at[2]}, 46, 0.03f);
        }
    }
}

static void mote_step(mote *q)
{
    const float dt = 1.0f / 60;
    q->t += dt, q->v[1] += q->pull * dt;
    float drag = q->is == DROP ? 0.995f : q->is == SMOKE || q->is == BREATH || q->is == SHADE ? 0.965f : 0.975f;
    for (int i = 0; i < 3; i++)
        q->x[i] += q->v[i] * dt, q->v[i] *= drag;
    if (q->is == FLAKE || q->is == SPARKLE)
        q->x[0] += 6 * dt * sinf(3.1f * clock_ + 20 * q->seed), q->x[2] += 5 * dt * cosf(2.7f * clock_ + 31 * q->seed);
    if (q->is == RIPPLE || q->x[1] >= ground_ + 0.6f || q->v[1] >= 0)
        return;
    q->x[1] = ground_ + 0.6f;
    if (q->is == DROP) {        /* it bursts: a ring, and smaller drops */
        float x[3] = {q->x[0], q->x[1], q->x[2]}, big = q->size;
        q->life = 0;
        mark_(S3D_MARK_WET, x, 12 + 3 * big, 0.010f);
        if (rnd() < 0.5f)
            throw_(x, 0, 0, 2.5f + 2.6f * big, 0.45f, sea, 0)->is = RIPPLE;
        for (int k = 0; k < 3 && big > 1.5f; k++)
            throw_(x, 18 + 22 * rnd(), 30 + 34 * rnd(), 0.5f + 0.25f * big * rnd(), 0.8f, sea, -190)->is = DROP;
    } else
        q->v[1] *= q->is == SPARK ? -0.3f : 0;
}

void s3d_spell_step(const ct_scene *s, const s3d_view *v, float stretch)
{
    const float dt = 1.0f / 60;
    clock_ = fmodf(clock_ + dt, 3600.0f);
    if (s->map_id != map_) {
        map_ = s->map_id;
        memset(live, 0, sizeof live), memset(motes, 0, sizeof motes), memset(marks, 0, sizeof marks), memset(shapes, 0, sizeof shapes);
    }
    static float rest;
    if (s->battle && s->spell_by != 0xFF) {
        if (rest > 0.1f || by_ != s->spell_by || last_of != s->spell)
            struck = 0;
        of_ = last_of = s->spell, by_ = s->spell_by, rest = 0;
    } else if ((rest += dt) > 0.5f)     /* (what it has left fades on its own) */
        of_ = 0, by_ = -1;
    if (!s->battle)
        memset(live, 0, sizeof live);
    if (!s->battle && !s->spell)
        memset(shapes, 0, sizeof shapes);
    for (int k = 0; k < MAX_SHAPES && !s->battle; k++)   /* (gates: s3d_spell_gate) */
        shapes[k].gone += shapes[k].what ? dt : 0;
    for (int k = 0; k < MAX_LIVE; k++)
        if (live[k].what)
            live[k].gone += dt, live[k].age += dt;
    /* Each picture is the one that was nearest to it, or a new one. */
    for (int j = 0; j < n_seen; j++) {
        seen_ *q = &seen[j];
        int best = -1, free_ = -1, of = element(of_, q->col), cast = 0;
        if (by_ >= 0 && by_ < s->n_objects && !struck) {
            const ct_scene_object *o = &s->object[by_];
            cast = fabsf((float)(o->x - s->camera_x) - q->x) < 48 && fabsf((float)(o->y - s->camera_y) - 16 - q->y) < 44;
        }
        if (of && of != CT_SPELL_FIRE && of != CT_SPELL_BOLT && q->what == FIRE)     /* (nothing burns but fire) */
            q->what = of == CT_SPELL_MEND && q->w < 20 ? GLINT : ORB;
        float least = q->what == FIRE ? 30 : q->what == GLINT ? 9 : 20;
        for (int k = 0; k < MAX_LIVE; k++) {
            live_ *l = &live[k];
            if (!l->what) {
                free_ = free_ < 0 ? k : free_;
                continue;
            }
            float d = hypotf(l->x - q->x, l->y - q->y);
            if (l->what == q->what && l->gone > 0 && d < least)
                least = d, best = k;
        }
        if (best < 0) {
            if (free_ < 0)
                continue;
            best = free_;
            live[best] = (live_){.what = q->what, .of = of, .cast = cast, .x = q->x, .y = q->y, .w = q->w, .h = q->h, .col = {q->col[0], q->col[1], q->col[2]}, .seed = rnd()};
            live[best].w *= q->what == FIRE ? 0.5f : 1;
        }
        live_ *l = &live[best];
        float e = q->what == RING ? 0.45f : 0.35f;
        l->gone = 0, l->who = q->who, l->of = of, l->cast &= cast;
        l->x += e * (q->x - l->x), l->y += e * (q->y - l->y), l->w += e * (q->w - l->w), l->h += e * (q->h - l->h);
        for (int i = 0; i < 3; i++)
            l->col[i] += 0.25f * (q->col[i] - l->col[i]);
    }
    dark_now = 0;
    for (int k = 0; k < MAX_LIVE; k++) {
        live_ *l = &live[k];
        if (!l->what)
            continue;
        float stay = l->what == FIRE ? 0.30f : l->what == GLINT ? 0.22f : 0.14f;
        l->amt = fminf(1, l->age / 0.06f) * (1 - fminf(1, fmaxf(0, l->gone - 0.03f) / stay));
        if (l->gone > stay + 0.03f)
            l->what = NOTHING;
        else if (l->gone <= 0 && l->who < s->n_objects)
            live_step(s, v, stretch, l);
        if (l->what && l->of == CT_SPELL_DARK)
            dark_now = fmaxf(dark_now, 0.45f * l->amt);
    }
    for (int k = 0; k < MAX_SHAPES; k++)
        if (shapes[k].what) {
            shape_step(s, &shapes[k]);
            if (shapes[k].what && element(shapes[k].of, shapes[k].col) == CT_SPELL_DARK)
                dark_now = fmaxf(dark_now, (shapes[k].black && shapes[k].what == DOME ? 0.3f : 1.0f) * shapes[k].amt);
        }
    cloud_step(s, v, stretch);
    /* The ring: fire on the ground, or a shell of light that runs out. */
    hole_on = fmaxf(0, hole_on - 6 * dt);
    if (hole_on > 0.3f) {
        float x[3];
        on_ground(s, hole_[0], hole_[1], x);
        hole_[3] = x[0], hole_[4] = x[2];
    }
    if (hole_on > 0.3f && of_ & CT_SPELL_MEND) {
        float a = 6.2832f * rnd(), r = hole_[2] * sqrtf(rnd());
        throw_((const float[3]){hole_[3] + r * cosf(a), ground_ + 2 + 30 * rnd(), hole_[4] + 0.8f * r * sinf(a)}, 2, 12 + 16 * rnd(), 2.4f + 2.6f * rnd(), 1 + 0.6f * rnd(), pale, 0)->is = SPARKLE;
    }
    if (hole_on > 0.3f && of_ & CT_SPELL_FIRE) {
        for (int k = 0; k < 9; k++) {
            float a = 6.2832f * rnd(), x[3];
            on_ground(s, hole_[0], hole_[1], x);
            x[0] += hole_[2] * cosf(a), x[1] += 1, x[2] += 0.8f * hole_[2] * sinf(a);
            mote *m = throw_(x, 3, 10 + 26 * rnd(), 5 + 6 * rnd(), 0.30f + 0.25f * rnd(), ember, 0);
            m->is = FLAME;
            if (k < 3)
                throw_(x, 10, 40 + 50 * rnd(), 0.7f + 0.8f * rnd(), 0.5f + 0.5f * rnd(), ember, -40);
        }
    }
    /* A mountain of ice over them all: it stands on the ground, round the struck. */
    if (berg_) {
        float mid[3] = {0, ground_, 0}, n = 0;
        for (int k = 0; k < s->n_objects && k < 11; k++)
            if ((k > 2) != (by_ > 2) && !s->object[k].fx && s->object[k].n_pieces && abs(s->object[k].x - s->camera_x - 128) < 128 && abs(s->object[k].y - s->camera_y - 90) < 100)
                mid[0] += (float)s->object[k].x, mid[1] = s3d_ground(s, k), mid[2] += (float)s->object[k].y, n++;
        if (n > 0) {
            mid[0] /= n, mid[2] = mid[2] / n + mid[1];
            ground_ = mid[1];
            s3d_ice_field(s, mid);
            memcpy(struck_at, mid, sizeof struck_at), struck = 1;
            mark_(S3D_MARK_FROST, mid, 110, 0.05f);
            float a = 6.2832f * rnd(), r = 90 * sqrtf(rnd());
            throw_((const float[3]){mid[0] + r * cosf(a), mid[1] + 3, mid[2] + 0.7f * r * sinf(a)}, 14, 1, 9 + 8 * rnd(), 1.4f + 0.8f * rnd(), pale, -4)->is = BREATH;
            throw_((const float[3]){mid[0] + r * cosf(a), mid[1] + 50 * rnd(), mid[2] + 0.7f * r * sinf(a)}, 8, 4 - 10 * rnd(), 0.5f + 0.6f * rnd(), 1.6f + rnd(), pale, -6)->is = FLAKE;
        }
        berg_ = 0;
    }
    if (n_spots && spots_of & CT_SPELL_DARK)
        dark_now = fmaxf(dark_now, 0.8f);
    /* Ice that grows about one of them (scene3d_ice.c): the cold that comes off it. */
    if (s->ice && struck_at[0] > 0 && rnd() < 0.35f) {
        float a = 6.2832f * rnd(), x[3] = {struck_at[0] + 20 * cosf(a), struck_at[1] + 3 + 30 * rnd() * rnd(), struck_at[2] + 16 * sinf(a)};
        throw_(x, 9, -2, 7 + 6 * rnd(), 1.2f + 0.8f * rnd(), pale, -4)->is = BREATH;
        throw_(x, 6, 6 - 10 * rnd(), 0.5f + 0.5f * rnd(), 1.4f + rnd(), pale, -7)->is = FLAKE;
        mark_(S3D_MARK_FROST, struck_at, 34, 0.03f);
    }
    for (int k = 0; k < MAX_MOTES; k++)
        if (motes[k].t < motes[k].life)
            mote_step(&motes[k]);
    /* What is on the ground goes: water dries from its rim in, frost melts. */
    for (int k = 0; k < MAX_MARKS; k++) {
        s3d_mark *q = &marks[k];
        if (q->amt <= 0 || (mark_life[k] -= dt) > 0)
            continue;
        q->amt -= dt / (q->is == S3D_MARK_WET ? 4.5f : q->is == S3D_MARK_FROST ? 2.8f : q->is == S3D_MARK_DARK ? 0.5f : 6.0f);
    }
}
float s3d_spell_dark(void) { return dark_now; }
float s3d_spell_hides(const s3d_view *v, const float x[3])
{
    for (int k = 0; k < MAX_MARKS; k++) {
        const s3d_mark *q = &marks[k];
        if (q->is != S3D_MARK_HOLE || q->amt < 0.01f)
            continue;
        float c[3] = {q->x - v->eye[0], q->y - v->eye[1], q->z - v->eye[2]}, r[3], l = 0, s = 0, d = 0;
        for (int i = 0; i < 3; i++)
            r[i] = x[i] - v->eye[i], l += r[i] * r[i], s += r[i] * c[i];
        s = s / l > 1 ? 1 : s / l;
        for (int i = 0; i < 3; i++)
            d += (c[i] - s * r[i]) * (c[i] - s * r[i]);
        d = (sqrtf(d) - q->r) / 30;
        return 1 - q->amt * (d <= 0 ? 1 : expf(-d));
    }
    return 1;
}
const s3d_mark *s3d_spell_marks(int *n) { *n = MAX_MARKS; return marks; }

int s3d_spell_light(int k, float at[3], float col[3], float *amt, float *reach)
{
    /* The fires, the balls, the rings and the great lights each; all the glints together.
       The dark takes light; water has none once it is water. */
    float sum[3] = {0}, tint[3] = {0}, n = 0;
    if (hole_on > 0.05f && map_ && !k--) {
        memcpy(col, hole_col, 3 * sizeof *col);
        at[0] = hole_[3], at[1] = ground_ + 14, at[2] = hole_[4];       /* (from its very middle) */
        *amt = 0.55f * hole_on, *reach = 240;
        return 1;
    }
    for (int j = 0; j < MAX_SHAPES; j++) {
        const shape_ *q = &shapes[j];
        if (q->what == NIGHT && q->age > 0.75f && q->amt > 0.02f) {      /* (only the core in it shines) */
            if (k--)
                continue;
            at[0] = q->at[0], at[1] = q->at[1] + 0.31f * fminf(q->w, 168) - 4, at[2] = q->at[2] + 16;
            col[0] = 0.42f, col[1] = 0.68f, col[2] = 1;
            *amt = 0.55f * q->amt * fminf(1, (q->age - 0.7f) / 0.6f) * (0.86f + 0.14f * sinf(9 * clock_)), *reach = 170;
            return 1;
        }
        if (!q->what || q->amt < 0.02f || q->of & (CT_SPELL_DARK | CT_SPELL_WATER) || k--)
            continue;
        memcpy(col, q->col, 3 * sizeof *col);
        if (q->what == LASER) {     /* (from the middle of it) */
            for (int i = 0; i < 3; i++)
                at[i] = 0.5f * (q->at[i] + q->to[i]);
            *amt = 0.7f * q->amt, *reach = 60 + 0.6f * q->w;
            return 1;
        }
        at[0] = q->at[0], at[1] = q->at[1] + (q->what == BEAM ? 20 : 9), at[2] = q->at[2];
        *amt = 0.85f * q->amt, *reach = 70 + 0.9f * q->w;
        return 1;
    }
    for (int j = 0; j < MAX_LIVE; j++) {
        const live_ *l = &live[j];
        if (!l->what || l->amt < 0.02f || l->of == CT_SPELL_DARK || (l->of == CT_SPELL_WATER && !l->cast))
            continue;
        if (l->what == GLINT) {
            for (int i = 0; i < 3; i++)
                sum[i] += l->amt * l->at[i], tint[i] += l->amt * l->col[i];
            n += l->amt;
            continue;
        }
        if (k--)
            continue;
        float big = sqrtf(l->w * l->h), most = fmaxf(l->col[0], fmaxf(l->col[1], fmaxf(l->col[2], 0.05f)));
        for (int i = 0; i < 3; i++)
            at[i] = l->at[i], col[i] = l->what == FIRE ? (const float[3]){1, 0.56f, 0.20f}[i] : l->col[i] / most;
        float beat = l->what == FIRE ? 0.86f + 0.09f * sinf(23 * clock_ + 9 * l->seed) + 0.05f * sinf(41 * clock_) : 1;
        *amt = l->amt * beat * (l->what == FIRE ? 0.38f + 0.013f * big : 0.28f + 0.008f * big) * (l->of == CT_SPELL_ICE || l->of == CT_SPELL_WATER ? 0.5f : 1);
        *amt = fminf(*amt, 1.0f);
        *reach = (l->what == FIRE ? 95 : 60) + 1.8f * fminf(big, 60);
        return 1;
    }
    if (n < 0.05f || k)
        return 0;
    float most = fmaxf(tint[0], fmaxf(tint[1], tint[2])) + 0.01f;
    for (int i = 0; i < 3; i++)
        at[i] = sum[i] / n, col[i] = tint[i] / most;
    *amt = fminf(0.14f + 0.04f * n, 0.5f), *reach = 85;
    return 1;
}

/* ---- drawing ---- */
static void spot(const s3d_view *v, int kind, const float x[3], float r, float amt, float seed, const float *col)
{
    static const signed char q[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    if (n_tris + 2 > MAX_TRIS || amt < 0.01f)
        return;
    for (int k = 0; k < 6; k++) {
        float a = q[k][0], b = q[k][1];
        out_[3 * n_tris + k] = (s3d_drop){x[0] + r * (a * v->right[0] + b * v->up[0]), x[1] + r * (a * v->right[1] + b * v->up[1]),
                                          x[2] + r * (a * v->right[2] + b * v->up[2]), a, b, amt, r, seed, (float)kind, col[0], col[1], col[2]};
    }
    n_tris += 2;
}
/* A loop of light in space: about x, r wide, turned so far out of the level. */
static void loop_(const s3d_view *v, const float x[3], float r, float thick, float tilt, float spin, float amt, float seed, const float *col)
{
    enum { N = 48 };
    float p[N + 1][3], s[N + 1][3];
    for (int k = 0; k <= N; k++) {
        float a = 6.28319f * (float)(k % N) / N, c = cosf(a), d = sinf(a), w = 1 + 0.05f * sinf(3 * a + 9 * clock_ + 20 * seed);
        float q[3] = {r * w * c, r * w * d * sinf(tilt), r * w * d * cosf(tilt)};
        p[k][0] = x[0] + q[0] * cosf(spin) + q[2] * sinf(spin), p[k][1] = fmaxf(x[1] + q[1], ground_ + 1), p[k][2] = x[2] - q[0] * sinf(spin) + q[2] * cosf(spin);
    }
    for (int k = 0; k <= N; k++) {
        const float *a = p[(k + N - 1) % N], *b = p[(k + 1) % N];
        float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, *o = s[k];
        o[0] = d[1] * v->fwd[2] - d[2] * v->fwd[1], o[1] = d[2] * v->fwd[0] - d[0] * v->fwd[2], o[2] = d[0] * v->fwd[1] - d[1] * v->fwd[0];
        float l = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) + 1e-4f;
        for (int i = 0; i < 3; i++)
            o[i] /= l;
    }
    for (int k = 0; k < N && n_tris + 2 <= MAX_TRIS; k++) {
        static const signed char q[6][2] = {{0, -1}, {0, 1}, {1, -1}, {1, -1}, {0, 1}, {1, 1}};
        for (int c = 0; c < 6; c++) {
            int e = k + q[c][0];
            float u = q[c][1];
            out_[3 * n_tris + c] = (s3d_drop){p[e][0] + thick * u * s[e][0], p[e][1] + thick * u * s[e][1], p[e][2] + thick * u * s[e][2],
                                              u, (float)e / N, amt, thick, seed, K_RIBBON, col[0], col[1], col[2]};
        }
        n_tris += 2;
    }
}

/* A straight one from a to b. */
static void beam_(const s3d_view *v, const float a[3], const float b[3], float thick, float amt, float seed, const float *col)
{
    static const signed char q[6][2] = {{0, -1}, {0, 1}, {1, -1}, {1, -1}, {0, 1}, {1, 1}};
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, o[3] = {d[1] * v->fwd[2] - d[2] * v->fwd[1], d[2] * v->fwd[0] - d[0] * v->fwd[2], d[0] * v->fwd[1] - d[1] * v->fwd[0]};
    float l = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) + 1e-4f;
    if (n_tris + 2 > MAX_TRIS)
        return;
    for (int c = 0; c < 6; c++) {
        const float *p = q[c][0] ? b : a, u = q[c][1];
        out_[3 * n_tris + c] = (s3d_drop){p[0] + thick * u * o[0] / l, p[1] + thick * u * o[1] / l, p[2] + thick * u * o[2] / l,
                                          u, (float)q[c][0], amt, thick, seed, K_RIBBON, col[0], col[1], col[2]};
    }
    n_tris += 2;
}

/* Flat on the ground. */
static void ring_(const float x[3], float r, float amt, const float *col)
{
    static const signed char q[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    if (n_tris + 2 > MAX_TRIS || amt < 0.01f)
        return;
    for (int k = 0; k < 6; k++)
        out_[3 * n_tris + k] = (s3d_drop){x[0] + r * q[k][0], x[1] + 0.3f, x[2] + r * q[k][1], q[k][0], q[k][1], amt, r, 0, K_RING, col[0], col[1], col[2]};
    n_tris += 2;
}
/* A crystal, eight glassy faces; it turns. */
static void gem_(const float x[3], float r, float amt, float seed)
{
    float t = 1.3f * clock_ + 20 * seed, p[6][3];
    for (int k = 0; k < 4; k++) {
        float a = t + 1.5708f * (float)k;
        p[k][0] = x[0] + 0.55f * r * cosf(a), p[k][1] = x[1] + 0.12f * r * sinf(a + 2), p[k][2] = x[2] + 0.55f * r * sinf(a);
    }
    for (int i = 0; i < 3; i++)
        p[4][i] = p[5][i] = x[i];
    p[4][1] += r, p[5][1] -= 0.8f * r;
    for (int k = 0; k < 8 && n_tris < MAX_TRIS; k++, n_tris++) {
        const float *c[3] = {p[k & 3], p[(k + 1) & 3], p[4 + (k >> 2)]};
        for (int i = 0; i < 3; i++)
            out_[3 * n_tris + i] = (s3d_drop){c[i][0], c[i][1], c[i][2], i == 0, i == 1, amt, 7, seed, K_FACET, 1, 1, 1};
    }
}
/* Water that winds about something on its way up, as thick as it is wide. */
static void stream_(const s3d_view *v, const float x[3], float r, float low, float high, float thick, float spin, float amt, float seed)
{
    enum { N = 40 };
    float p[N + 1][3];
    for (int k = 0; k <= N; k++) {
        float u = (float)k / N, a = spin + 7.5f * u, w = r * (1 + 0.12f * sinf(9 * u + 5 * clock_ + 20 * seed));
        p[k][0] = x[0] + w * cosf(a), p[k][1] = low + (high - low) * u, p[k][2] = x[2] + w * sinf(a);
    }
    for (int k = 0; k < N && n_tris + 2 <= MAX_TRIS; k++) {
        static const signed char q[6][2] = {{0, -1}, {0, 1}, {1, -1}, {1, -1}, {0, 1}, {1, 1}};
        for (int c = 0; c < 6; c++) {
            int e = k + q[c][0], a = e ? e - 1 : 0, b = e < N ? e + 1 : N;
            float d[3] = {p[b][0] - p[a][0], p[b][1] - p[a][1], p[b][2] - p[a][2]}, u = q[c][1], f = (float)e / N, h = thick * sinf(3.1416f * (0.04f + 0.92f * f));
            float o[3] = {d[1] * v->fwd[2] - d[2] * v->fwd[1], d[2] * v->fwd[0] - d[0] * v->fwd[2], d[0] * v->fwd[1] - d[1] * v->fwd[0]};
            float l = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) + 1e-4f;
            out_[3 * n_tris + c] = (s3d_drop){p[e][0] + h * u * o[0] / l, p[e][1] + h * u * o[1] / l, p[e][2] + h * u * o[2] / l,
                                              u, f, amt, thick, seed, K_STREAM, sea[0], sea[1], sea[2]};
        }
        n_tris += 2;
    }
}

static float glints_;   /* how bright each is: less where there are many */
/* A solid of four faces, r wide, about x: turned by time. */
static void solid_(const s3d_view *v, const float x[3], float r, float t, float amt, float white)
{
    static const float c[4][3] = {{0, 1, 0}, {0.943f, -0.333f, 0}, {-0.471f, -0.333f, 0.816f}, {-0.471f, -0.333f, -0.816f}};
    static const signed char f[4][3] = {{0, 2, 1}, {0, 3, 2}, {0, 1, 3}, {1, 2, 3}};
    float p[4][3], ca = cosf(t), sa = sinf(t), cb = cosf(0.63f * t + 0.8f), sb = sinf(0.63f * t + 0.8f);
    for (int k = 0; k < 4; k++) {
        float a = c[k][0] * ca - c[k][1] * sa, b = c[k][0] * sa + c[k][1] * ca, d = c[k][2];
        p[k][0] = x[0] + r * (a * cb + d * sb), p[k][1] = x[1] + r * b, p[k][2] = x[2] + r * (d * cb - a * sb);
    }
    for (int k = 0; k < 4 && n_tris < MAX_TRIS; k++) {
        const float *a = p[f[k][0]], *b = p[f[k][1]], *d = p[f[k][2]];
        float n[3], m = 0, in = 0;
        for (int i = 0; i < 3; i++) {
            int j = (i + 1) % 3, l = (i + 2) % 3;
            n[i] = (b[j] - a[j]) * (d[l] - a[l]) - (b[l] - a[l]) * (d[j] - a[j]);
        }
        for (int i = 0; i < 3; i++)
            m += n[i] * (v->eye[i] - a[i]), in += n[i] * (a[i] - x[i]);
        if (m * in <= 0)     /* (its far side) */
            continue;
        for (int i = 0; i < 3; i++) {
            const float *q = p[f[k][i]];
            out_[3 * n_tris + i] = (s3d_drop){q[0], q[1], q[2], i == 0, i == 1, amt, 7, 0, 64, white, white, white};
        }
        n_tris++;
    }
}

/* Small suns round x, each on a path of its own leaning its own way: those
   beyond it just now, or those on this side. */
static void suns_(const s3d_view *v, const float x[3], float r, float amt, int near_)
{
    static const float ink[5][3] = {{1, 0.56f, 0.22f}, {0.50f, 0.72f, 1}, {1, 0.32f, 0.18f}, {1, 0.88f, 0.58f}, {0.74f, 0.52f, 1}};
    for (int j = 0; j < 9; j++) {
        float f = (float)j, e = r * (0.36f + 0.022f * f), lean = 0.35f + 0.9f * sinf(2.4f * f), node = 2.39996f * f, pace = 2.1f - 0.13f * f;
        for (int k = 0; k < 7; k++) {       /* (it, and the light it trails) */
            float a = pace * clock_ + 1.7f * f - 0.075f * (float)k, c = e * cosf(a), d = e * sinf(a) * cosf(lean), at[3];
            at[0] = c * cosf(node) + d * sinf(node), at[1] = e * sinf(a) * sinf(lean), at[2] = d * cosf(node) - c * sinf(node);
            if ((at[0] * v->fwd[0] + at[1] * v->fwd[1] + at[2] * v->fwd[2] < 0) != near_)
                continue;
            for (int i = 0; i < 3; i++)
                at[i] += x[i];
            if (k)
                spot(v, K_HALO, at, 2.6f - 0.25f * (float)k, 0.55f * amt * (1 - (float)k / 7), 0.1f * f, ink[j % 5]);
            else
                spot(v, 65, at, 2.6f + 1.3f * (float)(j * 3 % 4) / 3, amt, 0.19f * f, ink[j % 5]), spot(v, K_HALO, at, 7, 0.34f * amt, 0.1f * f, ink[j % 5]);
        }
    }
}

static void live_draw(const s3d_view *v, const live_ *l)
{
    float a = l->amt, big = fmaxf(l->w, l->h);
    int of = l->what == FIRE ? CT_SPELL_FIRE : l->of;
    if (l->what == GAS) {       /* puffs about one middle, each turning its own way, rust outside and green within */
        int many = l->w > 30 ? 7 : l->w > 16 ? 4 : 2;
        for (int k = 0; k < 2 * many; k++) {
            int in = k >= many;
            float t = 0.7f * clock_ * (k & 1 ? 1 : -1) + 2.4f * (float)k + 6.28f * l->seed, r = (in ? 0.20f : 0.30f) * l->w;
            const float x[3] = {l->at[0] + r * cosf(t), l->at[1] + 0.26f * l->h * sinf(1.7f * t + (float)k), l->at[2] + r * sinf(t)};
            spot(v, K_SMOKE, x, (in ? 0.40f : 0.50f) * big, (in ? 1.0f : 0.85f) * a, l->seed + 0.13f * (float)k, in ? (const float[3]){0.34f, 0.52f, 0.10f} : (const float[3]){0.44f, 0.22f, 0.08f});
        }
        return;
    }
    if (of == CT_SPELL_WATER && !(l->cast && l->what == GLINT)) {
        if (l->what == RING) {
            float low = fmaxf(ground_ + 1, l->at[1] - 0.6f * l->h), high = l->at[1] + 0.65f * l->h;
            for (int k = 0; k < 3; k++)
                stream_(v, l->at, 0.48f * l->w, low, high, 3.4f, 4.6f * clock_ + 2.0944f * (float)k, a, l->seed);
        } else
            spot(v, K_WATER, l->at, 0.52f * fminf(big, 22), a, l->seed, sea);
        return;
    }
    if (of == CT_SPELL_ICE && l->what != RING) {
        if (big > 5)
            gem_(l->at, 0.62f * big, a, l->seed);
        else
            spot(v, K_GLINT, l->at, 0.8f * big + 2, 0.8f * a, l->seed, pale);
        return;
    }
    if (of == CT_SPELL_DARK) {
        if (l->what == RING)
            loop_(v, l->at, 0.5f * l->w, 2.0f, 0.3f, 2 * clock_, 0.35f * a, l->seed, (const float[3]){0.35f, 0.16f, 0.60f});
        else
            spot(v, K_DARK, l->at, 0.5f * big + 1.5f, a, l->seed, l->col);
        return;
    }
    if (l->what == FIRE) {      /* as deep as it is wide; seed: how stout, in its whole part */
        float tall = 0.62f * l->h + 9, stout = fminf(0.95f, (0.46f * l->w + 4) / tall), x[3] = {l->at[0], l->at[1] + 0.20f * l->h, l->at[2]};
        spot(v, K_FIRE, x, tall, a, floorf(stout * 100) + 0.98f * l->seed, l->col);
        spot(v, K_HALO, x, 1.6f * tall, 0.07f * a, l->seed, (const float[3]){1, 0.50f, 0.16f});
    } else if (l->what == GLINT || (of == CT_SPELL_MEND && l->what == ORB)) {
        float beat = (0.72f + 0.28f * sinf(17 * clock_ + 40 * l->seed)) * (of == CT_SPELL_MEND ? glints_ : 1), b = fminf(big, of == CT_SPELL_MEND ? 13 : 20);
        spot(v, K_GLINT, l->at, 0.9f * b + 3, a * beat, l->seed, l->col);
        spot(v, K_HALO, l->at, 1.5f * b + 4, (of == CT_SPELL_MEND ? 0.22f : 0.16f) * a * beat, l->seed, l->col);
    } else if (l->what == ORB) {
        spot(v, K_HALO, l->at, 1.3f * big, 0.12f * a, l->seed, l->col);
        spot(v, K_ORB, l->at, 0.58f * big, a, l->seed, l->col);
    } else if (l->what == RING) {
        float r = 0.5f * l->w, t = 2.6f * clock_ + 6.28f * l->seed, tilt = l->h > 0.8f * l->w ? 0.62f : 0.25f;
        loop_(v, l->at, r, 2.6f, tilt, t, a, l->seed, l->col);
        loop_(v, l->at, 0.94f * r, 1.5f, -0.7f * tilt, -1.3f * t, 0.6f * a, l->seed + 0.3f, l->col);
    }
}

static void mote_draw(const s3d_view *v, const mote *q)
{
    float u = q->t / q->life, in = fminf(1, q->t / 0.15f);
    switch (q->is) {
    case SPARKLE:
        spot(v, K_GLINT, q->x, q->size, in * (1 - u) * (0.55f + 0.45f * sinf(21 * clock_ + 50 * q->seed)), q->seed, q->col);
        break;
    case DROP:
        spot(v, K_WATER, q->x, q->size, 1 - u * u * u, q->seed, q->col);
        break;
    case FLAME:
        spot(v, K_FIRE, (const float[3]){q->x[0], q->x[1] + 0.7f * q->size, q->x[2]}, 1.5f * q->size, in * (1 - u * u), 62 + 0.98f * q->seed, q->col);
        break;
    case RIPPLE:
        ring_(q->x, q->size * (0.25f + 0.85f * u), 0.55f * (1 - u), (const float[3]){0.55f, 0.72f, 0.82f});
        break;
    case FLAKE:
        spot(v, K_SPARK, q->x, 1.3f * q->size, 0.7f * in * (1 - u), q->seed, q->col);
        break;
    case BREATH: case SMOKE: case SHADE:
        spot(v, K_SMOKE, q->x, q->size * (0.7f + 0.9f * u), (q->is == BREATH ? 0.30f : q->is == SHADE ? 0.75f : 0.42f) * in * (1 - u) * (1 - 0.4f * u), q->seed, q->col);
        break;
    default:
        spot(v, K_SPARK, q->x, 1.6f * q->size, 1 - u * u, q->seed, q->col), spot(v, K_HALO, q->x, 4.5f * q->size, 0.14f * (1 - u), q->seed, q->col);
    }
}

const s3d_drop *s3d_spell_draw(const s3d_view *v, int *n)
{
    n_tris = 0;
    for (int k = 0; k < MAX_SHAPES; k++) {
        const shape_ *q = &shapes[k];
        if (!q->what || q->amt < 0.01f)
            continue;
        float R = 0.5f * q->w;
        int dark = element(q->of, q->col) == CT_SPELL_DARK;
        if (q->what == NIGHT) {
            float t = 1.5f * q->age, up = q->at[1] + 0.62f * fminf(R, 84), in = fminf(1, fmaxf(0, q->age - 0.7f) / 0.6f);
            float x[3] = {q->at[0], up, q->at[2] + 16}, w[3], far_ = 1;
            solid_(v, x, fminf(R, 84) * 1.05f, t, 0.97f * q->amt, 0);
            /* (what is in it is seen through its face: nearer, and smaller by as much, it stands before all the face hides) */
            for (int i = 0; i < 3; i++)
                far_ += (x[i] - v->eye[i]) * v->fwd[i];
            float nearer_ = 0.6f * fminf(R, 84) / far_, less = 1 - nearer_;
            for (int i = 0; i < 3; i++)
                w[i] = x[i] += nearer_ * (v->eye[i] - x[i]);
            suns_(v, w, less * fminf(R, 84), q->amt * fminf(1, 2 * q->age), 0);
            if (in > 0.01f) {   /* a star's core: its field, its two beams that sweep round */
                static const float cold[3] = {0.45f, 0.72f, 1};
                float r = 0.32f * less * fminf(R, 84), a = 3.4f * q->age, tip = 0.55f, d[3] = {sinf(tip) * cosf(a), cosf(tip), sinf(tip) * sinf(a)}, on = in * q->amt, e[3], f[3];
                for (int i = 0; i < 3; i++)
                    e[i] = w[i] + 3.6f * r * d[i], f[i] = w[i] - 3.6f * r * d[i];
                spot(v, K_HALO, w, 2.6f * r, 0.50f * on, 0.3f, cold);
                beam_(v, w, e, 9, 0.85f * on, 8.2f, cold), beam_(v, w, f, 9, 0.85f * on, 8.6f, cold);
                beam_(v, w, e, 24, 0.40f * on, 8.3f, cold), beam_(v, w, f, 24, 0.40f * on, 8.7f, cold);
                for (int j = 0; j < 4; j++)
                    loop_(v, w, r * (1.25f + 0.16f * (float)j), 1.3f, 1.05f - 0.25f * (float)j, a + 0.7854f * (float)j, 0.34f * on, 0.21f * (float)j, cold);
                solid_(v, w, r, -2.1f * t, on, 1);
            }
            suns_(v, w, less * fminf(R, 84), q->amt * fminf(1, 2 * q->age), 1);
            continue;
        }
        if (q->what == DOME && q->black)
            continue;
        if (q->what == LASER) {
            beam_(v, q->at, q->to, 5.5f, q->amt, 4 + q->seed, q->col), beam_(v, q->at, q->to, 15, 0.45f * q->amt, 4 + q->seed, q->col);
            spot(v, K_GLINT, q->to, 9, q->amt, q->seed, q->col), spot(v, K_HALO, q->at, 9, 0.35f * q->amt, q->seed, q->col);
            continue;
        }
        if (q->what == PRISM) {
            for (int j = 0; j < 4; j++) {
                float h = 0.9f * clock_ + 1.5708f * (float)j;
                const float ink[3] = {0.55f + 0.45f * sinf(h), 0.55f + 0.45f * sinf(h + 2.0944f), 0.55f + 0.45f * sinf(h + 4.1888f)};
                spot(v, K_DOME, q->at, R * (1 - 0.13f * (float)j), 0.55f * q->amt, 0.24f * (float)j, ink);
            }
            continue;
        }
        if (q->of == CT_SPELL_MIND) {      /* shell after shell, outwards */
            for (int j = 0; j < 4; j++) {
                float u = fmodf(0.55f * clock_ + 0.25f * (float)j, 1.0f);
                spot(v, K_DOME, q->at, R * (0.08f + 0.92f * u), 0.8f * q->amt * fminf(1, 5 * u) * (1 - u * u * u), (float)j * 0.23f, q->col);
            }
            continue;
        }
        if (q->what == DOME)
            spot(v, dark ? K_DARK : K_DOME, q->at, R, q->amt, q->seed, q->col);
        else        /* (seed: how wide, in its whole part) */
            spot(v, K_BEAM, (const float[3]){q->at[0], q->at[1] + 110, q->at[2]}, 130, 0.75f * q->amt, floorf(0.70f * R) + 0.98f * q->seed, q->col);
    }
    float many = 0;
    if (hole_on > 0.05f && of_ & (CT_SPELL_MEND | CT_SPELL_BOLT) && hole_[2] < 150)
        spot(v, K_DOME, (const float[3]){hole_[3], ground_, hole_[4]}, hole_[2], 0.8f * hole_on, 0.37f, hole_col);
    for (int k = 0; k < MAX_LIVE; k++)
        many += live[k].what == GLINT || live[k].what == ORB ? live[k].amt : 0;
    glints_ = fminf(0.85f, 1.5f / sqrtf(many + 1));
    for (int k = 0; k < MAX_LIVE; k++)
        if (live[k].what && live[k].amt > 0.01f)
            live_draw(v, &live[k]);
    for (int k = 0; k < MAX_MOTES; k++)
        if (motes[k].t < motes[k].life)
            mote_draw(v, &motes[k]);
    *n = 3 * n_tris;
    return out_;
}
