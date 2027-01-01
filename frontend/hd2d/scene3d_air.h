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
static int n_trickles, trickles_known;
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

static void air_reset(void)
{
    memset(puffs, 0, sizeof puffs);
    memset(run_, 0, sizeof run_);
    devil.on = n_trickles = trickles_known = 0;
    wait_devil = 2 + 9 * rnd();
    wait_gust = 1.5f + 6 * rnd();
    wait_spores = 1 + 3 * rnd();
}
static void find_trickles(const ct_scene *s)
{
    trickles_known = 1;
    for (int k = 0; k < 400 && n_trickles < MAX_TRICKLES; k++) {
        uint32_t h = number(s->map_id + 901u, (uint32_t)k, 5);
        float x = (float)(h % (uint32_t)(16 * s->map_w)), y = (float)((h >> 12) % (uint32_t)(16 * s->map_h)), c[3];
        int ok = dusty(s, x, y, c) && level(s, x, y);
        for (int j = 0; j < n_trickles && ok; j++)
            ok = fabsf(trickle[j].x - x) + fabsf(trickle[j].y - y) > 150;
        if (ok) {
            trickle[n_trickles].x = x, trickle[n_trickles].y = y, trickle[n_trickles].t = 99;
            trickle[n_trickles].wait = 2 + 14 * rnd();
            memcpy(trickle[n_trickles++].col, c, sizeof c);
        }
    }
}

static void step_air(const ct_scene *s, float dt)
{
    int world = s->mode == CT_SCENE_WORLD, field = s->mode == CT_SCENE_FIELD && !s->vista && !s->front;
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
            devil.on = 0, wait_devil = (world ? 9.0f : 16.0f) + 22 * rnd();
    }
    /* A gust rolls dust along, low over the ground. */
    if (dry > 0.6f && (wait_gust -= dt) < 0) {
        float x = look[0] - side * (0.2f + 0.8f * rnd()), z = look[2] - lift + (2 * rnd() - 1) * 0.55f * side;
        wait_gust = 0.3f;
        if (dusty(s, x, z, col)) {
            for (int k = 0; k < 12; k++) {
                float u = x + 46 * scale * (rnd() - 0.5f), w = z + 22 * scale * (rnd() - 0.5f), v = (34 + 22 * rnd()) * scale;
                if (dusty(s, u, w, col) && (world || seen_(u, w) > 0.5f))
                    puff_on(s, u, w, 3 * scale, v, (1.0f + 2 * rnd()) * scale, 4 * (rnd() - 0.5f) * scale, 2.6f + 1.8f * rnd(), (9 + 7 * rnd()) * scale, 0.26f, col);
            }
            wait_gust = (world ? 5.0f : 8.0f) + 11 * rnd();
        }
    }
    if (!field)
        return;
    /* Under feet that run over it; and who brushes past a mushroom. */
    for (int k = 0; k < s->n_objects && k < CT_SCENE_MAX_OBJECTS; k++) {
        float x = (float)s->object[k].x, y = (float)s->object[k].y, d = fabsf(x - last_xy[k][0]) + fabsf(y - last_xy[k][1]);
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
            spores_from(s, b, 14 + (int)(12 * rnd())), wait_spores = 2.5f + 6 * rnd();
    }
    if (s->mood == CT_MOOD_CAVE && !trickles_known && bits_age > 60)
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
