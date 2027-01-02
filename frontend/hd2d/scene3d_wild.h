/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of scene3d_life.c: small animals that go about on the floor of a place
 * (CT_WILD_*), and who eats whom. They wander, get out of people's way, hunt
 * when hungry; what is caught is gone, and another comes later, unseen.
 * None but the bugs (scene3d_bugs.h) lets a person or a monster of the game's come near enough to touch
 * it: it runs in time, faster than they do, and hides where it can't. */
#define SHY 46.0f    /* px: the least that is near enough to run */
#define RUN 150.0f   /* px a second: no one else is as fast */
enum { V_SCORPION, V_RAT, V_SLIME, V_BOT, V_LIZARD, V_FROG, V_DRAGONFLY, V_ROACH, V_SPIDER, V_HARE, V_FOX, V_KINDS };
#define E(k) (1u << (k))
static const struct { uint8_t a, b, top, most; float speed, size, fear, apart; uint32_t eats; } kinds[V_KINDS] = {
    [V_SCORPION] = {C_SCORPION, C_SCORPION2, 0, 3, 11, 0.85f, 24, 190, E(V_ROACH)},
    [V_RAT] = {C_RAT, C_RAT2, 0, 5, 30, 0.9f, 48, 130, E(V_ROACH)},
    [V_SLIME] = {C_SLIME, C_SLIME2, 0, 3, 5, 1, 0, 210, E(V_ROACH)},
    [V_BOT] = {C_BOT, C_BOT2, 0, 4, 22, 0.85f, 26, 170, E(V_ROACH)},
    [V_LIZARD] = {C_LIZARD, C_LIZARD2, 0, 4, 34, 0.8f, 44, 150, E(V_ROACH)},
    [V_FROG] = {C_FROG, C_FROG2, 0, 5, 26, 0.85f, 30, 90, E(V_DRAGONFLY)},
    [V_DRAGONFLY] = {C_FLIT, C_FLIT, 0, 6, 70, 0.8f, 20, 60, 0},
    [V_ROACH] = {C_CRAWL, C_CRAWL2, 1, 6, 30, 0.5f, 42, 60, 0},
    [V_SPIDER] = {C_SPIDER, C_SPIDER2, 1, 4, 26, 0.75f, 34, 120, E(V_ROACH)},
    [V_HARE] = {C_HARE, C_HARE2, 0, 4, 34, 0.95f, 56, 150, 0},
    [V_FOX] = {C_FOX, C_FOX2, 0, 1, 30, 1, 64, 400, E(V_HARE) | E(V_RAT)},
};
enum { GO_ABOUT, GO_HUNT, GO_FLEE, GO_EAT, GO_GONE };
typedef struct { float x, y, hx, hy, tx, ty, t, wait, hunger, seed, amt, step, tongue[2]; uint8_t kind, state; uint8_t person; int8_t flip, side; int16_t prey; float round_, stuck; } animal;
#define MAX_ANIMALS 40
static animal pack[MAX_ANIMALS];
static int n_pack;
static struct { float t, from[2], at[2], off[2]; uint8_t on, got, done; int16_t prey; } owl;
static float wait_owl;

static int open_at(const ct_scene *s, int kind, float x, float y)
{
    int wet = s3d_is_water((int)x, (int)y) != 0;
    if (kind == V_DRAGONFLY)
        return wet || s3d_is_water((int)x - 20, (int)y) || s3d_is_water((int)x + 20, (int)y) || s3d_is_water((int)x, (int)y + 20) || s3d_is_water((int)x, (int)y - 20);
    return !wet && floor_cell(s, (int)x >> 4, (int)y >> 4) && !solid_at(s, x, y, kind == V_ROACH || kind == V_SPIDER ? 3.0f : 6.0f);
}
static int bug_kind(int k) { return k == V_ROACH || k == V_SPIDER; }
static int green_kind(int k) { return k == V_HARE || k == V_FOX || k == V_FROG; }

static void find_wild(const ct_scene *s)
{
    n_pack = 0;
    owl.on = 0;
    wait_owl = 20 + 40 * rnd();
    if (s->mode != CT_SCENE_FIELD || !s->wild || s->vista)
        return;
    /* Another few each time one comes here: of two kinds or three, sometimes
       of none (who hunts comes with what it hunts). */
    int cells = s->map_w * s->map_h, kinds_now = 0;
    uint32_t with = 0;
    float luck = rnd();
    for (int tries = 0; tries < 60 && luck > 0.30f && kinds_now < (luck > 0.8f ? 3 : 2); tries++) {
        int k = (int)(rnd() * (float)V_KINDS);
        if (k >= V_KINDS || !(s->wild & E(k)) || with & E(k))
            continue;
        with |= E(k);
        kinds_now++;
    }
    if (s->sewer)   /* (there, always all of them) */
        with = s->wild & (E(V_KINDS) - 1);
    for (int kind = 0; kind < V_KINDS; kind++) {
        int had = 0;
        if (!(with & E(kind)))
            continue;
        int start_ = (int)(rnd() * (float)cells), most = s->sewer ? kinds[kind].most + (kind == V_RAT ? 3 : 0) : 1 + (int)(rnd() * 0.5f * (float)kinds[kind].most);
        for (int i = 0; i < cells && had < most && n_pack < MAX_ANIMALS; i++) {
            int j = (int)(((uint32_t)(i + start_) * 2654435761u) % (uint32_t)cells), x = j % s->map_w, y = j / s->map_w;
            float px = (float)(16 * x + 8), py = (float)(16 * y + 9);
            int near_water = s->water && (s3d_is_water((int)px - 26, (int)py) || s3d_is_water((int)px + 26, (int)py) || s3d_is_water((int)px, (int)py + 26) || s3d_is_water((int)px, (int)py - 22));
            if (!open_at(s, kind, px, py) || ((kind == V_FROG || kind == V_DRAGONFLY) && !near_water))
                continue;
            if (kind != V_DRAGONFLY && (!floor_cell(s, x - 1, y) || !floor_cell(s, x + 1, y) || (green_kind(kind) && kind != V_FROG && s->mood != CT_MOOD_STONE && !grassy(s, x, y) && !(s->life & CT_LIFE_SNOW)) ||
                                        (kind == V_SCORPION && grassy(s, x, y))))
                continue;
            int close = 0;
            for (int k = 0; k < n_pack; k++)
                close |= pack[k].kind == kind && hypotf(pack[k].x - px, pack[k].y - py) < 1.5f * kinds[kind].apart;
            float dx, dy;
            if (close || nearest(s, px, py, &dx, &dy) < 80)
                continue;
            animal *a = &pack[n_pack++];
            memset(a, 0, sizeof *a);
            a->x = a->hx = a->tx = px, a->y = a->hy = a->ty = py;
            a->kind = (uint8_t)kind;
            a->seed = (float)(number((uint32_t)x, (uint32_t)y, 31u + (uint32_t)kind) >> 8) / 16777216.0f;
            a->hunger = 5 + 22 * rnd();
            a->wait = 3 * a->seed;
            a->flip = a->seed > 0.5f;
            a->amt = 1;
            had++;
        }
    }
}

static void away_from(const ct_scene *s, animal *a, float dx, float dy)
{
    float d = sqrtf(dx * dx + dy * dy) + 0.01f;
    for (int k = 0; k < 7; k++) {   /* straight away, else ever more to a side */
        float turn = (k & 1 ? 0.55f : -0.55f) * (float)((k + 1) / 2), c = cosf(turn), n = sinf(turn);
        float u = (dx * c - dy * n) / d, v = (dx * n + dy * c) / d;
        if (open_at(s, a->kind, a->x + 12 * u, a->y + 12 * v)) {
            a->tx = a->x + 46 * u, a->ty = a->y + 46 * v;
            return;
        }
    }
}
static void caught(animal *p)
{
    p->state = GO_GONE;
    p->wait = 30 + 30 * rnd();
    p->amt = 0;
}
static int in_view(float x, float y)
{
    return fabsf(x - look[0]) < reach_ && fabsf(y + look[1] - look[2]) < 0.8f * reach_;
}

static void step_wild(const ct_scene *s, float dt)
{
    for (int k = 0; k < n_pack; k++) {
        animal *a = &pack[k];
        float dx = 1, dy = 0, d = nearest(s, a->x, a->y, &dx, &dy), fast = 1;
        a->t += dt;
        a->tongue[0] -= dt;
        if (a->state == GO_GONE) {
            if ((a->wait -= dt) < 0 && !in_view(a->hx, a->hy) && nearest(s, a->hx, a->hy, &dx, &dy) > 90)
                a->x = a->tx = a->hx, a->y = a->ty = a->hy, a->state = GO_ABOUT, a->person = 0, a->hunger = 15 + 20 * rnd();
            continue;
        }
        a->amt += ((s->battle ? 0.0f : 1.0f) - a->amt) * 0.05f;
        if (!in_view(a->x, a->y) && a->state != GO_HUNT && a->state != GO_FLEE)
            continue;
        float shy = kinds[a->kind].fear > SHY ? kinds[a->kind].fear : SHY;
        if (bug_kind(a->kind)) {   /* these see one late, and are not that fast */
            shy = 30;
            if (trodden(s, a->x, a->y, 2)) {
                squash(a->x, a->y, a->kind == V_ROACH ? 2 : 3);
                caught(a);
                continue;
            }
        } else if (d < 26) {   /* cornered: into a crack, under a leaf */
            caught(a);
            a->wait = 8 + 10 * rnd();
            continue;
        }
        if (d < shy && !(a->state == GO_FLEE && a->person && a->t < 0.25f)) {
            a->state = GO_FLEE;
            a->person = 1;
            a->t = 0;
            a->step = a->kind == V_FROG || a->kind == V_HARE ? floorf(a->step) : a->step;
            away_from(s, a, dx, dy);
        }
        if (a->state == GO_FLEE) {
            fast = a->person ? (bug_kind(a->kind) ? 72 : RUN) / kinds[a->kind].speed : 2.3f;
            if (a->t > 1.5f)
                a->state = GO_ABOUT, a->person = 0, a->wait = 0.4f + 2 * rnd(), a->tx = a->x, a->ty = a->y;
        } else if (a->state == GO_EAT) {
            if ((a->wait -= dt) < 0)
                a->state = GO_ABOUT;
            continue;
        } else if (a->state == GO_ABOUT && kinds[a->kind].eats && (a->hunger -= dt) < 0) {
            float best = 84;
            a->hunger = 2;
            for (int j = 0; j < n_pack; j++) {
                float e = hypotf(pack[j].x - a->x, pack[j].y - a->y);
                if (kinds[a->kind].eats >> pack[j].kind & 1 && pack[j].state != GO_GONE && e < best)
                    best = e, a->prey = (int16_t)j, a->state = GO_HUNT, a->t = 0;
            }
        }
        if (a->state == GO_HUNT) {
            animal *p = &pack[a->prey];
            float e = hypotf(p->x - a->x, p->y - a->y), reach = a->kind == V_FROG ? 24.0f : a->kind == V_BOT ? 20.0f : 4.5f;
            fast = a->kind == V_FROG ? 1.0f : a->kind == V_SLIME ? 3.0f : 2.5f;
            a->tx = p->x, a->ty = p->y;
            if (p->state == GO_GONE || a->t > 5) {   /* it got away */
                a->state = GO_ABOUT;
                a->hunger = 10 + 14 * rnd();
            } else if (e < reach) {
                a->tongue[0] = 0.28f;
                a->tongue[1] = (float)a->prey;
                caught(p);
                a->flip = p->x < a->x;
                a->state = GO_EAT;
                a->wait = 2 + 2 * rnd();
                a->hunger = 28 + 40 * rnd();
                continue;
            } else if (e < 40 && p->state != GO_FLEE && p->kind != V_DRAGONFLY) {
                p->state = GO_FLEE;
                p->t = 0;
                away_from(s, p, p->x - a->x, p->y - a->y);
            }
        }
        float ux = a->tx - a->x, uy = a->ty - a->y, l = sqrtf(ux * ux + uy * uy);
        if (l < 1.5f) {
            a->round_ = 0, a->side = 0, a->stuck = 0;
            if (a->state == GO_FLEE)
                a->state = GO_ABOUT, a->person = 0, a->wait = 0.6f;
            if ((a->wait -= dt) < 0) {
                float w = 6.28f * rnd(), r = 14 + 36 * rnd(), x = a->x + r * cosf(w), y = a->y + 0.7f * r * sinf(w);
                if (open_at(s, a->kind, x, y) && open_at(s, a->kind, 0.5f * (x + a->x), 0.5f * (y + a->y)) && hypotf(x - a->hx, y - a->hy) < 110 &&
                    nearest(s, x, y, &dx, &dy) > shy + 14)
                    a->tx = x, a->ty = y;
                a->wait = a->kind == V_DRAGONFLY ? 0.3f + 1.2f * rnd() : a->kind == V_SLIME ? 0.5f : 0.6f + 4 * rnd() * rnd();
            }
            continue;
        }
        float v = kinds[a->kind].speed * fast * dt;
        if (a->kind == V_FROG || a->kind == V_HARE) {   /* in leaps, with a breath between */
            float beat = fmodf(a->step, 1);
            a->step += dt * (fast > 1.5f ? 3.4f : 1.7f);
            v *= beat < 0.6f ? 1.7f : 0;
        } else
            a->step += v;
        v = v > l ? l : v;
        float nx = a->x + ux / l * v, ny = a->y + uy / l * v;
        if (fabsf(ux) > 2)
            a->flip = ux < 0;
        if (a->kind != V_DRAGONFLY && (a->round_ > 0 || !open_at(s, a->kind, nx, ny))) {   /* something lies there: round it, by the side begun with */
            float room = kinds[a->kind].size > 0.9f ? 5.0f : 3.0f;
            int found = 0;
            if (!a->side)
                a->side = ux * (a->hy - a->y) - uy * (a->hx - a->x) > 0 ? 1 : -1;
            for (int try_ = 0; try_ < 2 && !found; try_++, a->side = (int8_t)(found ? a->side : -a->side))
                for (int q = 0; q < 8 && !found; q++) {
                    float turn = 0.40f * (float)q * (float)a->side, c = cosf(turn), n = sinf(turn), p = (ux * c - uy * n) / l, r = (ux * n + uy * c) / l;
                    if (open_at(s, a->kind, a->x + p * v, a->y + r * v) && open_at(s, a->kind, a->x + p * room, a->y + r * room)) {
                        nx = a->x + p * v, ny = a->y + r * v, found = 1;
                        a->round_ = q ? 0.35f : a->round_ - dt;
                        if (fabsf(p) > 0.3f)
                            a->flip = p < 0;
                    }
                }
            a->stuck = found ? a->stuck + dt : 9;
            if (a->stuck > 4)   /* (no way there) */
                a->tx = nx = a->x, a->ty = ny = a->y, a->round_ = 0, a->state = a->state == GO_HUNT ? GO_ABOUT : a->state;
        } else
            a->side = 0, a->stuck = 0;
        if (!open_at(s, a->kind, nx, ny) || fabsf(s3d_floor_at(s, nx, ny) - s3d_floor_at(s, a->x, a->y)) > 3.5f) {
            a->tx = a->x, a->ty = a->y;
            a->state = a->state == GO_HUNT ? GO_ABOUT : a->state;
            continue;
        }
        a->x = nx, a->y = ny;
    }
    /* An owl: now and then, out of the dark, for what runs about below. */
    if (!(s->wild & CT_WILD_OWLS) || s->battle) {
        owl.on = 0;
        return;
    }
    if (!owl.on) {
        if ((wait_owl -= dt) > 0)
            return;
        wait_owl = 4;
        for (int k = 0; k < n_pack; k++) {
            const animal *p = &pack[(k + (int)(8 * rnd())) % n_pack];
            if ((p->kind == V_RAT || p->kind == V_HARE) && p->state != GO_GONE && in_view(p->x, p->y)) {
                owl.on = 1, owl.t = 0, owl.done = 0;
                owl.prey = (int16_t)(p - pack);
                owl.got = rnd() < 0.7f;
                float side = rnd() < 0.5f ? 1.0f : -1.0f;
                owl.from[0] = p->x + side * (reach_ + 40), owl.from[1] = p->y - 60;
                owl.off[0] = p->x - side * (reach_ + 60), owl.off[1] = p->y - 90;
                owl.at[0] = p->x, owl.at[1] = p->y;
                break;
            }
        }
        return;
    }
    animal *p = &pack[owl.prey];
    owl.t += dt;
    if (owl.t < 2.2f && p->state != GO_GONE) {
        owl.at[0] += (p->x - owl.at[0]) * 0.12f, owl.at[1] += (p->y - owl.at[1]) * 0.12f;
        if (owl.t > 1.45f && p->state != GO_FLEE) {
            p->state = GO_FLEE, p->t = 0;
            away_from(s, p, p->x - owl.from[0], p->y - owl.from[1]);
        }
    }
    if (owl.t >= 2.2f && !owl.done) {
        owl.done = 1;
        owl.got &= p->state != GO_GONE;
        if (owl.got)
            caught(p);
    }
    if (owl.t > 4.8f)
        owl.on = 0, wait_owl = 60 + 80 * rnd();
}

static void draw_wild(const ct_scene *s, const s3d_view *v, const float light[3])
{
    for (int k = 0; k < n_pack; k++) {
        const animal *a = &pack[k];
        float show = a->amt * (seen_ ? seen_(a->x, a->y) : 1), p[3], size = kinds[a->kind].size, w, h, lift = 0;
        if (show < 0.02f || a->state == GO_GONE || !in_view(a->x, a->y))
            continue;
        int going = hypotf(a->tx - a->x, a->ty - a->y) > 1.5f && a->state != GO_EAT, two = 0;
        if (a->kind == V_DRAGONFLY) {
            static const float cols[3][3] = {{0.45f, 0.85f, 1}, {0.55f, 1, 0.55f}, {1, 0.50f, 0.42f}};
            float go[3] = {going ? a->tx - a->x : cosf(6.28f * a->seed + 0.3f * lump(a->t, a->seed)), 0, going ? a->ty - a->y : sinf(6.28f * a->seed)};
            place(s, a->x, a->y, 10 + 2.5f * lump(1.9f * a->t, a->seed), p);
            fly(C_FLIT_WING, C_FLIT, p, go, 0.45f * sinf(61 * a->t), size, show * dry, cols[(int)(2.99f * a->seed)], 0);
            continue;
        }
        if (a->kind == V_FROG || a->kind == V_HARE) {
            float beat = fmodf(a->step, 1);
            two = going && beat < 0.6f;
            lift = two ? (a->kind == V_FROG ? 6.0f : 5.0f) * sinf(3.14159f * beat / 0.6f) : 0;
        } else
            two = going ? (int)(a->step / 2.6f) & 1 : a->kind == V_SLIME ? (int)(1.3f * a->t) & 1 : 0;
        int cell = two ? kinds[a->kind].b : kinds[a->kind].a;
        w = 0.5f * size * (float)art_w[cell], h = 0.5f * size * (float)art_h[cell];
        place(s, a->x, a->y, 0.3f, p);
        quad(Q_SHADE + 1, p, (const float[3]){w * 0.9f, 0, 0}, (const float[3]){0, 0, -0.28f * w - 0.6f}, 0.38f * show * (1 - 0.07f * lift), 1, 0, white);
        if (kinds[a->kind].top) {   /* seen from above, turned the way it goes */
            float ux = a->tx - a->x, uy = a->ty - a->y, l = hypotf(ux, uy);
            if (l < 0.5f)
                ux = a->flip ? -1.0f : 1.0f, uy = 0, l = 1;
            ux /= l, uy /= l;
            p[1] += 0.3f;
            picture(cell, p, (const float[3]){w * ux, 0, w * uy}, (const float[3]){h * uy, 0, -h * ux}, show, white);
            continue;
        }
        if (a->kind == V_SLIME) {   /* it flows along */
            float sq = 0.13f * sinf(2.6f * a->t);
            w *= 1 + sq, h *= 1 - sq;
        }
        float A[3], C[3], q[3];
        for (int i = 0; i < 3; i++) {
            A[i] = (a->flip ? -w : w) * v->right[i];
            C[i] = h * v->up[i];
            q[i] = p[i] + C[i] + lift * v->up[i];
        }
        picture(cell, q, A, C, show, white);
        if (a->kind == V_SLIME || a->kind == V_BOT) {
            static const float slime[3] = {0.42f, 0.95f, 0.35f}, calm_[3] = {0.35f, 0.85f, 1}, cross[3] = {1, 0.25f, 0.18f};
            const float *col = a->kind == V_SLIME ? slime : a->state == GO_HUNT || a->tongue[0] > 0 ? cross : calm_;
            float r = a->kind == V_SLIME ? 10.0f : 6.0f, e[3];
            for (int i = 0; i < 3; i++)
                e[i] = q[i] + (a->kind == V_BOT ? 0.35f * A[i] : 0), A[i] = r * v->right[i], C[i] = r * v->up[i];
            quad(Q_HALO, e, A, C, (a->kind == V_SLIME ? 0.13f : 0.30f) * show, r, a->seed, col);
        }
        if (a->tongue[0] > 0 && (a->kind == V_FROG || a->kind == V_BOT)) {   /* a tongue; a spark */
            const animal *t = &pack[(int)a->tongue[1]];
            float e[3], m[3], out = sinf(3.14159f * a->tongue[0] / 0.28f), up[3];
            place(s, t->x, t->y, a->kind == V_FROG ? 10.0f : 1.0f, e);
            for (int i = 0; i < 3; i++) {
                m[i] = q[i] + 0.5f * out * (e[i] - q[i]);
                A[i] = 0.5f * out * (e[i] - q[i]);
                up[i] = (a->kind == V_FROG ? 0.55f : 0.35f) * v->up[i];
            }
            picture(C_THREAD, m, A, up, show, a->kind == V_FROG ? (const float[3]){1, 0.45f, 0.50f} : (const float[3]){0.6f, 1, 1});
            if (a->kind == V_BOT) {
                for (int i = 0; i < 3; i++)
                    A[i] = 9 * v->right[i], C[i] = 9 * v->up[i];
                quad(Q_HALO, e, A, C, 0.7f * out, 9, a->seed, (const float[3]){0.5f, 0.9f, 1});
            }
        }
    }
    if (owl.on) {
        float t = owl.t, p[3], q[3];
        for (int k = 0; k < 2; k++) {   /* (where it is now, and a little later: its way) */
            float u = t + 0.05f * (float)k, in_ = ease(u / 2.2f), out = u > 2.2f ? (u - 2.2f) / 2.6f : 0, high = u < 2.2f ? 86 * (1 - in_) * (1 - in_) + 5 : 5 + 105 * out * out;
            float x = u < 2.2f ? owl.from[0] + (owl.at[0] - owl.from[0]) * in_ : owl.at[0] + (owl.off[0] - owl.at[0]) * (0.35f * out + 0.65f * out * out);
            float y = u < 2.2f ? owl.from[1] + (owl.at[1] - owl.from[1]) * in_ : owl.at[1] + (owl.off[1] - owl.at[1]) * (0.35f * out + 0.65f * out * out);
            float *to = k ? q : p;
            to[0] = x, to[1] = look[1] + high, to[2] = y + look[1];
        }
        float go[3] = {q[0] - p[0], 0.5f * (q[1] - p[1]), q[2] - p[2]};
        float beat = t < 1.9f ? 0.22f + 0.10f * sinf(2 * t) : 0.2f + 0.75f * sinf(13 * t);   /* it glides in without a sound */
        shade(v, light, p, go, 15, look[1], 0.34f);
        fly(C_OWL_WING, C_OWL, p, go, beat, 1, ease(3 * t) * ease((4.8f - t) * 3), white, 0);
        if (owl.done && owl.got) {
            p[1] -= 5;
            stand(v, kinds[pack[owl.prey].kind].a, p, 0, 1, white);
        }
    }
}
