/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of hd2d.c: the sun's way over the sky, and now and then a place with
 * a light of its own.
 *
 * The sun moves while one plays, a few degrees from one place to the next;
 * in a place it stands still, so that no shadow crawls. Some places have
 * shafts of light: what falls through the trees, through a hole in a cave's
 * roof or a high grate, the moon's, a pool of sun that drifts with the
 * clouds, a beam that looks for something. Next to each other no two places
 * have the same kind, and most have none. */
enum { ACC_NONE, ACC_CANOPY, ACC_DRIFT, ACC_MOON, ACC_GAP, ACC_GRATE, ACC_SEARCH, ACC_SCAN, MAX_SPOTS = 20, MAX_SHAFTS = 4 };
static float sun_dir[3] = {-0.5f, 0.75f, 0.45f}, sun_low;   /* low: 1 near the sky's edge */
static struct { float x, z, y, r, beat, lit, flat, torn; } shaft[MAX_SPOTS];   /* the last three: over sand */
static int n_shafts, accent;
static int low_sun;   /* it shines in through a railing */

static void sun_go(const ct_scene *sc)
{
    static uint32_t map = ~0u;
    if (map == sc->map_id)
        return;
    map = sc->map_id;
    /* to and fro over the south of the sky, two hours each time; never more
       than three degrees a minute */
    float way = 50.0f * sinf((float)g.frame / 60.0f * 6.28318f / 7200.0f - 1.29f);
    sun_low = (way / 50.0f) * (way / 50.0f);
    float high = (56.0f - 8.0f * sun_low) * 0.0174533f;
    sun_dir[0] = sinf(way * 0.0174533f) * cosf(high);
    sun_dir[1] = sinf(high);
    sun_dir[2] = cosf(way * 0.0174533f) * cosf(high);
    low_sun = map == 0x087;
    if (low_sun)   /* the great bridge: it goes down behind it, and shines through its railing */
        sun_dir[0] = 0.30f, sun_dir[1] = 0.46f, sun_dir[2] = -0.84f, sun_low = 1;
}

static float spot_rnd(uint32_t *s)
{
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return (float)(*s >> 8) / 16777216.0f;
}
/* Free floor about cell (x, z). */
static int roomy(const ct_scene *sc, int x, int z, int reach)
{
    for (int b = -reach; b <= reach; b++)
        for (int a = -reach; a <= reach; a++) {
            int u = x + a, v = z + b;
            if (u < 0 || v < 0 || u >= sc->map_w || v >= sc->map_h)
                return 0;
            int k = sc->cells[v * CT_SCENE_MAX_CELLS + u].cls;
            if (k != CT_CELL_FLOOR && !((a || b) && k == CT_CELL_WALLISH))
                return 0;
        }
    return 1;
}
/* Halls: between two walls, as wide for a good way; what scans the floor
   hangs over the middle of one. Its shaft: r half as wide, beat half as
   long, flat: along x. */
enum { HALL_LONG = 5, HALL_WIDE = 8, HALL_HIGH = 62 };
static int hall_floor(const ct_scene *sc, int along_x, int a, int c)
{
    int u = along_x ? a : c, v = along_x ? c : a;
    return u >= 0 && v >= 0 && u < sc->map_w && v < sc->map_h && sc->cells[v * CT_SCENE_MAX_CELLS + u].cls == CT_CELL_FLOOR;
}
/* From row a on, how many more belong to it: floor all across; a door or an
   opening at a side doesn't end it, only an open place does. */
static int hall_more(const ct_scene *sc, int along_x, int a, int c, int w, int way)
{
    int far_ = 0;
    for (int n = 1, open = 0; open <= 4; n++) {
        for (int k = 0; k < w; k++)
            if (!hall_floor(sc, along_x, a + way * n, c + k))
                return far_;
        if (hall_floor(sc, along_x, a + way * n, c - 1) || hall_floor(sc, along_x, a + way * n, c + w))
            open++;
        else
            open = 0, far_ = n;
    }
    return far_;
}
static void find_halls(const ct_scene *sc)
{
    for (int along_x = 0; along_x < 2; along_x++) {
        int far_ = along_x ? sc->map_w : sc->map_h, across = along_x ? sc->map_h : sc->map_w;
        for (int c = 0; c < across; c++)
            for (int a = 0; a < far_; a++) {
                if (!hall_floor(sc, along_x, a, c) || hall_floor(sc, along_x, a, c - 1))
                    continue;
                int w = 1, n = 0;
                while (hall_floor(sc, along_x, a, c + w))
                    w++;
                for (int ok = w >= 2 && w <= HALL_WIDE; ok && a + n < far_; n += ok) {      /* (so wide, no more and no less) */
                    ok = !hall_floor(sc, along_x, a + n, c - 1) && !hall_floor(sc, along_x, a + n, c + w);
                    for (int k = 0; k < w && ok; k++)
                        ok = hall_floor(sc, along_x, a + n, c + k);
                }
                if (n < HALL_LONG || 2 * n < 3 * w)
                    continue;
                int from = a - hall_more(sc, along_x, a, c, w, -1), to = a + n + hall_more(sc, along_x, a + n - 1, c, w, 1);
                float mid = 8.0f * (float)(from + to), side = 16 * ((float)c + 0.5f * (float)w), x = along_x ? mid : side, z = along_x ? side : mid;
                int free_ = n_shafts < MAX_SPOTS && s3d_level_floor(sc, x, z, 12);
                for (int i = 0; i < n_shafts && free_; i++)
                    free_ = fabsf(shaft[i].x - x) + fabsf(shaft[i].z - z) > 60;
                if (free_) {
                    shaft[n_shafts].x = x, shaft[n_shafts].z = z, shaft[n_shafts].y = s3d_floor_at(sc, x, z), shaft[n_shafts].r = 8.0f * (float)w;
                    shaft[n_shafts].beat = 8.0f * (float)(to - from) - 2, shaft[n_shafts++].flat = (float)along_x;
                }
                a += n - 1;
            }
    }
}
/* Once over the floor, from one end to the other, then not again for 40 s
   or more, wherever one goes meanwhile. */
static float scan_next = 5, scan_from = -100, scan_long;     /* seconds */
static int scan_at = -1, scan_met;     /* who has been under it already */
static float alarm_at = -100;
/* Beams painted on the third layer: real ones where they end. Two bits a
   pixel; a beam is some tiles wide and more of them high. */
static void find_beams(const ct_scene *sc)
{
    enum { N = CT_SCENE_STRIDE };
    static uint8_t on[N][N];
    const ct_scene_layer *L = &sc->layer[2];
    int W = sc->overlay_w < N ? sc->overlay_w : N, H = sc->overlay_h < N ? sc->overlay_h : N;
    if (L->bpp != 2 || !L->tiles)
        return;
    long all = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint16_t e = L->tiles[y * N + x];
            int px = 0;
            for (unsigned r = 0; r < 8; r++) {
                unsigned v = sc->vram[(L->chr_base + (e & 0x3FFu) * 8u + r) & 0x7FFF];
                for (v = (v | v >> 8) & 0xFF; v; v &= v - 1)
                    px++;
            }
            all += on[y][x] = px > 20;
        }
    if (!all || 3 * all > W * H)
        return;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W && n_shafts < MAX_SPOTS; x++) {
            if (!on[y][x] || (x && on[y][x - 1]))
                continue;
            int w = 0, h = 0;
            while (x + w < W && on[y][x + w])
                w++;
            while (y + h < H && on[y + h][x + w / 2])
                h++;
            for (int v = y; v < y + h + 2 && v < H; v++)
                for (int u = x > 1 ? x - 2 : 0; u < x + w + 2 && u < W; u++)
                    on[v][u] = 0;
            if (w < 3 || h < 8)
                continue;
            accent = ACC_GAP;
            float r = 4.0f * (float)w, px = 8.0f * (float)x + r, pz = 8.0f * (float)(y + h) - 0.6f * r;
            shaft[n_shafts].x = px, shaft[n_shafts].z = pz, shaft[n_shafts].y = s3d_floor_at(sc, px, pz);
            shaft[n_shafts].r = 0.95f * r, shaft[n_shafts].beat = 1.9f * (float)n_shafts;
            shaft[n_shafts].lit = 2.4f, shaft[n_shafts].flat = 0.72f, shaft[n_shafts++].torn = 0.10f;
        }
}
static int golden(const ct_scene *sc)
{
    return sc->sand || (sc->beams && n_shafts);
}
static void find_accent(const ct_scene *sc, int day)
{
    static uint32_t map = ~0u, gen;
    static int was_day, was_sinks;
    if (map == sc->map_id && gen == sc->map_generation && was_day == day && was_sinks == n_sink)
        return;
    was_sinks = n_sink;
    map = sc->map_id, gen = sc->map_generation, was_day = day;
    accent = ACC_NONE;
    n_shafts = 0;
    if (sc->beams)
        find_beams(sc);
    if (n_shafts)
        return;
    if (sc->sewer) {   /* the moon, through what covers the street's holes */
        accent = ACC_MOON;
        for (int k = 0; k < sc->n_lights && n_shafts < MAX_SPOTS; k++) {
            const ct_scene_light *l = &sc->light[k];
            if (l->way != CT_LIGHT_MANHOLE)
                continue;
            shaft[n_shafts].x = l->x, shaft[n_shafts].z = l->y, shaft[n_shafts].y = s3d_floor_at(sc, l->x, l->y);
            shaft[n_shafts].r = 0.5f * (float)l->reach, shaft[n_shafts++].beat = 1.7f * (float)k;
        }
        return;
    }
    if (sc->sand && sc->cells) {
        /* Over sand the day falls in through cracks: no two of a size, a shape
           or a brightness, beside the places where it sinks, never on them;
           for one place always the same ones, and they stand still. */
        uint32_t r = (map + 41) * 2654435761u | 1;
        for (int k = 0; k < 5; k++)
            spot_rnd(&r);
        int want = 3 + (int)(spot_rnd(&r) * 3) + sc->map_w * sc->map_h / 400;
        accent = ACC_GAP;
        for (int k = 0; k < 3000 && n_shafts < want && n_shafts < MAX_SPOTS; k++) {
            float px = spot_rnd(&r) * 16.0f * (float)sc->map_w, pz = spot_rnd(&r) * 16.0f * (float)sc->map_h, big = spot_rnd(&r);
            big = 9 + 30 * big * big;
            int ok = below_px != NULL;
            for (int i = 0; i < 9 && ok; i++) {   /* sand under all of it */
                int u = (int)(px + 0.7f * big * (float)(i % 3 - 1)), v = (int)(pz + 0.7f * big * (float)(i / 3 - 1));
                ok = u >= 0 && v >= 0 && u < 16 * sc->map_w && v < 16 * sc->map_h && below_px[4 * (v * 8 * CT_SCENE_STRIDE + u)] == 180;
            }
            for (int i = 0; i < n_sink && ok; i++)
                ok = hypotf(sink_at[i][0] - px, sink_at[i][1] - pz) > 0.9f * sink_at[i][2] + 0.5f * big;
            for (int i = 0; i < n_shafts && ok; i++)
                ok = hypotf(shaft[i].x - px, shaft[i].z - pz) > 26 + big + shaft[i].r;
            if (!ok)
                continue;
            shaft[n_shafts].x = px, shaft[n_shafts].z = pz, shaft[n_shafts].y = s3d_floor_at(sc, px, pz);
            shaft[n_shafts].r = big, shaft[n_shafts].beat = 6.28f * spot_rnd(&r);
            shaft[n_shafts].lit = 0.22f + 0.95f * spot_rnd(&r);
            shaft[n_shafts].flat = 0.30f + 0.70f * spot_rnd(&r);
            shaft[n_shafts++].torn = 0.05f + 0.40f * spot_rnd(&r);
        }
        return;
    }
    float leaf[3];
    int at = (int)(map % 5), turn = (int)(2 * (map / 5) + (at == 2));   /* two places of five, never side by side */
    int tech = sc->mood == CT_MOOD_MACHINE || sc->wild & CT_WILD_BOTS;
    int cave = sc->mood == CT_MOOD_CAVE;   /* (often a hole in the roof) */
    if ((at != 0 && at != 2 && !(tech && at == 3) && !(cave && at == 4)) || !sc->cells || sc->front || sc->vista || sc->lava || sc->back_tiles)
        return;
    if (sc->sky && day)
        accent = s3d_leaf_color(sc, leaf) && turn % 3 ? ACC_CANOPY : ACC_DRIFT;
    else if (sc->sky || sc->mood == CT_MOOD_NIGHT || sc->mood == CT_MOOD_GLOOM)
        accent = ACC_MOON;
    else if (sc->mood == CT_MOOD_CAVE)
        accent = ACC_GAP;
    else if (sc->mood == CT_MOOD_STONE)
        accent = turn & 1 ? ACC_GAP : ACC_GRATE;
    else if (sc->mood == CT_MOOD_HOT)   /* (cellars: a lava place has been sent off above) */
        accent = ACC_GRATE;
    else if (tech)
        accent = at == 2 ? ACC_SEARCH : ACC_SCAN;
    scan_at = -1;
    if (accent == ACC_SCAN) {
        find_halls(sc);
        if (n_shafts)
            return;
        accent = ACC_SEARCH;
    }
    static const float apart[] = {0, 54, 260, 190, 230, 230, 250, 290}, size[] = {0, 13, 62, 25, 27, 10, 17, 46};
    uint32_t r = (map + 77) * 2654435761u | 1;
    for (int k = 0; k < 5; k++)
        spot_rnd(&r);
    for (int k = 0; k < 900 && accent && n_shafts < MAX_SPOTS; k++) {
        int x = (int)(spot_rnd(&r) * (float)sc->map_w), z = (int)(spot_rnd(&r) * (float)sc->map_h), ok = roomy(sc, x, z, accent == ACC_CANOPY ? 0 : 1) && (accent != ACC_CANOPY || s3d_leafy(sc, 16 * x + 8, 16 * z + 8));
        float px = 16.0f * (float)x + 8, pz = 16.0f * (float)z + 8, d = apart[accent];
        for (int i = 0; i < n_shafts && ok; i++)
            ok = fabsf(shaft[i].x - px) + fabsf(shaft[i].z - pz) > d;
        for (int i = 0; i < sc->n_lamps && ok; i++)   /* (a flame has the place to itself) */
            ok = abs(sc->lamp[i].x - (int)px) + abs(sc->lamp[i].y - (int)pz) > 76;
        if (ok && (s3d_is_water((int)px, (int)pz) || s3d_is_water((int)px, (int)pz - 12)))   /* (no window over the sea) */
            continue;
        if (ok && accent != ACC_CANOPY && !s3d_level_floor(sc, px, pz, 12))   /* (what falls in from above lies on the ground) */
            continue;
        int c = ok ? s3d_color_at(sc, (int)px, (int)pz) : -1;   /* (nothing is there to be lit) */
        if (c < 0 || (c & 31) + (c >> 5 & 31) + (c >> 10 & 31) < (accent >= ACC_SEARCH ? 20 : 9))
            continue;
        shaft[n_shafts].x = px + 6 * (spot_rnd(&r) - 0.5f), shaft[n_shafts].z = pz + 6 * (spot_rnd(&r) - 0.5f);
        shaft[n_shafts].y = s3d_floor_at(sc, px, pz);
        shaft[n_shafts].r = size[accent] * (0.75f + 0.5f * spot_rnd(&r));
        shaft[n_shafts++].beat = 6.28f * spot_rnd(&r);
    }
}

/* A searching light goes as far as there is a floor: not out over the dark. */
static void search_to(const ct_scene *sc, float *x, float *z, float dx, float dz, float r)
{
    float l = sqrtf(dx * dx + dz * dz), at = 0;
    for (float u = 4; l > 0.5f && u < l + 4; u += 4) {
        float far_ = fminf(u, l), px = *x + dx / l * (far_ + r), pz = *z + dz / l * (far_ + r);
        int c = s3d_color_at(sc, (int)px, (int)pz);
        if (c < 0 || (c & 31) + (c >> 5 & 31) + (c >> 10 & 31) < 9 || room_at(px, pz) < 0.5f)
            break;
        at = far_;
    }
    if (l > 0.5f)
        *x += dx / l * at, *z += dz / l * at;
}

/* The shafts nearest to the middle of the view. */
static void accent_uniforms(int P, const ct_scene *sc, int world, float a)
{
    static const float col[][3] = {{0, 0, 0}, {1.0f, 0.86f, 0.52f}, {1.0f, 0.90f, 0.62f}, {0.50f, 0.68f, 1.0f},
                                   {0.80f, 0.92f, 1.0f}, {0.72f, 0.84f, 1.0f}, {0.42f, 1.0f, 0.86f}, {1.0f, 0.16f, 0.10f}};
    static const float amt[] = {0, 0.85f, 0.34f, 0.62f, 0.75f, 0.70f, 0.55f, 1.0f};
    static const char *const nm[2][MAX_SHAFTS] = {{"uShaft[0]", "uShaft[1]", "uShaft[2]", "uShaft[3]"},
                                                  {"uShaftAmt[0]", "uShaftAmt[1]", "uShaftAmt[2]", "uShaftAmt[3]"}};
    int n = 0, use[MAX_SHAFTS], fixed_ = g.s3.look[0] > 0;     /* (a camera set by hand) */
    float now = (float)g.frame / 60.0f;
    float far_[MAX_SHAFTS], t = (float)(g.frame % 360000u) / 60.0f, mid[2] = {fixed_ ? g.s3.look[0] : (float)sc->camera_x + 128, fixed_ ? g.s3.look[1] : (float)sc->camera_y + 112};
    float on = world || sc->mode != CT_SCENE_FIELD || g.s3.rays <= 0 ? 0 : a * (1 - clampf(rain_amt + snow_amt, 0, 1)) * (sc->battle ? 0.5f : 1.0f);
    for (int k = 0; k < n_shafts && accent && on > 0.02f; k++) {
        float dx = shaft[k].x - mid[0], dz = shaft[k].z - mid[1];
        if (accent == ACC_SCAN) {       /* (from the nearest of all its length) */
            float *u = shaft[k].flat > 0.5f ? &dx : &dz;
            *u = fabsf(*u) > shaft[k].beat ? fabsf(*u) - shaft[k].beat : 0;
        }
        float d = dx * dx + dz * dz;
        if (d > 330.0f * 330.0f || room_at(shaft[k].x, shaft[k].z) < 0.5f || (n == MAX_SHAFTS && d >= far_[MAX_SHAFTS - 1]))
            continue;
        int j = n < MAX_SHAFTS ? n++ : MAX_SHAFTS - 1;
        for (; j > 0 && far_[j - 1] > d; j--)
            far_[j] = far_[j - 1], use[j] = use[j - 1];
        far_[j] = d, use[j] = k;
    }
    if (accent == ACC_SCAN) {       /* (only the one that is at it) */
        if (scan_next > now + 80 || scan_from > now)    /* (the clock began anew) */
            scan_next = now + 5;
        if (scan_at < 0 && n && !sc->battle && now >= scan_next && far_[0] < 100.0f * 100.0f) {
            scan_met = 0, scan_at = use[0], scan_from = now, scan_long = clampf(shaft[use[0]].beat / 22.0f, 3.5f, 20.0f);
            uint32_t r = (uint32_t)g.frame * 2654435761u | 1;
            for (int k = 0; k < 5; k++)
                spot_rnd(&r);
            scan_next = now + 42 + 34 * spot_rnd(&r);
        }
        if (scan_at >= 0 && now - scan_from > scan_long)
            scan_at = -1;
        int k = 0;
        while (k < n && use[k] != scan_at)
            k++;
        if (k < n)
            far_[0] = far_[k], use[0] = scan_at;
        n = k < n;
    }
    p_glUniform1i(U(P, "uShafts"), n);
    if (accent != ACC_SCAN || !n)
        scan_line[5] = 0;
    for (int k = 0; k < sc->n_objects && k < 31 && scan_line[5] > 0.02f; k++) {     /* one of the party is found: an alarm */
        const ct_scene_object *o = &sc->object[k];
        float dx = fabsf((float)o->x - scan_line[0]), dz = fabsf((float)o->y - (scan_line[2] - scan_line[1]));
        int along_z = scan_line[4] < 0.5f;
        if (!o->party || !o->n_pieces || scan_met >> k & 1 || (along_z ? dz : dx) > 6 || (along_z ? dx : dz) > scan_line[3] + 6)
            continue;
        scan_met |= 1 << k;
        if (now - alarm_at > 1.3f)
            alarm_at = now;
    }
    float since = now - alarm_at, beat_ = since >= 0 && since < 1.2f && !world ? sinf(3.14159f * since / 0.6f) : 0;    /* twice */
    alarm_ = beat_ * beat_;
    float dir[3] = {sun_dir[0], sun_dir[1], sun_dir[2]};   /* towards where it comes from */
    if (accent >= ACC_GAP)
        dir[0] = accent == ACC_SEARCH ? 0.10f : 0.22f, dir[1] = 1, dir[2] = -0.16f;
    else if (accent == ACC_MOON)
        on *= sc->sky ? 0.5f : 1, dir[0] = 0.34f, dir[1] = 1, dir[2] = -0.10f;
    v3_norm(dir);
    p_glUniform3f(U(P, "uShaftDir"), dir[0], dir[1], dir[2]);
    float gold = golden(sc) ? 1.0f : 0.0f, moon = accent == ACC_GAP ? night_now * (1 - gold) : 0;   /* (the same hole, the moon in it) */
    p_glUniform3f(U(P, "uShaftCol"), col[accent][0] + (0.46f - col[accent][0]) * moon + 0.20f * gold, col[accent][1] + (0.62f - col[accent][1]) * moon - 0.16f * gold, col[accent][2] - 0.48f * gold);
    for (int k = 0; k < n; k++) {
        float x = shaft[use[k]].x, z = shaft[use[k]].z, b = shaft[use[k]].beat, lit = amt[accent] * on;
        if (accent == ACC_CANOPY)   /* the leaves above move */
            lit *= 0.45f + 0.35f * sinf(t * 0.43f + b) + 0.2f * sinf(t * 0.29f + 2.1f * b);
        else if (accent == ACC_DRIFT)
            x += 46 * sinf(t * 0.06f + b), z += 22 * sinf(t * 0.047f + 1.7f * b), lit *= 0.75f + 0.25f * sinf(t * 0.11f + b);
        else if (accent == ACC_SEARCH)
            search_to(sc, &x, &z, 58 * sinf(t * 0.37f + b), 20 * sinf(t * 0.23f + 2 * b), 0.8f * shaft[use[k]].r);
        else if (sc->sewer)
            lit *= 1.9f + 0.15f * sinf(t * 0.31f + b);   /* (a thin cloud goes by) */
        else if (golden(sc))
            lit *= shaft[use[k]].lit;
        else
            lit *= (0.9f + 0.1f * sinf(t * 0.31f + b)) * (sc->mood == CT_MOOD_CAVE ? 0.5f : 1);
        /* (what goes past the ends of the view comes and goes gently) */
        float d = sqrtf(far_[k]);
        lit *= clampf((330.0f - d) / 70.0f, 0, 1);
        p_glUniform4f(U(P, nm[0][k]), x, shaft[use[k]].y, z + shaft[use[k]].y, accent == ACC_SCAN ? (float)HALL_HIGH : shaft[use[k]].r);
        if (accent == ACC_SCAN) {
            float u = clampf((now - scan_from) / scan_long, 0, 1), in_ = clampf(3 * u * scan_long, 0, 1) * clampf(3 * (1 - u) * scan_long, 0, 1);
            int along = shaft[use[k]].flat > 0.5f;
            scan_line[0] = x + (along ? b * (2 * u - 1) : 0), scan_line[1] = shaft[use[k]].y, scan_line[2] = z + shaft[use[k]].y + (along ? 0 : b * (2 * u - 1));
            scan_line[3] = shaft[use[k]].r, scan_line[4] = (float)along, scan_line[5] = lit * in_;
            /* (its line lies straight across the hall, from wall to wall) */
            p_glUniform4f(U(P, nm[1][k]), lit * in_, shaft[use[k]].flat > 0.5f ? 0.0f : 1.5707963f, b * (2 * u - 1) / HALL_HIGH, 2 + shaft[use[k]].r / HALL_HIGH);
            continue;
        }
        if (golden(sc)) {
            p_glUniform4f(U(P, nm[1][k]), lit, b, shaft[use[k]].torn, -shaft[use[k]].flat);
            continue;
        }
        p_glUniform4f(U(P, nm[1][k]), lit, b, sc->sewer ? 0.7f : accent == ACC_GRATE ? 1.0f : 0.0f, accent == ACC_SEARCH ? 1.0f : 0.0f);
    }
    s3d_life_drones(0, NULL, col[accent]);
}
