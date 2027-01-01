/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d_life.c: what the air carries. Where the ground is sand, a
 * whirl of it now and then, gusts that roll dust along, dust under running
 * feet, and sand that trickles from a cave's roof; in caves, spores: a
 * mushroom gives off a cloud of them at times, and when one brushes past. */
enum { Q_GLOOM = 45, Q_GLOOM_POOL = 46, Q_GLOOM_ARCH = 47, Q_GLOOM_LINE = 48, Q_GLOOM_STRAND = 49, Q_GLOOM_FOG = 50, Q_MIST = 51, Q_DUST = 13, Q_WHIRL = 14, Q_TRICKLE = 15, MAX_PUFFS = 260, MAX_TRICKLES = 3 };
typedef struct { float x, y, z, vx, vy, vz, t, life, size, amt, seed, col[3]; uint8_t spore; } puff;
static puff puffs[MAX_PUFFS];
static int next_puff;
static struct { int on; float x, z, way, t, life, size, col[3]; } devil;
static struct { float x, y, wait, t, col[3]; } trickle[MAX_TRICKLES];
static int n_trickles;
static float wait_devil, wait_gust, wait_spores, last_xy[CT_SCENE_MAX_OBJECTS][2], run_[CT_SCENE_MAX_OBJECTS];

static int sandy(const float *c)
{
    return c[0] > 0.42f && c[0] > c[1] && c[1] > c[2] + 0.03f && c[1] > 0.68f * c[0] && c[0] - c[2] > 0.10f && c[0] - c[2] < 0.46f;
}
/* Dust's color there, or 0: none rises from that. In a world's coordinates
   z is south; in a place it is the map's y. */
static int dusty(const ct_scene *s, float x, float z, float *col)
{
    if (s->mode == CT_SCENE_WORLD) {
        int k = s3d_world_sand(x, z, col);
        return k == 1 || (k == 2 && s->climate == CT_CLIMATE_RUINED);
    }
    return x > 24 && z > 24 && x < (float)(16 * s->map_w - 24) && z < (float)(16 * s->map_h - 24) && floor_cell(s, (int)x >> 4, (int)z >> 4) &&
           !s3d_is_water((int)x, (int)z) && ground_mean(s, x, z, col) && sandy(col);
}
/* Open desert, and that all round: not a beach, a yard, a path or a floor of
   the same color. Whirls and rolling dust are only there. */
static int desert(const ct_scene *s, float x, float z, float *col)
{
    if (s->mode != CT_SCENE_WORLD)
        return s->desert && dusty(s, x, z, col);
    float c[3];
    for (int k = 0; k < 49 && s->climate == CT_CLIMATE_FAIR; k++)
        if (s3d_world_sand(x + 8.0f * (float)(k % 7 - 3), z + 8.0f * (float)(k / 7 - 3), c) != 1)
            return 0;
    return s->climate == CT_CLIMATE_FAIR && s3d_world_sand(x, z, col) == 1;
}
/* In the air it is paler than where it lies. */
static void airy(const float *c, float *out)
{
    static const float pale[3] = {1.0f, 0.93f, 0.78f};
    for (int i = 0; i < 3; i++)
        out[i] = fminf(0.62f * c[i] + 0.44f * pale[i], 0.92f) * (now->mode == CT_SCENE_WORLD && now->climate == CT_CLIMATE_RUINED ? 0.72f : 1.0f);
}
static void puff_at(float x, float y, float z, float vx, float vy, float vz, float life, float size, float amt, const float *col, int spore)
{
    puff *p = &puffs[next_puff++ % MAX_PUFFS];
    *p = (puff){x, y, z, vx, vy, vz, 0, life, size, amt, rnd(), {col[0], col[1], col[2]}, (uint8_t)spore};
}
static void puff_on(const ct_scene *s, float x, float z, float h, float vx, float vy, float vz, float life, float size, float amt, const float *col)
{
    float p[3] = {x, 0, z}, c[3];
    if (s->mode == CT_SCENE_WORLD)
        p[1] = s3d_world_height(x, z) + h;
    else
        place(s, x, z, h, p);
    airy(col, c);
    puff_at(p[0], p[1], p[2], vx, vy, vz, life, size, amt, c, 0);
}
static void spores_from(const ct_scene *s, const clutter *b, int n)
{
    static const float teal[3] = {0.42f, 1.0f, 0.80f}, pale[3] = {1.0f, 0.90f, 0.58f};
    float p[3];
    place(s, b->x, b->y, 4, p);
    for (int k = 0; k < n; k++) {
        float a = 6.28f * rnd(), v = 2 + 7 * rnd();
        puff_at(p[0], p[1] + 2 * rnd(), p[2], v * cosf(a), 5 + 9 * rnd(), 0.6f * v * sinf(a), 3.5f + 4 * rnd(), 1.3f + 0.9f * rnd(), 1, b->glows ? teal : pale, 1);
    }
}

/* Floor that is there to be seen, and level, under something eight pixels
   about: no wall, no edge, not the black past a room. */
static int floor_there(const ct_scene *s, float x, float y)
{
    float low = 99, high = -9, hue = 0;
    for (int k = 0; k < 5; k++) {
        float u = x + (float)(k == 1 ? -8 : k == 2 ? 8 : 0), w = y + (float)(k == 3 ? -7 : k == 4 ? 7 : 0), c[3];
        int cx = (int)u >> 4, cy = (int)w >> 4;
        if (u < 16 || w < 16 || cx >= s->map_w - 1 || cy >= s->map_h - 1)
            return 0;
        const ct_scene_cell *q = &s->cells[cy * CT_SCENE_MAX_CELLS + cx];
        if (q->cls != CT_CELL_FLOOR || q->flags & CT_CELL_EVENT || s3d_is_water((int)u, (int)w) || fabsf(s3d_floor_at(s, u, w) - s3d_floor_at(s, x, y)) > 1 ||
            !ground_mean(s, u, w, c) || c[0] + c[1] + c[2] < 0.16f || (seen_ && seen_(u, w) < 0.5f))
            return 0;
        for (int j = 0; j < 25; j++) {   /* (the filling past a room's walls is one plain color; a floor never is) */
            int q_ = s3d_color_at(s, (int)u + 3 * (j % 5) - 6, (int)w + 3 * (j / 5) - 6);
            float l = q_ < 0 ? 0 : (float)((q_ & 31) + (q_ >> 5 & 31) + (q_ >> 10 & 31));
            low = fminf(low, l), high = fmaxf(high, l);
            hue = fmaxf(hue, q_ < 0 ? 0 : (float)abs((q_ & 31) - (q_ >> 10 & 31)));
        }
        if (high - low < 3 && hue < 3)   /* (a carpet may be plain, but it is red) */
            return 0;
        low = 99, high = -9, hue = 0;
    }
    return level(s, x, y);
}

/* ---- what it is this time ---- */
static int air_is;
static float wind_[2], wind_way = 0.4f, wind_t;
static struct { float x, y, wait, blow; } vents_[4];
static int n_vents_;
enum { MAX_GLOOMS = 8 };   /* at a time */
enum { G_ONE, G_FORK, G_ARCH, G_TWINE, G_CURL, G_CROWN, G_LICKS, G_COUNT };
static float wait_gloom;
static struct { float x, y, t, life, tall, seed, bx, by; int form; } glooms[MAX_GLOOMS];   /* threads of the dark that rise out of the floor */
static int n_glooms;
static float up_[3] = {0, 0.7f, -0.7f}, breath[CT_SCENE_MAX_OBJECTS], look_way[CT_SCENE_MAX_OBJECTS];

int s3d_air_now(void) { return air_is; }
void s3d_wind(float w[2]) { w[0] = wind_[0], w[1] = wind_[1]; }
static void step_wind(const ct_scene *s, float dt)
{
    int out = s->mode == CT_SCENE_WORLD || s->sky;
    wind_t += dt;
    wind_way += 0.05f * dt * lump(0.05f * wind_t, 0.7f);
    float gust = 0.5f + 0.5f * lump(0.23f * wind_t, 0.15f), v = out ? 7 + 26 * gust * gust + 34 * ease(4 * lump(0.11f * wind_t, 0.4f) - 1.6f) : 0;
    float to[2] = {v * cosf(0.9f * sinf(wind_way)), 0.45f * v * sinf(0.9f * sinf(wind_way))};
    for (int i = 0; i < 2; i++)
        wind_[i] += (to[i] - wind_[i]) * 0.03f;
}
/* Fog along the ground, in so many of a hundred visits: of the dark in a
   wicked place, mist anywhere else; on a foggy day every other time. */
static int low_fog;
static int low_fog_chance(const ct_scene *s, uint32_t has)
{
    if (s->mode != CT_SCENE_FIELD || s->desert || s->sand || has & (CT_LIFE_COLD | CT_LIFE_SNOW) || s->vapor == CT_VAPOR_SNOW)
        return 0;
    return has & CT_LIFE_WISPS ? 8 : has & CT_LIFE_HUMID ? 20 : has & CT_LIFE_WOODS ? 15 : s->sky ? 5 : has & CT_LIFE_SPORES ? 4 : 0;
}
static void choose_air(const ct_scene *s, uint32_t seed)
{
    uint32_t has = s->life;
    int roll = (int)(number(s->map_id, seed, 31) % 100), is = AIR_CLEAR;
    if (s->mode != CT_SCENE_FIELD)
        is = AIR_CLEAR;
    else if (has & (CT_LIFE_COLD | CT_LIFE_SNOW) || s->vapor == CT_VAPOR_SNOW || (from_cold && (s->sky || s->mood == CT_MOOD_CAVE)))
        is = roll < 60 ? AIR_BREATH : AIR_CLEAR;
    else if (s->sky)
        is = roll < 24 ? AIR_CLOUDS : roll < 34 ? AIR_FOG : roll < 50 && has & (CT_LIFE_LEAVES | CT_LIFE_RED_LEAVES) ? AIR_LEAVES : AIR_CLEAR;
    else if (has & CT_LIFE_FUMES && roll < 22)
        is = AIR_FUMES;
    else if (has & CT_LIFE_STEAM && roll < 62)
        is = roll >= 28 || has & CT_LIFE_FUMES ? AIR_STEAM : AIR_CLEAR;
    else if (has & (CT_LIFE_SPORES | CT_LIFE_DUST | CT_LIFE_ASH) && roll >= 60)
        is = AIR_MOTES;
    if (s->desert && is == AIR_FOG)     /* (as dry as it gets) */
        is = AIR_CLEAR;
    int chance = low_fog_chance(s, has);
    chance = chance && is == AIR_FOG ? 50 : chance;
    low_fog = (int)(number(s->map_id, seed, 47) % 100) < chance;
    air_is = !low_fog || is == AIR_FOG ? is : has & CT_LIFE_WISPS ? AIR_WISPS : AIR_MIST;
    const char *test = getenv("CT_HD2D_AIR");
    if (test)
        air_is = atoi(test), low_fog = air_is == AIR_FOG || air_is == AIR_MIST || air_is == AIR_WISPS;
    if (s->desert && (air_is == AIR_FOG || air_is == AIR_MIST))
        air_is = AIR_CLEAR;
    if (air_is == AIR_WISPS && !(has & CT_LIFE_WISPS))   /* only ever in the wicked places */
        air_is = AIR_CLEAR;
}
/* A few about the view: those left far behind are forgotten for others. */
static int about_here(const ct_scene *s, float *x, float *y)
{
    *x = look[0] + (2 * rnd() - 1) * fminf(reach_, 190), *y = look[2] - look[1] + (2 * rnd() - 1) * 110;
    return *x > 16 && *y > 16 && *x < (float)(16 * s->map_w - 16) && *y < (float)(16 * s->map_h - 16) && (!seen_ || seen_(*x, *y) > 0.5f);
}
static void find_vents(const ct_scene *s)
{
    for (int k = 0; k < n_vents_; k++)
        if (fabsf(vents_[k].x - look[0]) > reach_ + 130 || fabsf(vents_[k].y + look[1] - look[2]) > 260)
            vents_[k--] = vents_[--n_vents_];
    for (int k = 0; k < 6 && n_vents_ < 3; k++) {
        float px, py, c[3];
        if (!about_here(s, &px, &py))
            continue;
        int x = (int)px >> 4, y = (int)py >> 4, ok = x > 0 && y > 0 && !blocked(s, x, y) && !s3d_is_water((int)px, (int)py) && ground_mean(s, px, py, c) && c[0] + c[1] + c[2] > 0.36f;
        ok = ok && (air_is == AIR_FUMES || blocked(s, x, y - 1));
        for (int j = 0; j < n_vents_ && ok; j++)
            ok = fabsf(vents_[j].x - px) + fabsf(vents_[j].y - py) > 130;
        if (ok)
            vents_[n_vents_].x = px, vents_[n_vents_].y = air_is == AIR_FUMES ? py : 16.0f * (float)y + 3, vents_[n_vents_].blow = 0, vents_[n_vents_++].wait = 1 + 6 * rnd();
    }
}
#include "scene3d_fog.h"
static void step_airs(const ct_scene *s, float dt)
{
    static const float steam[3] = {0.86f, 0.90f, 0.94f}, sick[3] = {0.66f, 0.80f, 0.38f};
    float p[3];
    if ((air_is == AIR_STEAM || air_is == AIR_FUMES) && bits_age > 60)
        find_vents(s);
    for (int k = 0; k < n_vents_; k++) {
        if (fabsf(vents_[k].x - look[0]) > reach_ + 40 || (seen_ && seen_(vents_[k].x, vents_[k].y) < 0.5f))
            continue;
        place(s, vents_[k].x, vents_[k].y, 2, p);
        if (air_is == AIR_FUMES) {
            if (rnd() < 0.035f)
                puff_at(p[0] + 26 * (rnd() - 0.5f), p[1] + 2, p[2] + 16 * (rnd() - 0.5f), 5 * (rnd() - 0.5f), 3 + 3 * rnd(), 3 * (rnd() - 0.5f), 4.5f + 2 * rnd(), 13 + 7 * rnd(), 0.34f, sick, 0);
            continue;
        }
        if ((vents_[k].wait -= dt) < 0)
            vents_[k].blow = 1.0f + 1.3f * rnd(), vents_[k].wait = 7 + 12 * rnd();
        if ((vents_[k].blow -= dt) > 0 && rnd() < 0.5f)   /* out of the wall, and up */
            puff_at(p[0] + 2 * (rnd() - 0.5f), p[1] + 1, p[2] - 3, 9 * (rnd() - 0.5f), 30 + 12 * rnd(), 5 + 4 * rnd(), 1.1f + 0.7f * rnd(), 6 + 4 * rnd(), 0.60f, steam, 0);
    }
    for (int k = 0; air_is == AIR_BREATH && k < s->n_objects && k < 3; k++) {
        if (!s->object[k].n_pieces || (breath[k] += dt * (1 + 0.05f * (float)k)) < 3.1f)
            continue;
        if (breath[k] > 3.45f)
            breath[k] = 0.5f * rnd();
        else if (rnd() < 0.4f) {
            place(s, (float)s->object[k].x, (float)s->object[k].y, 0, p);
            p[1] += 20.5f / fmaxf(up_[1], 0.5f);   /* (the mouth: they are drawn that much taller) */
            puff_at(p[0] + 4 * (look_way[k] == 0 ? 0.8f : look_way[k]), p[1], p[2] + 3, 9 * look_way[k] + 0.3f * wind_[0], 3.5f, look_way[k] == 0 ? 5 : 1, 0.9f + 0.4f * rnd(), 2.8f + 1.4f * rnd(), 0.48f, steam, 0);
        }
    }
    if (fog_here() && bits_age > 10)
        fog_step(s, dt);
    if (air_is != AIR_WISPS)
        return;
    for (int k = 0; k < n_glooms; k++)
        if ((glooms[k].t += 1.25f * dt) > glooms[k].life || fabsf(glooms[k].x - look[0]) > reach_ + 60 || fabsf(glooms[k].y + look[1] - look[2]) > 190)
            glooms[k--] = glooms[--n_glooms];
    /* One by one, anywhere on the floor there is, each of another kind than those about. */
    if ((wait_gloom -= dt) > 0 || n_glooms >= MAX_GLOOMS || bits_age < 30 || calm < 0.5f)
        return;
    for (int tries = 0; tries < 24; tries++) {
        float px, py, bx, by;
        if (!about_here(s, &px, &py) || fabsf(px - look[0]) > reach_ || !floor_there(s, px, py))
            continue;
        int ok = 1, form = (int)(rnd() * G_COUNT) % G_COUNT;
        for (int turn = 0, again = 1; turn < G_COUNT && again; turn++) {
            again = 0;
            for (int j = 0; j < n_glooms; j++)
                again |= glooms[j].form == form;
            form = again ? (form + 1) % G_COUNT : form;
        }
        bx = px, by = py;
        if (form == G_ARCH) {   /* (floor for both its feet) */
            bx += (rnd() < 0.5f ? -1.0f : 1.0f) * (22 + 22 * rnd()), by += 12 * (rnd() - 0.5f);
            ok = floor_there(s, bx, by) && fabsf(s3d_floor_at(s, bx, by) - s3d_floor_at(s, px, py)) < 1;
        }
        float mx = 0.5f * (px + bx), my = 0.5f * (py + by);
        for (int j = 0; j < n_glooms && ok; j++)
            ok = fabsf(0.5f * (glooms[j].x + glooms[j].bx) - mx) + 1.4f * fabsf(0.5f * (glooms[j].y + glooms[j].by) - my) > 50;
        for (int j = 0; j < s->n_objects && ok; j++)
            ok = !s->object[j].n_pieces || fabsf((float)s->object[j].x - mx) > 16 + 0.5f * fabsf(bx - px) || fabsf((float)s->object[j].y - my) > 16;
        if (!ok)
            continue;
        glooms[n_glooms].x = px, glooms[n_glooms].y = py, glooms[n_glooms].bx = bx, glooms[n_glooms].by = by, glooms[n_glooms].form = form;
        glooms[n_glooms].t = 0, glooms[n_glooms].seed = rnd(), glooms[n_glooms].life = (form == G_ARCH ? 12.0f : 8.5f) + 4 * rnd();
        glooms[n_glooms++].tall = form == G_CROWN ? 17 + 9 * rnd() : form == G_LICKS ? 15 + 8 * rnd() : form == G_ARCH ? 20 + 14 * rnd() : 26 + 20 * rnd();
        wait_gloom = n_glooms < 5 ? 0.2f + 0.5f * rnd() : 0.5f + 2.2f * rnd();
        return;
    }
    wait_gloom = 0.3f;
}

static void air_reset(void)
{
    choose_air(now, place_seed);
    was_cold = now->mode == CT_SCENE_FIELD && (now->life & (CT_LIFE_COLD | CT_LIFE_SNOW) || now->vapor == CT_VAPOR_SNOW);
    n_vents_ = n_glooms = 0;
    fog_clear();
    memset(puffs, 0, sizeof puffs);
    memset(run_, 0, sizeof run_);
    devil.on = n_trickles = 0;
    wait_devil = 2 + 9 * rnd();
    wait_gust = 1.5f + 6 * rnd();
    wait_spores = 3 + 6 * rnd();
}
static void find_trickles(const ct_scene *s)
{
    for (int k = 0; k < n_trickles; k++)
        if (fabsf(trickle[k].x - look[0]) > reach_ + 130 || fabsf(trickle[k].y + look[1] - look[2]) > 260)
            trickle[k--] = trickle[--n_trickles];
    for (int k = 0; k < 4 && n_trickles < 2; k++) {
        float x, y, c[3];
        if (!about_here(s, &x, &y) || !dusty(s, x, y, c) || !level(s, x, y) || (n_trickles && fabsf(trickle[0].x - x) + fabsf(trickle[0].y - y) < 150))
            continue;
        trickle[n_trickles].x = x, trickle[n_trickles].y = y, trickle[n_trickles].t = 99;
        trickle[n_trickles].wait = 2 + 14 * rnd();
        memcpy(trickle[n_trickles++].col, c, sizeof c);
    }
}

static void step_air(const ct_scene *s, float dt)
{
    int world = s->mode == CT_SCENE_WORLD, field = s->mode == CT_SCENE_FIELD && !s->vista && !s->front;
    step_wind(s, dt);
    if (!world && !field)
        return;
    float col[3], scale = world ? 0.42f : 1.0f, side = fminf(reach_, world ? 120.0f : 170.0f), lift = world ? 0 : look[1];
    for (int k = 0; k < MAX_PUFFS; k++) {
        puff *p = &puffs[k];
        if (p->t >= p->life)
            continue;
        p->t += dt;
        float drag = p->spore ? 0.988f : 0.985f;
        p->vx *= drag, p->vz *= drag;
        p->vy = p->spore ? p->vy * 0.99f + 0.02f * lump(0.8f * p->t, p->seed) : p->vy * 0.98f;
        if (!p->spore)   /* the wind takes it along */
            p->x += 0.35f * wind_[0] * dt, p->z += 0.35f * wind_[1] * dt;
        p->x += p->vx * dt + (p->spore ? 0.05f * lump(0.9f * p->t, p->seed) : 0);
        p->y += p->vy * dt;
        p->z += p->vz * dt + (p->spore ? 0.04f * lump(0.7f * p->t, p->seed + 0.3f) : 0);
    }
    /* A whirl, one at a time. */
    if (!devil.on && dry > 0.6f && (wait_devil -= dt) < 0) {
        float x = look[0] + (2 * rnd() - 1) * side, z = look[2] - lift + (2 * rnd() - 1) * 0.6f * side;
        wait_devil = 0.4f;
        if (desert(s, x, z, col) && (world || (level(s, x, z) && seen_(x, z) > 0.5f))) {
            devil.on = 1, devil.x = x, devil.z = z, devil.way = 6.28f * rnd(), devil.t = 0;
            devil.life = 7 + 8 * rnd(), devil.size = scale * (0.7f + 0.6f * rnd());
            memcpy(devil.col, col, sizeof col);
        }
    }
    if (devil.on) {
        devil.t += dt;
        devil.way += 0.02f * lump(0.5f * devil.t, 0.3f);
        float v = 17 * scale * dt, x = devil.x + v * cosf(devil.way), z = devil.z + 0.7f * v * sinf(devil.way);
        float fx = devil.x + 14 * scale * cosf(devil.way), fz = devil.z + 14 * scale * sinf(devil.way);
        if (desert(s, fx, fz, col))
            devil.x = x, devil.z = z;
        else
            devil.way += 0.09f;   /* it turns where the sand ends */
        for (int i = 0; i < 3; i++)
            if (dusty(s, devil.x, devil.z, col))
                devil.col[i] += 0.05f * (col[i] - devil.col[i]);
        float on = ease(devil.t / 1.6f) * ease((devil.life - devil.t) / 2);
        if (rnd() < 0.16f * on) {   /* dust thrown out at its foot */
            float a = 6.28f * rnd();
            puff_on(s, devil.x + 4 * devil.size * cosf(a), devil.z + 3 * devil.size * sinf(a), 2 * scale, 13 * scale * cosf(a), 4 * scale, 9 * scale * sinf(a),
                    1.1f + 0.7f * rnd(), 5.5f * devil.size, 0.34f * on, devil.col);
        }
        if (devil.t > devil.life)
            devil.on = 0, wait_devil = (world ? 16.0f : 22.0f) + 34 * rnd();
    }
    /* A gust rolls dust along, low over the ground. */
    if (dry > 0.6f && (wait_gust -= dt) < 0) {
        float x = look[0] - side * (0.2f + 0.8f * rnd()), z = look[2] - lift + (2 * rnd() - 1) * 0.55f * side;
        wait_gust = 0.3f;
        if (desert(s, x, z, col)) {
            for (int k = 0; k < 12; k++) {
                float u = x + 46 * scale * (rnd() - 0.5f), w = z + 22 * scale * (rnd() - 0.5f), v = (34 + 22 * rnd() + 0.5f * wind_[0]) * scale;
                if (desert(s, u, w, col) && (world || seen_(u, w) > 0.5f))
                    puff_on(s, u, w, 3 * scale, v, (1.0f + 2 * rnd()) * scale, 4 * (rnd() - 0.5f) * scale, 2.6f + 1.8f * rnd(), (9 + 7 * rnd()) * scale, 0.26f, col);
            }
            wait_gust = (world ? 11.0f : 14.0f) + 20 * rnd();
        }
    }
    if (!field)
        return;
    step_airs(s, dt);
    /* Under feet that run over it; and who brushes past a mushroom. */
    for (int k = 0; k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++) {
        float x = (float)s->object[k].x, y = (float)s->object[k].y, d = fabsf(x - last_xy[k][0]) + fabsf(y - last_xy[k][1]);
        if (d > 0.3f && d < 9)
            look_way[k] = x > last_xy[k][0] + 0.2f ? 1.0f : x < last_xy[k][0] - 0.2f ? -1.0f : 0.0f;
        last_xy[k][0] = x, last_xy[k][1] = y;
        if (!s->object[k].n_pieces || d < 0.5f || d > 9)
            continue;
        if ((run_[k] += d) > 13) {
            run_[k] = 0;
            if (dusty(s, x, y, col))
                puff_on(s, x + 3 * (rnd() - 0.5f), y - 1, 1.5f, 5 * (rnd() - 0.5f), 5, 0, 0.7f + 0.4f * rnd(), 4 + 2 * rnd(), 0.34f, col);
            for (int j = 0; j < n_bits; j++)
                if ((bits[j].cell == C_CAP || bits[j].cell == C_SHROOM) && fabsf(bits[j].x - x) < 15 && fabsf(bits[j].y - y) < 11)
                    spores_from(s, &bits[j], 5);
        }
    }
    if (n_bits && (wait_spores -= dt) < 0) {
        const clutter *b = &bits[(int)(rnd() * (float)n_bits) % n_bits];
        wait_spores = 0.05f;   /* (till it meets one that is in sight) */
        if ((b->cell == C_CAP || b->cell == C_SHROOM) && fabsf(b->x - look[0]) < reach_ && fabsf(b->y + look[1] - look[2]) < reach_)
            spores_from(s, b, 14 + (int)(12 * rnd())), wait_spores = 9 + 14 * rnd();
    }
    if (s->mood == CT_MOOD_CAVE && bits_age > 60)
        find_trickles(s);
    for (int k = 0; k < n_trickles; k++) {
        trickle[k].t += dt;
        if ((trickle[k].wait -= dt) < 0)
            trickle[k].t = 0, trickle[k].wait = 14 + 24 * rnd();
        if (trickle[k].t > 0.5f && trickle[k].t < 5.5f && rnd() < 0.09f) {
            float a = 6.28f * rnd();
            puff_on(s, trickle[k].x, trickle[k].y, 2, 8 * cosf(a), 3, 5 * sinf(a), 1 + 0.6f * rnd(), 5, 0.30f, trickle[k].col);
        }
    }
}

/* A thread of the dark. First a round puddle opens on the floor; out of that
   a thin flame climbs, on a mesh that curls (drops.vert moves it, drops.frag
   cuts it out), lets go and thins away above; the puddle closes. */
static void gloom_puddle(const float p[3], float open, float r, float show, float seed)
{
    if (open > 0.02f)
        quad(Q_GLOOM_POOL, (const float[3]){p[0], p[1] + 0.5f, p[2]}, (const float[3]){2.2f * r, 0, 0}, (const float[3]){0, 0, -2.2f * r}, show, 2.2f * r, seed, (const float[3]){open * r, 0, 0});
}
static void gloom_flame(const s3d_view *v, const float p[3], float from, float tall, float on, float seed, float up, float open, int fork)
{
    enum { HIGH = 14 };
    static const signed char at[6][2] = {{0, 1}, {1, 1}, {0, 0}, {0, 0}, {1, 1}, {1, 0}};
    float wide = 8.0f;
    if (on < 0.01f)
        return;
    for (int c = 0; c < HIGH && nq < MAX_Q; c++, nq++)
        for (int i = 0; i < 6; i++) {
            float a = 2 * (float)at[i][0] - 1, h = (float)(c + at[i][1]) / HIGH, w = a * wide, y = from + h * tall;
            quads[6 * nq + i] = (s3d_drop){p[0] + w * v->right[0] + y * v->up[0], p[1] + w * v->right[1] + y * v->up[1], p[2] + w * v->right[2] + y * v->up[2],
                                           a, 2 * h - 1, on, (float)fork, seed, Q_GLOOM, tall, up, open};
        }
}
/* One along a line of points, LINE + 1 of them from its foot up. */
enum { LINE = 20 };
static void gloom_strand(const s3d_view *v, float (*line)[3], float on, float tall, float seed, float up, float open)
{
    static const signed char at[6][2] = {{0, 1}, {1, 1}, {0, 0}, {0, 0}, {1, 1}, {1, 0}};
    float side[LINE + 1][3];
    if (on < 0.01f)
        return;
    for (int k = 0; k <= LINE; k++) {
        const float *p = line[k > 0 ? k - 1 : 0], *q = line[k < LINE ? k + 1 : LINE];
        float x = 0, y = 0;
        for (int i = 0; i < 3; i++)
            x += (q[i] - p[i]) * v->right[i], y += (q[i] - p[i]) * v->up[i];
        float l = sqrtf(x * x + y * y) + 1e-4f;
        for (int i = 0; i < 3; i++)
            side[k][i] = 5.0f * (y * v->right[i] - x * v->up[i]) / l;
    }
    for (int c = 0; c < LINE && nq < MAX_Q; c++, nq++)
        for (int i = 0; i < 6; i++) {
            int k = c + at[i][1];
            float w = 2 * (float)at[i][0] - 1;
            quads[6 * nq + i] = (s3d_drop){line[k][0] + w * side[k][0], line[k][1] + w * side[k][1], line[k][2] + w * side[k][2],
                                           w, 2 * (float)k / LINE - 1, on, 0, seed, Q_GLOOM_STRAND, tall, up, open};
        }
}
/* An arch's middle line, 0 to 1 from foot to foot; it sways, its feet don't. */
static void arch_at(const s3d_view *v, const float a[3], const float b[3], float tall, float seed, float k, float p[3])
{
    float hump = powf(fmaxf(sinf(3.14159f * k), 0), 0.72f), o = 40 * seed, t = 0.69f * clock_;
    float x = hump * fminf(tall / 14, 1) * (3.2f * sinf(3.3f * k - 1.1f * t + o) + 1.6f * sinf(8.5f * k + 1.7f * t + 2 * o) + 7 * (seed - 0.5f));
    float y = hump * (tall + 2.2f * fminf(tall / 14, 1) * sinf(5.0f * k - 1.4f * t + o)) + 1.1f * fminf(tall / 14, 1) * hump * sinf(13.0f * k - 2.3f * t + o);
    for (int i = 0; i < 3; i++)
        p[i] = a[i] + k * (b[i] - a[i]) + x * v->right[i] + y * v->up[i];
}
/* One puddle draws out into a line, the line parts into two; what was the line
   lifts off the floor between them, an arch; as that fades, flames come off it. */
static void draw_arch(const ct_scene *s, const s3d_view *v, int n, float show)
{
    enum { LONG = 30 };
    static const signed char at[6][2] = {{0, 1}, {1, 1}, {0, 0}, {0, 0}, {1, 1}, {1, 0}};
    float u = glooms[n].t / glooms[n].life, seed = glooms[n].seed, tall = glooms[n].tall, a[3], b[3], line[LONG + 1][3], side[LONG + 1][3], wide = 5.0f;
    place(s, glooms[n].x, glooms[n].y, 0, a);
    place(s, glooms[n].bx, glooms[n].by, 0, b);
    float far_ = ease((u - 0.09f) / 0.21f), parted = ease((u - 0.20f) / 0.13f), r = (2.3f + 1.2f * seed) * ease(u / 0.09f) * (1.25f - 0.35f * far_) * ease((0.58f - u) / 0.22f);
    float m[3], A[3], C[3], dx = 0.5f * (b[0] - a[0]), dz = 0.5f * (b[2] - a[2]), len = sqrtf(dx * dx + dz * dz) + 1e-3f, L = len + 9;
    for (int i = 0; i < 3; i++)
        m[i] = 0.5f * (a[i] + b[i]);
    for (int i = 0; i < 3; i++)   /* (both ends go out from the middle) */
        a[i] = m[i] + far_ * (a[i] - m[i]), b[i] = m[i] + far_ * (b[i] - m[i]);
    m[1] += 0.5f;
    A[0] = L * dx / len, A[1] = 0, A[2] = L * dz / len, C[0] = 9 * dz / len, C[1] = 0, C[2] = -9 * dx / len;
    if (r > 0.1f)
        quad(Q_GLOOM_LINE, m, A, C, show, L, seed, (const float[3]){r, far_ * len, parted});
    float grown = ease((u - 0.19f) / 0.26f), torn = ease((u - 0.60f) / 0.38f), on = show * ease((u - 0.17f) / 0.08f) * ease((1 - u) / 0.38f), rise = 7 * torn;
    if (grown <= 0)
        return;
    for (int k = 0; k <= LONG; k++) {
        arch_at(v, a, b, tall * grown, seed, (float)k / LONG, line[k]);
        for (int i = 0; i < 3; i++)
            line[k][i] += rise * v->up[i];
    }
    for (int k = 0; k <= LONG; k++) {   /* across it, as it is seen */
        const float *p = line[k > 0 ? k - 1 : 0], *q = line[k < LONG ? k + 1 : LONG];
        float x = 0, y = 0;
        for (int i = 0; i < 3; i++)
            x += (q[i] - p[i]) * v->right[i], y += (q[i] - p[i]) * v->up[i];
        float l = sqrtf(x * x + y * y) + 1e-4f;
        for (int i = 0; i < 3; i++)
            side[k][i] = (-y * v->right[i] + x * v->up[i]) / l;
    }
    for (int c = 0; c < LONG && nq < MAX_Q && on > 0.01f; c++, nq++)
        for (int i = 0; i < 6; i++) {
            int k = c + at[i][1];
            float w = 2 * (float)at[i][0] - 1;
            quads[6 * nq + i] = (s3d_drop){line[k][0] + w * wide * side[k][0], line[k][1] + w * wide * side[k][1], line[k][2] + w * wide * side[k][2],
                                           w, 2 * (float)k / LONG - 1, on, wide, seed, Q_GLOOM_ARCH, 1, torn, 2 * tall + 30};
        }
    for (int k = 0; k < 7; k++) {   /* smaller ones that come off it */
        float own = seed * (7.3f + 3.1f * (float)k), w_, p[3];
        own -= floorf(own);
        w_ = (u - 0.44f - 0.052f * (float)k - 0.05f * own) / 0.25f;   /* (each in its own time, as the arch goes) */
        if (w_ <= 0 || w_ >= 1)
            continue;
        float where = 0.16f + 0.68f * ((float)((k * 3 + (int)(70 * seed)) % 7) + 0.95f * own) / 6.95f, up = ease((w_ - 0.42f) / 0.58f);
        arch_at(v, a, b, tall * grown, seed, where, p);
        gloom_flame(v, p, rise * (1 - up) + 11 * up - 1.5f, (12 + 11 * own) * (0.15f + 0.85f * ease(w_ / 0.45f)), 0.95f * show * ease(w_ / 0.12f) * ease((1 - w_) / 0.55f), own, up, 0.30f * (1 - up), own > 0.6f);
    }
}
static void draw_gloom(const ct_scene *s, const s3d_view *v, int n)
{
    float p[3], u = glooms[n].t / glooms[n].life, show = calm * (seen_ ? seen_(glooms[n].x, glooms[n].y) : 1), seed = glooms[n].seed;
    if (show < 0.01f)
        return;
    if (glooms[n].form == G_ARCH) {
        draw_arch(s, v, n, show);
        return;
    }
    place(s, glooms[n].x, glooms[n].y, 0, p);
    int form = glooms[n].form;
    float open = ease(u / 0.13f) * ease(((form == G_LICKS ? 0.66f : 0.46f) - u) / 0.30f);   /* (shut by the time the last of it lets go) */
    gloom_puddle(p, open, 1.9f + 1.5f * seed + (form == G_CROWN ? 1.3f : 0), show, seed);
    float w_ = (u - 0.11f) / 0.89f, up = ease((w_ - 0.38f) / 0.62f), t = 0.69f * clock_, o = 40 * seed;   /* (the flame's own time) */
    if (w_ <= 0)
        return;
    float on = show * ease(w_ / 0.10f) * ease((1 - w_) / 0.55f), high = glooms[n].tall * (0.12f + 0.88f * ease(w_ / 0.5f)), from = 0.7f * glooms[n].tall * up, way = seed < 0.5f ? -1.0f : 1.0f;
    if (form == G_ONE || form == G_FORK)
        gloom_flame(v, p, from, high, on, seed, up, open, form == G_FORK);
    else if (form == G_CROWN)   /* some small tongues, leaning apart */
        for (int k = 0; k < 4; k++) {
            float own = seed * (5.7f + 2.9f * (float)k), x = ((float)k - 1.5f) * (1.9f + 2.4f * up), q[3];
            own -= floorf(own);
            for (int i = 0; i < 3; i++)
                q[i] = p[i] + x * v->right[i];
            gloom_flame(v, q, from * (0.7f + 0.6f * own), high * (k == 1 || k == 2 ? 1.0f : 0.62f) * (0.75f + 0.25f * sinf(1.4f * clock_ + 6.28f * own)), on, own, up, 0.6f * open, 0);
        }
    else if (form == G_LICKS)   /* one after the other, each let go of */
        for (int k = 0; k < 4; k++) {
            float own = seed * (4.3f + 3.7f * (float)k), x_ = (w_ - 0.17f * (float)k) / 0.46f, off = ease((x_ - 0.30f) / 0.70f);
            own -= floorf(own);
            if (x_ > 0 && x_ < 1)
                gloom_flame(v, p, 30 * off * (0.7f + 0.5f * own), glooms[n].tall * (0.15f + 0.85f * ease(x_ / 0.4f)) * (0.7f + 0.3f * own), show * ease(x_ / 0.12f) * ease((1 - x_) / 0.6f), own, off, 0.5f * open * (1 - off), 0);
        }
    else
        for (int b = 0; b < (form == G_TWINE ? 2 : 1); b++) {
            float line[LINE + 1][3], cx = 0, cy = from, wind = form == G_CURL ? (2.2f + 3.6f * ease((w_ - 0.15f) / 0.65f)) * way : 0;
            for (int k = 0; k <= LINE; k++) {
                float h = (float)k / LINE, x, y;
                if (form == G_TWINE) {   /* two that wind about each other */
                    x = (b ? -1.0f : 1.0f) * (1.2f + 3.4f * h) * sinf(7.5f * h - 1.5f * t + o) * ease(h / 0.15f) + 3 * h * sinf(2.2f * h - 1.1f * t + o), y = from + h * high * (b ? 0.86f : 1.0f);
                } else {   /* its tip winds up */
                    float a = wind * ease((h - 0.38f) / 0.62f) * (0.55f + 0.45f * h) + 0.30f * sinf(3.0f * h - 1.3f * t + o) * h;
                    if (k)
                        cx += high / LINE * sinf(a), cy += high / LINE * cosf(a);
                    x = cx, y = cy;
                }
                for (int i = 0; i < 3; i++)
                    line[k][i] = p[i] + x * v->right[i] + y * v->up[i];
            }
            gloom_strand(v, line, on, high, b ? seed * 0.7f + 0.1f : seed, up, open);
        }
}
static void draw_air(const ct_scene *s, const s3d_view *v)
{
    int world = s->mode == CT_SCENE_WORLD;
    float a[3], c[3], p[3], bright[3];
    memcpy(up_, v->up, sizeof up_);
    for (int k = 0; k < MAX_PUFFS; k++) {
        const puff *f = &puffs[k];
        if (f->t >= f->life || f->life <= 0)
            continue;
        float u = f->t / f->life, r = f->spore ? f->size : f->size * (0.55f + 0.9f * u);
        float amt = f->amt * ease(u * (f->spore ? 9.0f : 5.0f)) * (1 - u) * (world || !seen_ ? 1 : seen_(f->x, f->z - look[1]));
        for (int i = 0; i < 3; i++)
            a[i] = r * v->right[i], c[i] = r * (f->spore ? 1.0f : 0.7f) * v->up[i];
        p[0] = f->x, p[1] = f->y, p[2] = f->z;
        if (f->spore)
            amt *= 0.7f + 0.3f * sinf(2.1f * f->t + 20 * f->seed);
        quad(f->spore ? Q_SPARK : Q_DUST, p, a, c, amt, r, f->seed, f->col);
    }
    if (!world && fog_here())
        fog_draw();
    for (int k = 0; k < n_glooms && !world; k++)
        draw_gloom(s, v, k);
    if (devil.on) {
        float on = ease(devil.t / 1.6f) * ease((devil.life - devil.t) / 2) * calm, high = 44 * devil.size * (0.4f + 0.6f * ease(devil.t / 2.5f)), wide = 17 * devil.size;
        if (world)
            p[0] = devil.x, p[1] = s3d_world_height(devil.x, devil.z), p[2] = devil.z;
        else
            place(s, devil.x, devil.z, 0, p);
        quad(Q_SHADOW, (const float[3]){p[0], p[1] + 0.3f, p[2]}, (const float[3]){7 * devil.size, 0, 0}, (const float[3]){0, 0, -3.5f * devil.size}, 0.24f * on, 1, 0, white);
        for (int i = 0; i < 3; i++) {
            a[i] = wide * v->right[i], c[i] = 0.5f * high * v->up[i], p[i] += c[i];
        }
        airy(devil.col, bright);
        quad(Q_WHIRL, p, a, c, 0.95f * on, high, 0.37f, bright);
    }
    for (int k = 0; k < n_trickles && !world; k++) {
        float t = trickle[k].t, show = seen_ ? seen_(trickle[k].x, trickle[k].y) : 1;
        if (t > 6.2f)
            continue;
        place(s, trickle[k].x, trickle[k].y, 0, p);
        for (int i = 0; i < 3; i++) {
            a[i] = 2.6f * v->right[i], c[i] = 48 * v->up[i], p[i] += c[i];
        }
        airy(trickle[k].col, bright);
        quad(Q_TRICKLE, p, a, c, 0.8f * show, t, 0.1f * (float)k, bright);
    }
}

/* The small machines that look about a hall with a beam (hd2d_sunlight.h). */
static struct { float p[3], t, col[3]; } drones[4];
static int n_drones;
void s3d_life_drones(int n, const float (*at)[3], const float *col)
{
    n_drones = n < 4 ? n : 4;
    for (int k = 0; k < n_drones; k++)
        memcpy(drones[k].p, at[k], sizeof drones[k].p), memcpy(drones[k].col, col, sizeof drones[k].col);
}
static void draw_drones(const s3d_view *v)
{
    for (int k = 0; k < n_drones; k++) {
        float p[3], e[3], a[3], c[3], A[3], C[3], own = 2.1f * (float)k;
        for (int i = 0; i < 3; i++) {
            p[i] = drones[k].p[i] + (1.2f * sinf(1.7f * clock_ + own)) * v->up[i];
            a[i] = 0.5f * 0.8f * (float)art_w[C_DRONE] * v->right[i], c[i] = 0.5f * 0.8f * (float)art_h[C_DRONE] * v->up[i];
            e[i] = p[i] - 1.2f * v->up[i] - 0.6f * v->fwd[i];
            A[i] = 2.2f * v->right[i], C[i] = 2.2f * v->up[i];
        }
        picture(C_DRONE, p, a, c, 1, white);
        quad(Q_SPARK, e, A, C, 0.75f + 0.25f * sinf(5 * clock_ + own), 2, 0.3f, drones[k].col);
    }
}
static float wind_x(void) { return wind_[0]; }
