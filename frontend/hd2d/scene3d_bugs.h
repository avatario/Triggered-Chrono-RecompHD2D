/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d_life.c: the smallest there are: ants on their way to a
 * crumb and back, grubs, gnats over wet ground. Bugs are the only creatures
 * that don't always get away: who walks over one leaves a stain. */
typedef struct { float u, off[2], gone, seed; int8_t way; } ant;
typedef struct { float x[2], y[2], bend, seed; ant who[14]; int n; } trail;
typedef struct { float x, y, a, t, seed, gone; } grub;
typedef struct { float x, y, off[2], t, seed; int n; } gnats;
typedef struct { float x, y, t, size, seed; uint8_t kind, on; } splat;
enum { S_ANT, S_GRUB, S_ROACH, S_SPIDER };
#define MAX_SPLATS 24
#define STAIN_T 16.0f
static trail trails[2];
static grub grubs[4];
static gnats swarms[3];
static splat splats[MAX_SPLATS];
static int n_trails, n_grubs, n_swarms, next_splat;
static struct { float x, y, was[2], moved; uint8_t up; } feet[CT_SCENE_MAX_OBJECTS];

static void squash(float x, float y, int kind)
{
    static const float size[4] = {1.1f, 2.6f, 2.3f, 2.5f};
    splats[next_splat] = (splat){.x = x, .y = y, .size = size[kind] * (0.85f + 0.3f * rnd()), .seed = rnd(), .kind = (uint8_t)kind, .on = 1};
    next_splat = (next_splat + 1) % MAX_SPLATS;
}
/* Somebody sets a foot down on (x, y). */
static int trodden(const ct_scene *s, float x, float y, float r)
{
    for (int k = 0; k < s->n_objects && !s->battle; k++)
        if (feet[k].up && feet[k].moved > 0.2f && fabsf(feet[k].x - x) < 5 + r && fabsf(feet[k].y - y) < 3 + r)
            return 1;
    return 0;
}
static void step_feet(const ct_scene *s)
{
    for (int k = 0; k < CT_SCENE_MAX_OBJECTS; k++) {
        int is = k < s->n_objects && !s->object[k].fx && (s->object[k].n_pieces || s->object[k].n_parts);
        float x = is ? (float)s->object[k].x : 0, y = is ? (float)s->object[k].y : 0, d = hypotf(x - feet[k].x, y - feet[k].y);
        feet[k].moved = is && feet[k].up && d < 12 ? feet[k].moved * 0.8f + d * 0.2f : 0;
        feet[k].x = x, feet[k].y = y, feet[k].up = (uint8_t)is;
    }
}
static void on_trail(const trail *t, float u, float *x, float *y)
{
    float w = t->bend * sinf(3.14159f * u) + 2.2f * sinf(15 * u + 6 * t->seed);
    float dx = t->x[1] - t->x[0], dy = t->y[1] - t->y[0], l = hypotf(dx, dy) + 0.01f;
    *x = t->x[0] + dx * u - dy / l * w;
    *y = t->y[0] + dy * u + dx / l * w;
}
static int dry_floor(const ct_scene *s, float x, float y) { return floor_cell(s, (int)x >> 4, (int)y >> 4) && !s3d_is_water((int)x, (int)y) && !solid_at(s, x, y, 3); }

static void find_bugs(const ct_scene *s)
{
    n_trails = n_grubs = n_swarms = 0;
    memset(splats, 0, sizeof splats);
    memset(feet, 0, sizeof feet);
    if (s->mode != CT_SCENE_FIELD || s->vista || s->front)
        return;
    const char *all = getenv("CT_HD2D_BUGS");   /* (to look at them: all there can be) */
    int ants = s->wild & CT_WILD_ANTS && (all || rnd() < 0.45f) ? all ? 2 : 1 + (rnd() < 0.3f) : 0;
    int worms = s->wild & CT_WILD_GRUBS && (all || rnd() < 0.40f) ? all ? 4 : 1 + (int)(2.9f * rnd()) : 0;
    int clouds = s->wild & CT_WILD_GNATS && (all || s->sewer || rnd() < 0.60f) ? all || s->sewer ? 3 : 1 + (int)(2.5f * rnd()) : 0;
    int cells = s->map_w * s->map_h, from = (int)(rnd() * (float)cells);
    for (int i = 0; i < cells && (n_trails < ants || n_grubs < worms || n_swarms < clouds); i++) {
        int j = (int)((uint32_t)(i + from) * 2654435761u % (uint32_t)cells), cx = j % s->map_w, cy = j / s->map_w;
        float x = (float)(16 * cx + 8), y = (float)(16 * cy + 8);
        if (!floor_cell(s, cx, cy) || (all && (fabsf(x - look[0]) > 110 || fabsf(y + look[1] - look[2]) > 60)))
            continue;
        int wet = s->water && (s3d_is_water((int)x, (int)y) || s3d_is_water((int)x - 24, (int)y) || s3d_is_water((int)x + 24, (int)y) || s3d_is_water((int)x, (int)y + 24) || s3d_is_water((int)x, (int)y - 24));
        for (int k = 0; s->sewer && !wet && k < 4; k++)
            wet = s3d_sewer_at(x + (float)(k == 0 ? 20 : k == 1 ? -20 : 0), y + (float)(k == 2 ? 20 : k == 3 ? -20 : 0)) > 0;
        int apart = 1;
        for (int k = 0; k < n_swarms; k++)
            apart &= hypotf(swarms[k].x - x, swarms[k].y - y) > 150;
        if (n_swarms < clouds && apart && wet && !solid_at(s, x, y, 8)) {
            swarms[n_swarms++] = (gnats){.x = x, .y = y, .t = 20 * rnd(), .seed = rnd(), .n = 12 + (int)(10 * rnd())};
            continue;
        }
        if (!dry_floor(s, x, y))
            continue;
        apart = 1;
        for (int k = 0; k < n_grubs; k++)
            apart &= hypotf(grubs[k].x - x, grubs[k].y - y) > 70;
        if (n_grubs < worms && apart && i % 3 == 0) {
            grubs[n_grubs++] = (grub){.x = x + 6 * rnd(), .y = y + 4 * rnd(), .a = 6.28f * rnd(), .seed = rnd()};
            continue;
        }
        if (n_trails < ants && (!n_trails || hypotf(trails[0].x[0] - x, trails[0].y[0] - y) > 160)) {
            trail t = {.x = {x}, .y = {y}, .seed = rnd(), .n = 8 + (int)(6.9f * rnd())};
            float a = 6.28f * rnd(), r = 52 + 40 * rnd();
            t.x[1] = x + r * cosf(a), t.y[1] = y + 0.75f * r * sinf(a), t.bend = 18 * (rnd() - 0.5f);
            int ok = 1;
            for (int k = 0; k <= 12 && ok; k++) {
                float u, w;
                on_trail(&t, (float)k / 12, &u, &w);
                ok = dry_floor(s, u, w) && fabsf(s3d_floor_at(s, u, w) - s3d_floor_at(s, x, y)) < 2;
            }
            if (!ok)
                continue;
            for (int k = 0; k < t.n; k++)
                t.who[k] = (ant){.u = rnd(), .seed = rnd(), .way = k & 1 ? 1 : -1};
            trails[n_trails++] = t;
        }
    }
}

static void step_bugs(const ct_scene *s, float dt)
{
    step_feet(s);
    for (int k = 0; k < MAX_SPLATS; k++)
        if (splats[k].on && (splats[k].t += dt) > STAIN_T)
            splats[k].on = 0;
    for (int k = 0; k < n_trails; k++) {
        trail *t = &trails[k];
        float len = hypotf(t->x[1] - t->x[0], t->y[1] - t->y[0]) + 1;
        for (int j = 0; j < t->n; j++) {
            ant *a = &t->who[j];
            float x, y, dx = 1, dy = 0;
            if (a->gone > 0) {   /* (the next one comes out of the hill) */
                if ((a->gone -= dt) <= 0)
                    a->u = 0, a->way = 1, a->off[0] = a->off[1] = 0;
                continue;
            }
            on_trail(t, a->u, &x, &y);
            x += a->off[0], y += a->off[1];
            float d = nearest(s, x, y, &dx, &dy);
            if (trodden(s, x, y, 0)) {
                squash(x, y, S_ANT);
                a->gone = 18 + 30 * rnd();
                continue;
            }
            int halt = sinf(1.7f * clock_ + 40 * a->seed) > 0.86f;
            if (!halt)
                a->u += (float)a->way * (8 + 4 * a->seed) * (d < 20 ? 1.6f : 1) * dt / len;
            if (a->u > 1 || a->u < 0)
                a->u = a->u > 1 ? 1.0f : 0.0f, a->way = (int8_t)-a->way;
            for (int i = 0; i < 2; i++) {   /* they run about when something big is near, but not fast */
                float to = d < 20 ? (i ? dy : dx) / (d + 1) * 7 + 3 * sinf(9 * clock_ + 50 * a->seed + 2 * (float)i) : 0.8f * (a->seed - 0.5f) * 3;
                a->off[i] += (to - a->off[i]) * 0.05f;
            }
        }
    }
    for (int k = 0; k < n_grubs; k++) {
        grub *g = &grubs[k];
        g->t += dt;
        if (g->gone > 0) {
            if (g->gone > dt || !in_view(g->x, g->y))   /* (another comes up where nobody looks) */
                g->gone = g->gone - dt > 0 ? g->gone - dt : 0;
            continue;
        }
        if (trodden(s, g->x, g->y, 1.5f)) {
            squash(g->x, g->y, S_GRUB);
            g->gone = 60 + 40 * rnd();
            continue;
        }
        g->a += 0.5f * lump(0.3f * g->t, g->seed) * dt;
        float v = 2.6f * ease(sinf(2.4f * g->t)) * dt, x = g->x + v * cosf(g->a), y = g->y + 0.8f * v * sinf(g->a);
        if (dry_floor(s, x + 5 * cosf(g->a), y + 5 * sinf(g->a)))
            g->x = x, g->y = y;
        else
            g->a += 2 * dt;
    }
    for (int k = 0; k < n_swarms; k++) {   /* a cloud of them parts and drifts off */
        gnats *g = &swarms[k];
        float dx = 1, dy = 0, d = nearest(s, g->x + g->off[0], g->y + g->off[1], &dx, &dy);
        g->t += dt;
        for (int i = 0; i < 2; i++)
            g->off[i] = d < 54 ? g->off[i] + (i ? dy : dx) / (d + 1) * (54 - d) * 0.05f : g->off[i] * 0.99f;
    }
}

static void dot(const s3d_view *v, const float p[3], float r, float amt, const float *col)
{
    float a[3], c[3];
    for (int i = 0; i < 3; i++)
        a[i] = r * v->right[i], c[i] = r * v->up[i];
    picture(C_DOT, p, a, c, amt, col);
}
/* On the ground, seen from above, turned the way (ux, uy). */
static void lies(int cell, const float p[3], float ux, float uy, float size, float amt, const float *col)
{
    float w = 0.5f * size * (float)art_w[cell], h = 0.5f * size * (float)art_h[cell];
    picture(cell, p, (const float[3]){w * ux, 0, w * uy}, (const float[3]){h * uy, 0, -h * ux}, amt, col);
}
static void draw_bugs(const ct_scene *s, const s3d_view *v)
{
    static const float goo[4][3] = {{0.30f, 0.26f, 0.16f}, {0.86f, 0.82f, 0.52f}, {0.66f, 0.72f, 0.26f}, {0.50f, 0.66f, 0.40f}};
    float p[3];
#define SHOW(X, Y) (calm * (seen_ ? seen_(X, Y) : 1))
    for (int k = 0; k < MAX_SPLATS; k++) {
        const splat *b = &splats[k];
        if (!b->on || !in_view(b->x, b->y))
            continue;
        float show = SHOW(b->x, b->y) * ease((STAIN_T - b->t) / 5), grow = 0.5f + 0.5f * ease(b->t / 0.09f);
        place(s, b->x, b->y, 0.35f, p);
        lies(b->seed < 0.5f ? C_SPLAT : C_SPLAT2, p, cosf(6.28f * b->seed), sinf(6.28f * b->seed), 0.36f * b->size * grow, 0.8f * show, goo[b->kind]);
        for (int j = 0; j < (b->kind == S_ANT ? 3 : 8) && b->t < 0.55f; j++) {   /* what flies off */
            float a = 6.28f * b->seed + 2.4f * (float)j, f = 9 + 11 * fmodf(b->seed * 7 + 0.37f * (float)j, 1), q[3];
            q[0] = p[0] + f * b->t * cosf(a), q[1] = p[1] + (26 + f) * b->t * (0.55f - b->t) * 2.2f, q[2] = p[2] + 0.7f * f * b->t * sinf(a);
            dot(v, q, 0.24f * b->size, show, goo[b->kind]);
        }
    }
    for (int k = 0; k < n_trails; k++) {
        const trail *t = &trails[k];
        for (int j = 0; j < t->n; j++) {
            const ant *a = &t->who[j];
            float x, y, x2, y2;
            on_trail(t, a->u, &x, &y);
            on_trail(t, a->u + 0.02f * (float)a->way, &x2, &y2);
            if (a->gone > 0 || !in_view(x, y))
                continue;
            float l = hypotf(x2 - x, y2 - y) + 1e-4f, edge = ease(8 * a->u);
            place(s, x + a->off[0], y + a->off[1], 0.5f, p);
            lies((int)(clock_ * 14 + 9 * a->seed) & 1 ? C_ANT2 : C_ANT, p, (x2 - x) / l, (y2 - y) / l, 0.42f, SHOW(x, y) * edge, white);
            if (a->way < 0 && a->seed > 0.35f) {   /* it has a crumb */
                p[0] += 1.5f * (x2 - x) / l, p[2] += 1.5f * (y2 - y) / l, p[1] += 0.5f;
                dot(v, p, 0.42f, SHOW(x, y) * edge, a->seed > 0.7f ? (const float[3]){0.55f, 0.80f, 0.35f} : (const float[3]){0.95f, 0.86f, 0.62f});
            }
        }
        if (in_view(t->x[0], t->y[0])) {
            place(s, t->x[0], t->y[0], 0.3f, p);
            lies(C_HILL, p, 1, 0, 0.62f, SHOW(t->x[0], t->y[0]), white);
        }
    }
    for (int k = 0; k < n_grubs; k++) {
        const grub *g = &grubs[k];
        if (g->gone > 0 || !in_view(g->x, g->y))
            continue;
        float pull = 1 + 0.16f * sinf(4.8f * g->t), ux = cosf(g->a), uy = sinf(g->a), show = SHOW(g->x, g->y), w = 0.42f * (float)art_w[C_GRUB] * 0.5f * pull, h = 0.42f * (float)art_h[C_GRUB] * 0.5f / pull;
        place(s, g->x, g->y, 0.3f, p);
        quad(Q_SHADOW, p, (const float[3]){1.1f * w, 0, 0}, (const float[3]){0, 0, -1.5f * h}, 0.35f * show, 1, 0, white);
        p[1] += 0.4f;
        picture(C_GRUB, p, (const float[3]){w * ux, 0, w * uy}, (const float[3]){h * uy, 0, -h * ux}, show, white);
    }
    for (int k = 0; k < n_swarms; k++) {
        const gnats *g = &swarms[k];
        float x = g->x + g->off[0] + 9 * lump(0.3f * g->t, g->seed), y = g->y + g->off[1] + 6 * lump(0.26f * g->t, g->seed + 0.5f);
        float wide = 1 + fminf(hypotf(g->off[0], g->off[1]) / 30, 1.2f), show = SHOW(g->x, g->y) * dry;
        if (!in_view(x, y) || show < 0.02f)
            continue;
        place(s, x, y, 15 + 2 * lump(0.5f * g->t, g->seed), p);
        for (int j = 0; j < g->n; j++) {
            float e = fmodf(g->seed * 17 + 0.618f * (float)j, 1), f = fmodf(g->seed * 29 + 0.414f * (float)j, 1), t = g->t * (1.5f + e);
            float q[3] = {p[0] + 8 * wide * lump(1.9f * t, e), p[1] + 7 * lump(2.3f * t, f), p[2] + 6 * wide * lump(1.7f * t, e + f)};
            static const float dark[3] = {0.20f, 0.18f, 0.20f}, lit_[3] = {0.80f, 0.80f, 0.72f};   /* (now and then a wing catches the light) */
            dot(v, q, 0.36f, 0.9f * show, sinf(31 * t + 9 * f) > 0.75f ? lit_ : dark);
        }
    }
#undef SHOW
}
