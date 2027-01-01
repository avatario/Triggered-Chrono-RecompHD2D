/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Part of hd2d.c: the time of day and the weather, out of doors. Both go by
 * the time played alone, so that they are the same on either side of a door:
 * forty minutes a day, a third of it dusk, night and dawn; a shower now and
 * then, that leaves puddles for the sun to dry. Only to be seen; where the
 * game's own picture is of a night, a storm or snow, it is as it was. */
static float night_now, dusk_now, shower, soaked;

static float hour_wave(float t, float a, float b, float c)
{
    return 0.5f * sinf(t / a) + 0.3f * sinf(t / b + 1.3f) + 0.2f * sinf(t / c + 4.1f);
}
static int open_air(const ct_scene *sc)   /* where the hours and the showers come */
{
    if (sc->mode == CT_SCENE_WORLD)
        return sc->climate != CT_CLIMATE_ENCHANTED && sc->climate != CT_CLIMATE_DOOMED;
    return sc->sky && !sc->lifeless && !dim_sky && !sc->front && !sc->vista && !sc->back_tiles && !sc->lava && (sc->mood == CT_MOOD_DAY || sc->mood == CT_MOOD_PLAIN || sc->mood == CT_MOOD_NIGHT);
}
static int showers_here(const ct_scene *sc)
{
    return sc->mode == CT_SCENE_FIELD && open_air(sc) && sc->mood != CT_MOOD_PLAIN && !falling(sc) && !(sc->life & (CT_LIFE_COLD | CT_LIFE_SNOW | CT_LIFE_ASH)) && !sc->battle;
}
static void hours_step(void)
{
    static int set = 0;
    static float hour = -1, rain = -1, wet = -1;
    if (!set) {   /* (to look at one: 0-1 each) */
        const char *v;
        set = 1;
        hour = (v = getenv("CT_HD2D_NIGHT")) ? (float)atof(v) : -1;
        rain = (v = getenv("CT_HD2D_RAIN")) ? (float)atof(v) : -1;
        wet = (v = getenv("CT_HD2D_WET")) ? (float)atof(v) : -1;
    }
    float t = (float)(g.frame % 51840000u) / 60.0f, p = fmodf(t / 2400.0f + 0.10f, 1);
#define STEP_(a, b) clampf((p - (a)) / ((b) - (a)), 0, 1)
    float in = STEP_(0.66f, 0.74f), out = STEP_(0.90f, 0.97f), n = in * in * (3 - 2 * in) * (1 - out * out * (3 - 2 * out));
#undef STEP_
    night_now = user_hours ? hour >= 0 ? hour : n : 0;
    dusk_now = 4 * night_now * (1 - night_now);
    float s = clampf((hour_wave(t, 97, 61, 23) - 0.62f) / 0.12f, 0, 1);
    shower += ((user_hours && weather_on() ? rain >= 0 ? rain : s : 0) - shower) * 0.004f;
    if (rain >= 0)
        shower = rain;
    soaked = clampf(soaked + (shower > 0.05f ? shower / 35.0f : -(1 - 0.6f * night_now) / 170.0f) / 60.0f, 0, 1);
    if (wet >= 0)
        soaked = wet;
}
static void mix3(float *a, const float *b, float k) { for (int i = 0; i < 3; i++) a[i] += (b[i] - a[i]) * k; }
/* The light of the hour over mood m. */
static void hours_mood(const ct_scene *sc, mood *m)
{
    if (!open_air(sc))
        return;
    static const float low_key[3] = {0.80f, 0.50f, 0.27f}, low_tint[3] = {1.08f, 0.97f, 0.88f}, low_haze[3] = {0.56f, 0.40f, 0.36f};
    const mood *dark = &moods[CT_MOOD_NIGHT];
    float n = 0.9f * night_now, d = 0.55f * dusk_now;
    mix3(m->key, dark->key, n), mix3(m->shade, dark->shade, n), mix3(m->tint, dark->tint, n), mix3(m->haze, dark->haze, n);
    mix3(m->key, low_key, d), mix3(m->tint, low_tint, d), mix3(m->haze, low_haze, d);
    for (int k = 0; k < 3; k++)
        m->tint[k] *= 1 - night_now * (sc->mood == CT_MOOD_NIGHT && sc->mode == CT_SCENE_FIELD ? 0.35f : 1.0f) * (k == 0 ? 0.34f : k == 1 ? 0.26f : 0.12f);
}
