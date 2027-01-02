/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What goes on in a sewer's water (part of scene3d_life.c): drops from the
 * vault, whenever they like, that splash on the stone or ring the water, what
 * pipes spill, and the eyes of an alligator, that go under when one comes near.
 * The rings and wakes themselves are the shader's (s3d_sewer_stir). */
#define MAX_DROPS 14
#define MAX_RINGS 20
#define MAX_LURKERS 1
#define DROP_FALL 0.62f
typedef struct { float x, y, t, big, seed; uint8_t on, wet; } sewer_drop;
typedef struct { float x, y, way, speed, going, t, stay, up, wait, blink, seed; uint8_t on; } lurker;
static sewer_drop vault_drops[MAX_DROPS];
static float rings[MAX_RINGS][4];   /* where, for how long, how strong */
static lurker lurkers[MAX_LURKERS];
static int next_ring;
#define MAX_PILES 40
#define MAX_STRIDERS 9
static struct { float x, y, seed; int flies; } piles[MAX_PILES];
static int n_piles;
static struct { float x, y, way, v, wait, ring, seed; } striders[MAX_STRIDERS];
static int n_striders;
static struct { float x, y, seed; uint8_t cell; } afloat[8];
static int n_afloat;
static float wait_drop;

static void ring_at(float x, float y, float strong)
{
    float *r = rings[next_ring];
    next_ring = (next_ring + 1) % MAX_RINGS;
    r[0] = x, r[1] = y, r[2] = 0, r[3] = strong;
}

static void sewer_reset(void)
{
    memset(vault_drops, 0, sizeof vault_drops);
    memset(rings, 0, sizeof rings);
    memset(lurkers, 0, sizeof lurkers);
    wait_drop = 0.5f;
}

/* In some sewers one alligator lives, never two. Whether, and where, is of
   the visit's number: it is still there when one comes back, until one has
   been to three other places. */
static struct { float x, y, turn, sink; int kind, own; } things[48];
static int n_things;
static uint32_t things_of = ~0u;
/* Does something solid stand at (x, y), or nearer to it than `more`? */
static int solid_at(const ct_scene *s, float x, float y, float more)
{
    /* half as wide, half as deep, how far before its place its middle is, how much of `turn` it takes */
    static const float foot[S3D_THINGS][4] = {
        [S3D_PALLET] = {11.5f, 9.5f, 0, 1}, [S3D_PALLET_UP] = {11.5f, 6, 4, 0}, [S3D_PALLETS] = {13, 11, 0, 0.3f}, [S3D_CRATE] = {6.5f, 6, 0, 0.4f}, [S3D_CARTON] = {5.5f, 6, 1.5f, 0.5f},
        [S3D_CHAIR] = {8, 8, 0, 1}, [S3D_TABLE] = {12, 9, 0, 1}, [S3D_COUCH] = {16.5f, 7, 0, 0.5f}, [S3D_DRAWERS] = {8, 7, 2.5f, 0.3f}, [S3D_MATTRESS] = {9, 6, 4, 0}};
    if (s3d_in_way(s, x, y, more))   /* (walls, and all that stands about) */
        return 1;
    if (!s->sewer || things_of != s->map_id)
        return 0;
    for (int k = 0; k < n_things; k++) {
        const float *f = foot[things[k].kind];
        float dx = x - things[k].x, dy = y - things[k].y, c = cosf(f[3] * things[k].turn), n = sinf(f[3] * things[k].turn);
        if (fabsf(dx * c - dy * n) < f[0] + more && fabsf(dx * n + dy * c - f[2]) < f[1] + more)
            return 1;
    }
    for (int k = 0; k < n_piles; k++)
        if (hypotf(x - piles[k].x, 1.5f * (y - piles[k].y)) < 9 + more)
            return 1;
    for (int k = 0; k < s->n_lights; k++)
        if (s->light[k].way == CT_LIGHT_BARREL && hypotf(x - (float)s->light[k].x, y - (float)s->light[k].y) < 6.5f + more)
            return 1;
    for (int k = 0; k < 3; k++) {   /* the box, the can, the cat */
        const int16_t *p = k < 2 ? s->prop[k] : s->cat;
        if (p[0] && fabsf(x - (float)p[0]) < (k ? 4.0f : 7.5f) + more && fabsf(y - (float)p[1] + (k ? 2.0f : 5.0f)) < (k ? 3.0f : 6.5f) + more)
            return 1;
    }
    return 0;
}
static void step_lurker(const ct_scene *s, lurker *l, float dt)
{
    if (!l->on) {
        if (l->wait < 0 || !s3d_sewer_ready(s))
            return;
        l->wait = -1;
        if (number(place_seed, 5, 41) % 100 >= 30 && !getenv("CT_HD2D_GATOR"))   /* (tests want it there) */
            return;
        for (uint32_t k = 0; k < 400 && !l->on; k++) {
            float x = (float)(number(place_seed, k, 42) % (16u * s->map_w)), y = (float)(number(place_seed, k, 43) % (16u * s->map_h));
            if (getenv("CT_HD2D_GATOR") && k < 300 && hypotf(x - look[0], y - look[2]) > 75)
                continue;
            if (s3d_sewer_at(x, y) >= 14 && !solid_at(s, x, y, 18))
                *l = (lurker){.x = x, .y = y, .way = 6.28f * (float)(k % 17) / 17, .speed = 5, .blink = 3, .seed = (float)(number(place_seed, k, 44) >> 8) / 16777216.0f, .on = 1};
        }
        return;
    }
    l->t += dt;
    if (trodden(s, l->x, l->y, 40) || s->battle) {   /* down, with a swirl; it comes up again when all is quiet */
        if (l->stay <= 0)
            ring_at(l->x, l->y, 1.0f);
        l->stay = 4 + 5 * l->seed;
    }
    int was = l->up < 0.05f;
    l->stay -= dt;
    l->up = fminf(fmaxf(l->up + dt * (l->stay > 0 ? -1.6f : l->up > 0.17f && l->up < 0.25f ? 0.07f : 0.26f), 0), 1);   /* (the lids first: it waits a little) */
    if (was && l->up >= 0.05f)
        ring_at(l->x, l->y, 0.55f);
    if ((l->blink -= dt) < -0.22f)
        l->blink = 3 + 6 * rnd();
    /* It lies still for long, then drifts on; it turns before the bank. */
    float go = l->up < 1 ? 0 : l->speed * ease(1.6f * sinf(0.23f * l->t + 6.28f * l->seed) + 0.3f);
    l->way += dt * 0.35f * lump(0.3f * l->t, l->seed);
    if (s3d_sewer_at(l->x + 15 * cosf(l->way), l->y + 15 * sinf(l->way)) < 10 || solid_at(s, l->x + 18 * cosf(l->way), l->y + 18 * sinf(l->way), 10))
        l->way += dt * (l->seed < 0.5f ? 1.3f : -1.3f), go *= 0.3f;
    l->going += (go - l->going) * 0.03f;
    float x = l->x + l->going * dt * cosf(l->way), y = l->y + l->going * dt * sinf(l->way);
    if (s3d_sewer_at(x, y) >= 8 && !solid_at(s, x, y, 10))
        l->x = x, l->y = y;
}

static int thing_near(float x, float y, float far_)
{
    for (int k = 0; k < n_things; k++)
        if (hypotf(things[k].x - x, 1.3f * (things[k].y - y)) < far_)
            return 1;
    return 0;
}
static void add_thing(float x, float y, int kind, float turn, float sink, uint32_t own)
{
    if (n_things == (int)(sizeof things / sizeof *things))
        return;
    things[n_things].x = x, things[n_things].y = y, things[n_things].kind = kind, things[n_things].turn = turn;
    things[n_things].sink = sink, things[n_things++].own = (int)(own & 0xFFFF);
}
/* The big ones: most lie in the water by the edge, where nobody walks, half
   sunk; what is thin leans on the walls, and a few crates stand at them. */
static void find_things(const ct_scene *s)
{
    n_things = 0, things_of = s->map_id;
    int want = 5 + s->map_w * s->map_h / 130;
    for (uint32_t k = 0; k < 2500 && n_things < want; k++) {
        uint32_t h = number(s->map_id, k, 71);
        float x = (float)(number(s->map_id, k, 72) % (16u * s->map_w)), y = (float)(number(s->map_id, k, 73) % (16u * s->map_h));
        int bank = s3d_sewer_at(x, y);
        static const uint8_t what[10] = {S3D_COUCH, S3D_TABLE, S3D_PALLET, S3D_DRAWERS, S3D_CHAIR, S3D_PALLET, S3D_TABLE, S3D_CRATE, S3D_PALLETS, S3D_CHAIR};
        static const float deep[S3D_THINGS] = {1.4f, 0, 2.5f, 4, 2, 1.5f, 3, 3.5f, 5, 0};
        int kind = what[(n_things + (int)(s->map_id & 1) * 3) % 10];
        if (bank < 15 || bank > 24 || s3d_sewer_at(x, y - 20) < 0 || s3d_sewer_at(x - 15, y) < 0 || s3d_sewer_at(x + 15, y) < 0 || s3d_sewer_at(x, y + 10) < 0 || thing_near(x, y, 74))
            continue;
        add_thing(x, y, kind, 1.3f * ((float)(h >> 8 & 255) / 255 - 0.5f), deep[kind], h);
    }
    want = n_things + 4 + s->map_w * s->map_h / 180;
    for (uint32_t k = 0; k < 2500 && n_things < want; k++) {
        uint32_t h = number(s->map_id, k, 81);
        int x = (int)(number(s->map_id, k, 82) % s->map_w), y = (int)(number(s->map_id, k, 83) % s->map_h);
        static const uint8_t what[6] = {S3D_PALLET_UP, S3D_CRATE, S3D_MATTRESS, S3D_CARTON, S3D_PALLET_UP, S3D_CARTON};
        float u = (float)(16 * x + 8), v = (float)(16 * y + 3);
        int kind = what[n_things % 6], busy = 0;
        if (!floor_cell(s, x, y) || !floor_cell(s, x - 1, y) || !floor_cell(s, x + 1, y) || !blocked(s, x, y - 1) || !blocked(s, x - 1, y - 1) || !blocked(s, x + 1, y - 1) || !floor_cell(s, x, y + 1) || thing_near(u, v, 46))
            continue;
        for (int j = 0; j < s->n_lights; j++)
            busy |= s->light[j].reach && abs(s->light[j].x - (int)u) < 22 && abs(s->light[j].y - (int)v) < 40;
        for (int j = 0; j < s->n_objects; j++)
            busy |= abs(s->object[j].x - (int)u) < 30 && abs(s->object[j].y - (int)v) < 40;
        static const int16_t way_out[][3] = {{0xED, 216, 104}, {0xED, 456, 404}, {0xEC, 232, 104}, {0xEC, 564, 584}, {0xEC, 425, 370}};   /* (ladders, a door) */
        for (size_t j = 0; j < sizeof way_out / sizeof *way_out; j++)
            busy |= s->map_id == (uint32_t)way_out[j][0] && abs(way_out[j][1] - (int)u) < 34 && abs(way_out[j][2] - (int)v) < 40;
        if (!busy)
            add_thing(u, v + (kind == S3D_CRATE || kind == S3D_CARTON ? 5.0f : 0.0f), kind, 1.4f * ((float)(h >> 8 & 255) / 255 - 0.5f), 0, h);
    }
}
int s3d_sewer_thing(const ct_scene *s, int k, float out[6])
{
    if (things_of != s->map_id || k < 0 || k >= n_things)
        return 0;
    out[0] = things[k].x, out[1] = things[k].y, out[2] = (float)things[k].kind, out[3] = things[k].turn, out[4] = things[k].sink, out[5] = (float)things[k].own;
    return 1;
}

/* What people have thrown down here: heaps by the walls and along the edge,
   some with flies about them, and what has come off them. */
static void find_trash(const ct_scene *s)
{
    n_piles = 0;
    find_things(s);
    for (int i = 0; i < s->map_w * s->map_h; i++) {
        int j = (int)((uint32_t)i * 2654435761u % (uint32_t)(s->map_w * s->map_h)), x = j % s->map_w, y = j / s->map_w;
        uint32_t h = number(s->map_id, (uint32_t)x, 900u + (uint32_t)y);
        if (!floor_cell(s, x, y))
            continue;
        int wall = blocked(s, x, y - 1), side = !floor_cell(s, x - 1, y) ? -1 : !floor_cell(s, x + 1, y) ? 1 : 0;
        float own = (float)(h >> 24) / 255, u = (float)(16 * x + 8) + 3.0f * (float)side + 3 * (own - 0.5f), v = (float)(16 * y + (wall ? 5 : 9));
        if (s3d_sewer_at(u, v + 1) >= 0 || s3d_sewer_at(u + 5, v) >= 0 || s3d_sewer_at(u - 5, v) >= 0)
            continue;
        int busy = thing_near(u, v, 24);
        for (int k = 0; k < s->n_objects; k++)   /* (not on what lies there already) */
            busy |= abs(s->object[k].x - (int)u) < 20 && abs(s->object[k].y - (int)v) < 16;
        for (int k = 0; k < s->n_lights; k++)   /* (nor on a fire, or under a hole) */
            busy |= s->light[k].way >= CT_LIGHT_BARREL && hypotf((float)s->light[k].x - u, (float)s->light[k].y - v) < 26;
        for (int k = 0; k < n_piles; k++)
            busy |= hypotf(piles[k].x - u, piles[k].y - v) < 52;
        if (busy)
            continue;
        if ((wall || side) && h % 100 < 34 && n_piles < MAX_PILES) {
            static const float worn[3] = {0.80f, 0.80f, 0.74f};
            int kind = (int)(h >> 8 & 3);
            piles[n_piles].x = u, piles[n_piles].y = v, piles[n_piles].seed = own, piles[n_piles++].flies = h >> 10 & 1 ? 3 + (int)(h >> 11 & 3) : 0;
            if (kind == 3)   /* (a carton) */
                add_thing(u, v, S3D_CARTON, 1.5f * (own - 0.5f), 0, h);
            else
                bit(u, v, C_HEAP, 0.95f + 0.35f * own, worn, 0, 0, 0, own);
            if (kind != 1)
                bit(u + (own > 0.5f ? 8 : -8), v + 1.5f, C_BAG, 0.8f + 0.3f * own, worn, 0, 0, 0, 1 - own);
            for (int k = 0; k < 4; k++) {   /* and about it */
                uint32_t g = number(h, (uint32_t)k, 7);
                float du = u + (float)(g % 29) - 14, dv = v + 2 + (float)(g >> 6 & 7);
                static const uint8_t what[5] = {C_CAN, C_PAPER, C_BOTTLE, C_PAPER, C_BONES};
                if (floor_cell(s, (int)du >> 4, (int)dv >> 4) && s3d_sewer_at(du, dv) < 0)
                    bit(du, dv, what[(g >> 12) % 5], 0.75f, worn, 1, 0, 0, (float)(g >> 24) / 255);
            }
        } else if (h % 100 > 88) {   /* slime that has run together, a can, a sheet of paper */
            static const float slime[3] = {0.30f, 0.40f, 0.14f}, worn[3] = {0.66f, 0.66f, 0.60f};
            int kind = (int)(h >> 8 & 3);
            bit(u, v, kind < 2 ? h & 64 ? C_SPLAT : C_SPLAT2 : kind == 2 ? C_CAN : C_PAPER, kind < 2 ? 1.1f + 0.8f * own : 0.75f, kind < 2 ? slime : worn, 1, 0, 0, own);
        }
    }
    n_afloat = n_striders = 0;
    for (uint32_t k = 0; k < 900 && (n_afloat < 8 || n_striders < MAX_STRIDERS); k++) {
        float x = (float)(number(s->map_id, k, 51) % (16u * s->map_w)), y = (float)(number(s->map_id, k, 52) % (16u * s->map_h)), own = (float)(number(k, 3, s->map_id) >> 8) / 16777216.0f;
        static const uint8_t what[4] = {C_BOTTLE, C_CAN, C_PAPER, C_BOTTLE};
        if (s3d_sewer_at(x, y) < 7 || solid_at(s, x, y, 12))
            continue;
        if (n_afloat < 8 && k & 1)
            afloat[n_afloat].x = x, afloat[n_afloat].y = y, afloat[n_afloat].seed = own, afloat[n_afloat++].cell = what[(int)(3.99f * own)];
        for (int j = 0; !(k & 1) && j < 3 && n_striders < MAX_STRIDERS; j++) {   /* (two or three together) */
            float u = x + 7 * (float)(j - 1), v = y + 5 * (float)(j & 1);
            if (s3d_sewer_at(u, v) < 4 || solid_at(s, u, v, 4))
                continue;
            memset(&striders[n_striders], 0, sizeof striders[0]);
            striders[n_striders].x = u, striders[n_striders].y = v, striders[n_striders].way = 6.28f * own + (float)j, striders[n_striders].seed = fmodf(own + 0.37f * (float)j, 1), striders[n_striders++].ring = 9;
        }
    }
}

/* Striders stand on the water, and shoot off a little way now and then. */
static void step_striders(const ct_scene *s, float dt)
{
    for (int k = 0; k < n_striders; k++) {
        int near_ = trodden(s, striders[k].x, striders[k].y, 30);
        striders[k].ring += dt;
        if ((striders[k].wait -= dt) < 0 || (near_ && striders[k].v < 8)) {
            striders[k].wait = near_ ? 0.3f : 0.5f + 3.5f * rnd() * rnd() + 0.4f * rnd();
            striders[k].way += 2.4f * (rnd() - 0.5f);
            striders[k].v = (near_ ? 75.0f : 32.0f) + 30 * rnd();
            striders[k].ring = 0;
        }
        striders[k].v *= 0.91f;
        float x = striders[k].x + striders[k].v * dt * cosf(striders[k].way), y = striders[k].y + striders[k].v * dt * sinf(striders[k].way);
        if (s3d_sewer_at(x, y) >= 3 && !solid_at(s, x, y, 3.5f))
            striders[k].x = x, striders[k].y = y;
        else
            striders[k].way += 2.2f;
    }
}

static void step_sewer(const ct_scene *s, float dt)
{
    step_striders(s, dt);
    for (int k = 0; k < MAX_RINGS; k++)
        rings[k][2] += dt;
    for (int k = 0; k < MAX_DROPS; k++) {
        sewer_drop *d = &vault_drops[k];
        if (!d->on)
            continue;
        float was = d->t;
        d->t += dt;
        if (d->wet && was < DROP_FALL && d->t >= DROP_FALL)
            ring_at(d->x, d->y, d->big);
        d->on = d->t < DROP_FALL + (d->wet ? 0.6f : 3.2f);
    }
    for (int k = 0; k < MAX_LURKERS; k++)
        step_lurker(s, &lurkers[k], dt);
    if ((wait_drop -= dt) > 0)
        return;
    /* No beat to it: now two at once, now none for a while. */
    for (int k = 0; k < MAX_DROPS; k++) {
        sewer_drop *d = &vault_drops[k];
        if (d->on)
            continue;
        float x = look[0] + (rnd() - 0.5f) * 1.9f * reach_, y = look[2] + (rnd() - 0.5f) * 1.5f * reach_;
        int wet = s3d_sewer_at(x, y) >= 3;
        if (!wet && !floor_cell(s, (int)x >> 4, (int)y >> 4))
            return;   /* (another place, next time) */
        *d = (sewer_drop){.x = x, .y = y, .big = 0.45f + 0.55f * rnd(), .seed = rnd(), .on = 1, .wet = (uint8_t)wet};
        break;
    }
    wait_drop = -0.55f * logf(1 - 0.999f * rnd());
}

/* Dust and spores hang everywhere, next to unseen but where a light reaches:
   there they shine in its color, and the air itself a little. */
static void draw_motes(const ct_scene *s, const s3d_view *v)
{
    float at[24][3], col[24][3], far_[24];
    int n = 0;
    for (int k = 0; k < s->n_lights && n < 24; k++) {
        const ct_scene_light *l = &s->light[k];
        if (!l->reach || l->way == CT_LIGHT_MANHOLE || fabsf((float)l->x - look[0]) > reach_ + 70 || fabsf((float)l->y + look[1] - look[2]) > reach_ + 90)
            continue;
        place(s, l->x, l->y, l->h, at[n]);
        at[n][2] += 3;
        col[n][0] = (float)l->r / 255, col[n][1] = (float)l->g / 255, col[n][2] = (float)l->b / 255;
        far_[n++] = 0.72f * (float)l->reach;
    }
    for (int k = 0; k < s->n_lamps && n < 24; k++) {
        if (fabsf((float)s->lamp[k].x - look[0]) > reach_ + 70 || fabsf((float)s->lamp[k].y + look[1] - look[2]) > reach_ + 90)
            continue;
        static const float green[3] = {0.45f, 1.0f, 0.35f};
        place(s, s->lamp[k].x, s->lamp[k].y + 34, 30, at[n]);
        memcpy(col[n], green, sizeof green);
        far_[n++] = 44;
    }
    for (int k = 0; k < n; k++) {
        float A[3], C[3], p[3] = {at[k][0], at[k][1] - 0.12f * far_[k], at[k][2] + 0.10f * far_[k]};
        for (int i = 0; i < 3; i++)
            A[i] = 0.62f * far_[k] * v->right[i], C[i] = 0.62f * far_[k] * v->up[i];
        quad(Q_HALO, p, A, C, 0.075f, 0.62f * far_[k], 0.3f, col[k]);
    }
    for (int k = 0; k < 640; k++) {
        float a = fmodf(0.6180340f * (float)k, 1), b = fmodf(0.7548777f * (float)k, 1), c = fmodf(0.5698403f * (float)k, 1), t = clock_ + 90 * a;
        float wide = 2 * reach_ + 60, deep = 1.7f * reach_ + 60, p[3], lit = 0, sum[3] = {0, 0, 0};
        /* It sinks, slowly, and wafts to and fro as it does. */
        float turn_ = c - (0.011f + 0.012f * b) * t, high = 58 * (turn_ - floorf(turn_)), way = 6.28f * b;
        float x = a * wide + (6 + 5 * c) * sinf(0.21f * t + way) + 3 * lump(0.33f * t, b), z = b * deep + (4 + 3 * a) * sinf(0.17f * t + 2.1f * way) + 2 * lump(0.27f * t, c);
        /* (each in its own box of the place's: it stays where it is as the view moves) */
        x += wide * floorf((look[0] + 0.5f * wide - x) / wide), z += deep * floorf((look[2] + 0.5f * deep - z) / deep);
        high += 1.8f * sinf(0.39f * t + 3 * way);
        for (int j = 0; k < 110 && j < s->n_lights; j++) {   /* some always where the moon comes in */
            const ct_scene_light *l = &s->light[j];
            if (l->way != CT_LIGHT_MANHOLE)
                continue;
            float r = 0.72f * (float)l->reach * sqrtf(a);
            x = (float)l->x + 0.34f * high + r * cosf(6.28f * b) + 7 * sinf(0.19f * t + way), z = (float)l->y + look[1] - 0.10f * high + 0.8f * r * sinf(6.28f * b) + 4 * sinf(0.15f * t + way);
        }
        p[0] = x, p[1] = look[1] + 1 + high, p[2] = z;
        for (int j = 0; j < n; j++) {
            float d[3] = {p[0] - at[j][0], p[1] - at[j][1], p[2] - at[j][2]}, r = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), u = 1 - r / far_[j];
            /* (it shines down and out into the room) */
            if (u <= 0 || d[2] < -4)
                continue;
            u = u * (1.5f - u) * ease(0.55f + (d[2] - 0.5f * d[1]) / (r + 4));
            lit += u;
            for (int i = 0; i < 3; i++)
                sum[i] += u * col[j][i];
        }
        for (int j = 0; j < s->n_lights; j++) {   /* (and in the moon's beams, all the way up: hd2d_sunlight.h has how they lean) */
            const ct_scene_light *l = &s->light[j];
            float up = p[1] - look[1], dx = p[0] - (float)l->x - 0.34f * up, dz = p[2] - (float)l->y - look[1] + 0.10f * up, u = 1 - sqrtf(dx * dx + dz * dz) / (0.5f * (float)l->reach + 1);
            if (l->way != CT_LIGHT_MANHOLE || u <= 0)
                continue;
            u = ease(2.5f * u), lit += u;
            sum[0] += 0.62f * u, sum[1] += 0.78f * u, sum[2] += u;
        }
        int spore = k % 5 == 0;
        float amt = (0.014f + 1.0f * fminf(lit, 0.9f)) * (0.72f + 0.28f * sinf(0.9f * t + 20 * c)) * ease(0.15f * high) * ease(0.15f * (58 - high)) * (seen_ ? seen_(x, z - look[1]) : 1), r = spore ? 1.15f : 0.55f + 0.25f * b, A[3], C[3], tone[3];
        for (int i = 0; i < 3; i++) {
            A[i] = r * v->right[i], C[i] = r * v->up[i];
            tone[i] = lit > 0.01f ? fminf(0.25f + 0.85f * sum[i] / lit, 1) : 0.6f;
        }
        quad(Q_SPARK, p, A, C, amt, r, c, tone);
    }
}

static void draw_sewer(const ct_scene *s, const s3d_view *v, const float light[3])
{
    for (int k = 0; k < n_afloat; k++) {   /* what drifts about in it */
        float t = 0.05f * clock_ + 6.28f * afloat[k].seed, x = afloat[k].x + 5 * lump(t, afloat[k].seed), y = afloat[k].y + 4 * lump(0.8f * t, afloat[k].seed + 0.4f), p[3];
        static const float wet[3] = {0.58f, 0.58f, 0.52f};
        if (!in_view(x, y) || s3d_sewer_at(x, y) < 3)
            continue;
        place(s, x, y, 0.4f + 0.2f * sinf(1.3f * clock_ + 9 * afloat[k].seed), p);
        float r = 6.28f * afloat[k].seed + 0.25f * sinf(3 * t);
        lies(afloat[k].cell, p, cosf(r), sinf(r), 0.8f, seen_ ? seen_(x, y) : 1, wet);
    }
    for (int k = 0; k < n_striders; k++) {
        float x = striders[k].x, y = striders[k].y, p[3], show = calm * (seen_ ? seen_(x, y) : 1), w = striders[k].ring;
        if (!in_view(x, y) || show < 0.02f)
            continue;
        place(s, x, y, 0.45f, p);
        static const float ink[3] = {0.55f, 0.50f, 0.45f};
        if (w < 0.7f)
            quad(Q_RING, p, (const float[3]){1.5f + 5 * w, 0, 0}, (const float[3]){0, 0, -1.3f - 4 * w}, 0.16f * (1 - w / 0.7f) * show, 1.5f + 5 * w, striders[k].seed, white);
        p[1] += 0.3f;
        lies(C_STRIDER, p, cosf(striders[k].way), sinf(striders[k].way), 0.62f, 0.9f * show, ink);
    }
    for (int k = 0; k < n_piles; k++) {   /* flies: round and round, then one sits */
        float show = calm * (seen_ ? seen_(piles[k].x, piles[k].y) : 1);
        if (!piles[k].flies || show < 0.02f || !in_view(piles[k].x, piles[k].y))
            continue;
        for (int j = 0; j < piles[k].flies; j++) {
            float own = fmodf(piles[k].seed * 7 + 0.618f * (float)j, 1), t = clock_ * (1.6f + own) + 20 * own, sit = ease(2.5f * sinf(0.35f * t + 9 * own) - 1.3f), p[3];
            place(s, piles[k].x, piles[k].y, 0, p);
            p[0] += (1 - 0.5f * sit) * 10 * lump(2.1f * t * (1 - 0) , own);
            p[1] += 5 + (1 - sit) * (7 + 6 * lump(2.9f * t, own + 0.3f));
            p[2] += 1.5f + (1 - sit) * 5 * lump(2.4f * t, own + 0.6f);
            static const float ink[3] = {0.10f, 0.11f, 0.12f};
            dot(v, p, 0.48f, 0.95f * show, ink);
        }
    }
    if (s->cat[0]) {   /* (bald in patches, one eye gone white; it has company) */
        float p[3], t = clock_, show = seen_ ? seen_(s->cat[0], s->cat[1]) : 1;
        place(s, s->cat[0], s->cat[1], 0, p);
        walker(v, light, sinf(1.9f * t) * sinf(0.43f * t) > 0.62f ? C_CAT2 : C_CAT, 1, p, 1, 0, 0);
        for (int j = 0; j < 4; j++) {
            float own = 0.23f * (float)j + 0.1f, u = t * (1.7f + own), q[3] = {p[0] + 9 * lump(2.3f * u, own), p[1] + 11 + 6 * lump(2.9f * u, own + 0.3f), p[2] + 2 + 4 * lump(2.1f * u, own + 0.6f)};
            static const float ink[3] = {0.10f, 0.11f, 0.12f};
            dot(v, q, 0.45f, 0.95f * show * calm, ink);
        }
    }
    for (int k = 0; k < s->n_lights; k++) {   /* what burns, and what it burns in */
        const ct_scene_light *l = &s->light[k];
        float p[3], a[3], c[3], show = seen_ ? seen_(l->x, l->y) : 1;
        if (l->way != CT_LIGHT_SCONCE || show < 0.02f || !in_view(l->x, l->y))
            continue;
        place(s, l->x, l->y, 23.0f, p);   /* (a drum is solid: scene3d_things.h) */
        for (int i = 0; i < 3; i++)
            a[i] = 3.5f * v->right[i], c[i] = i == 1 ? 5.5f : 0;
        p[2] -= 1.6f;
        picture(C_TORCH, p, a, c, show, white);
    }
    draw_motes(s, v);
    for (int k = 0; k < MAX_DROPS; k++) {
        const sewer_drop *d = &vault_drops[k];
        if (!d->on)
            continue;
        float p[3], show = seen_ ? seen_(d->x, d->y) : 1, u = d->t / DROP_FALL, big = 0.7f + 0.5f * d->big;
        place(s, d->x, d->y, 0, p);
        if (u < 1) {
            p[1] += 96 * (1 - u * u);
            quad(Q_DROP, p, (const float[3]){0.45f * big, 0, 0}, (const float[3]){0, (1.0f + 2.2f * u) * big, 0}, 0.65f * show * ease(4 * u), 0.5f, d->seed, white);
            continue;
        }
        float w = d->t - DROP_FALL;
        if (!d->wet) {   /* a dark spot on the stone that dries */
            float r = (1.4f + 2.2f * ease(8 * w)) * big, g[3] = {p[0], p[1] + 0.35f, p[2]};
            quad(Q_SHADE + 1, g, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -0.8f * r}, 0.42f * (1 - ease(w / 3.2f)) * show, 1, 0, white);
        }
        int n = d->wet ? 3 : 6;
        float up = d->wet ? 26 : 15, out = d->wet ? 7 : 17;
        for (int j = 0; j < n && w < 0.5f; j++) {   /* its crown */
            float own = fmodf(7.3f * d->seed + 0.61f * (float)j, 1), a = 6.28f * ((float)j + 0.6f * own) / (float)n;
            float q[3] = {p[0] + out * (0.5f + 0.7f * own) * w * cosf(a), p[1] + 0.4f + (up * (0.7f + 0.6f * own) - 78 * w) * w, p[2] + 0.8f * out * (0.5f + 0.7f * own) * w * sinf(a)};
            if (q[1] > p[1])
                quad(Q_DROP, q, (const float[3]){0.4f * big, 0, 0}, (const float[3]){0, 0.5f * big, 0}, 0.65f * show, 0.4f, d->seed, white);
        }
    }
    /* What runs out of the pipes: threads of it in the air, and what it throws up. */
    float at_[10][4];
    for (int k = s3d_sewer_spills(at_, 10) - 1; k >= 0; k--) {
        float p[3], show = seen_ ? seen_(at_[k][0], at_[k][1]) : 1;
        if (fabsf(at_[k][0] - look[0]) > reach_ + 40 || fabsf(at_[k][1] - look[2]) > reach_ + 60)
            continue;
        place(s, at_[k][0], at_[k][1] + 1, 0, p);
        for (int j = 0; j < 16; j++) {
            float turn = 1.5f * clock_ + 0.618f * (float)j + 0.37f * (float)k, u = turn - floorf(turn), w = 0.62f * u;
            float own = (float)(number((uint32_t)floorf(turn), (uint32_t)j, (uint32_t)k) >> 8) / 16777216.0f, a = 6.28f * fmodf(own * 17, 1), out = 5 + 13 * own;
            float q[3] = {p[0] + 1.5f * cosf(a) + out * w * cosf(a), p[1] + 0.3f + (17 + 15 * own - 62 * w) * w, p[2] + 0.5f * sinf(a) + fabsf(0.9f * out * w * sinf(a))};
            if (q[1] > p[1])
                quad(Q_DROP, q, (const float[3]){0.42f, 0, 0}, (const float[3]){0, 0.55f, 0}, 0.50f * show * (1 - u * u), 0.4f, own, white);
        }
    }
    for (int k = 0; k < MAX_LURKERS; k++) {   /* its brow, over the water from eye to eye */
        const lurker *l = &lurkers[k];
        if (!l->on || l->up < 0.02f)
            continue;
        float show = seen_ ? seen_(l->x, l->y) : 1, p[3], a[3], c[3], size = 0.95f + 0.2f * l->seed;
        int cell = l->blink < 0 ? C_LURK2 : C_LURK;
        place(s, l->x, l->y, 0.3f, p);
        /* Row by row out of the water: the lids, the eyes below them, then the bridge between. */
        float rows = ceilf((float)art_h[cell] * l->up), h = 0.5f * size * rows;
        for (int i = 0; i < 3; i++) {
            a[i] = 0.5f * size * (float)art_w[cell] * v->right[i];
            c[i] = h * v->up[i];
            p[i] += (h - 0.5f + 0.25f * sinf(1.1f * l->t) * l->up) * v->up[i];
        }
        static const float ink[3] = {0.62f, 0.66f, 0.62f};   /* (wet, in the dark) */
        quad(Q_BEAST, p, a, c, show, (float)art_w[cell] + 32 * rows, (float)cell, ink);
    }
}

/* For the shader: rings (x, y, age, strength), and who swims there (x, y, the
   way it goes, how much of a wake). */
int s3d_sewer_stir(float ring[][4], int most, float wake[][4], int *n_wake)
{
    int n = 0;
    *n_wake = 0;
    if (!now || !now->sewer)
        return 0;
    for (int k = 0; k < MAX_RINGS && n < most; k++)
        if (rings[k][3] > 0 && rings[k][2] < 2.6f)
            memcpy(ring[n++], rings[k], sizeof rings[k]);
    for (int k = 0; k < MAX_LURKERS; k++)
        if (lurkers[k].on && lurkers[k].up > 0.02f) {
            const lurker *l = &lurkers[k];
            memcpy(wake[(*n_wake)++], (const float[4]){l->x, l->y, l->way, 0.99f * l->up + floorf(10 * l->going)}, 4 * sizeof(float));
        }
    return n;
}
