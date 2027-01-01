/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d_life.c: what the air carries. Where the ground is sand, a
 * whirl of it now and then, gusts that roll dust along, dust under running
 * feet, and sand that trickles from a cave's roof; in caves, spores: a
 * mushroom gives off a cloud of them at times, and when one brushes past. */
enum { Q_DUST = 13, Q_WHIRL = 14, Q_TRICKLE = 15, MAX_PUFFS = 260, MAX_TRICKLES = 3 };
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

/* ---- what it is this time ---- */
static int air_is;
static float wind_[2], wind_way = 0.4f, wind_t;
static struct { float x, y, wait, blow; } vents_[4];
static int n_vents_;
static struct { float x, y, z, vx, vz, seed; } wisps[2];
static int wisps_on;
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
    else if (has & CT_LIFE_WISPS && roll >= 22 && roll < 46)
        is = AIR_WISPS;
    else if (has & CT_LIFE_STEAM && roll < 62)
        is = roll >= 28 || has & CT_LIFE_FUMES ? AIR_STEAM : AIR_CLEAR;
    else if (has & (CT_LIFE_SPORES | CT_LIFE_DUST | CT_LIFE_ASH) && roll >= 60)
        is = roll > 92 && has & CT_LIFE_SPORES ? AIR_FOG : AIR_MOTES;
    air_is = is;
    const char *test = getenv("CT_HD2D_AIR");
    if (test)
        air_is = atoi(test);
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
static void step_airs(const ct_scene *s, float dt)
{
    static const float steam[3] = {0.86f, 0.90f, 0.94f}, sick[3] = {0.66f, 0.80f, 0.38f}, dark[3] = {0.035f, 0.02f, 0.07f};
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
    if (air_is != AIR_WISPS)
        return;
    for (int k = 0; k < 2; k++) {
        float *x = &wisps[k].x, *z = &wisps[k].z;
        if (!wisps_on) {
            *x = look[0] + (k ? 90.0f : -80.0f), *z = look[2] - look[1] + (k ? -40.0f : 30.0f);
            wisps[k].vx = wisps[k].vz = 0, wisps[k].seed = rnd();
        }
        float ax = 26 * lump(0.33f * clock_, wisps[k].seed), az = 16 * lump(0.27f * clock_, wisps[k].seed + 0.4f);
        ax += 0.25f * (look[0] - *x) * (fabsf(look[0] - *x) > 120), az += 0.25f * (look[2] - look[1] - *z) * (fabsf(look[2] - look[1] - *z) > 75);
        for (int j = 0; j < s->n_objects; j++) {   /* away from all who walk there */
            float dx = *x - (float)s->object[j].x, dz = *z - (float)s->object[j].y, d = sqrtf(dx * dx + dz * dz) + 1;
            if (s->object[j].n_pieces && d < 58)
                ax += 260 * dx / (d * d) * 8, az += 200 * dz / (d * d) * 8;
        }
        wisps[k].vx += (ax - wisps[k].vx) * 0.02f, wisps[k].vz += (az - wisps[k].vz) * 0.02f;
        *x += wisps[k].vx * dt, *z += wisps[k].vz * dt;
        int cx = (int)*x >> 4, cy = (int)*z >> 4;
        float show = cx >= 0 && cy >= 0 && cx < s->map_w && cy < s->map_h && (!seen_ || seen_(*x, *z) > 0.5f) ? 1 : 0;
        if (show > 0 && rnd() < 0.42f) {
            place(s, *x, *z, 19 + 5 * sinf(1.3f * clock_ + 9 * wisps[k].seed), p);
            puff_at(p[0], p[1], p[2], 0.25f * wisps[k].vx + 4 * (rnd() - 0.5f), 4 * rnd(), 0.25f * wisps[k].vz, 0.9f + 0.8f * rnd(), 5.5f + 2.5f * rnd(), 0.62f, dark, 0);
        }
    }
    wisps_on = 1;
}

static void air_reset(void)
{
    choose_air(now, place_seed);
    was_cold = now->mode == CT_SCENE_FIELD && (now->life & (CT_LIFE_COLD | CT_LIFE_SNOW) || now->vapor == CT_VAPOR_SNOW);
    n_vents_ = wisps_on = 0;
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
        if (dusty(s, x, z, col) && (world || (level(s, x, z) && seen_(x, z) > 0.5f))) {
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
        if (dusty(s, fx, fz, col))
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
        if (dusty(s, x, z, col)) {
            for (int k = 0; k < 12; k++) {
                float u = x + 46 * scale * (rnd() - 0.5f), w = z + 22 * scale * (rnd() - 0.5f), v = (34 + 22 * rnd() + 0.5f * wind_[0]) * scale;
                if (dusty(s, u, w, col) && (world || seen_(u, w) > 0.5f))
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
