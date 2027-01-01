/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * acoustics.h. The echo is eight feedback combs and two allpasses a side,
 * quiet: one is to notice it when it is gone. All that changes does so over
 * half a second or more, so that no door clicks. */
#include "acoustics.h"

#include <math.h>
#include <string.h>

#define COMBS 6
#define LONGEST 2600
static const int comb_len[COMBS] = {1213, 1361, 1523, 1693, 1867, 2039}, pass_len[2] = {241, 607};
/* wet, feedback, how much of the high tones each round takes */
static const float rooms[ACOUSTICS_KINDS][3] = {
    [ACOUSTICS_OPEN] = {0, 0.50f, 0.6f},
    [ACOUSTICS_ROOM] = {0.040f, 0.58f, 0.55f},
    [ACOUSTICS_HALL] = {0.030f, 0.82f, 0.38f},
    [ACOUSTICS_CAVE] = {0.030f, 0.86f, 0.48f},
    [ACOUSTICS_METAL] = {0.036f, 0.74f, 0.16f},
};
static float comb[2][COMBS][LONGEST], low[2][COMBS], pass[2][2][LONGEST];
static int comb_at[COMBS], pass_at[2];
static acoustics_place is;
static float now_[3], rain_, walls_, dc[2];
static int silent = 1;   /* nothing of it is left to hear */
static struct { float wait, t, loud; } boom[3];
static float was_flash;
static uint32_t seed_ = 0x1234567u;

static float noise(void)
{
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return (float)(int32_t)seed_ / 2147483648.0f;
}

void acoustics_set(const acoustics_place *p)
{
    is = *p;
    if (is.kind < 0 || is.kind >= ACOUSTICS_KINDS)
        is.kind = ACOUSTICS_OPEN;
    if (!is.on)
        is.kind = ACOUSTICS_OPEN, is.rain = is.flash = 0;
    if (is.flash > 0.35f && was_flash <= 0.35f)   /* far off: some seconds behind its light */
        for (int k = 0; k < 3; k++)
            if (boom[k].loud <= 0) {
                boom[k].wait = 0.7f + 1.1f * (1 + noise());
                boom[k].t = 0;
                boom[k].loud = is.flash > 1 ? 1 : is.flash;
                break;
            }
    was_flash = is.flash;
    for (int k = 0; k < 3; k++)
        if (boom[k].loud > 0 || is.rain > 0.001f)
            silent = 0;
    if (rooms[is.kind][0] > 0)
        silent = 0;
}

/* What a cave does by itself: drops into water, the wind in a crack near a
   way out, far off a rumble, and then some gravel that comes down. Faint. */
static struct { float amt, drop_wait, drop_t, drop_f, drop_loud, far_wait, far_t, wind[3], swell; } cave = {.drop_wait = 1.5f, .far_wait = 14, .far_t = -1, .drop_t = 9};
static float cave_sound(float dt, float *side)
{
    float v = 0;
    cave.drop_wait -= dt;
    if (cave.drop_wait <= 0) {
        cave.drop_wait = 1.1f + 2.4f * (1 + noise());
        cave.drop_t = 0, cave.drop_f = 900 + 420 * noise(), cave.drop_loud = 0.35f + 0.3f * (1 + noise());
    }
    if (cave.drop_t < 0.25f) {   /* (its tone runs up as the hole it makes closes) */
        cave.drop_t += dt;
        float t = cave.drop_t;
        v += 0.050f * cave.drop_loud * sinf(6.28318f * (cave.drop_f * t + 2600 * t * t)) * expf(-26 * t) * (1 - expf(-900 * t));
    }
    cave.far_wait -= dt;
    if (cave.far_wait <= 0)
        cave.far_wait = 34 + 16 * (1 + noise()), cave.far_t = 0;
    if (cave.far_t >= 0) {
        static float low_[2], grit;
        float t = cave.far_t += dt;
        low_[0] += (noise() - low_[0]) * 0.007f;
        low_[1] += (low_[0] - low_[1]) * 0.02f;
        v += 1.3f * low_[1] * (1 - expf(-1.6f * t)) * expf(-0.55f * t);
        float some = t > 1.4f ? expf(-1.1f * (t - 1.4f)) : 0;
        grit = grit * 0.80f + (noise() > 1 - 0.0016f * some ? noise() : 0);
        v += 0.030f * grit * some;
        if (t > 9)
            cave.far_t = -1;
    }
    cave.swell += dt;
    float blow = is.way_out * is.way_out * (0.5f + 0.3f * sinf(0.53f * cave.swell) + 0.2f * sinf(1.31f * cave.swell + 1));
    if (blow > 0.001f) {   /* a narrow band that wanders */
        float f = 0.060f + 0.014f * sinf(0.71f * cave.swell) + 0.008f * sinf(1.9f * cave.swell), q = 0.05f;
        cave.wind[0] += f * cave.wind[1];
        cave.wind[1] += f * (noise() - cave.wind[0] - q * cave.wind[1]);
        v += 0.0032f * blow * cave.wind[0];
    }
    *side = 0.3f * sinf(0.9f * cave.swell);
    return v;
}

void acoustics_mix(int16_t *out, int n)
{
    if (silent)
        return;
    const float dt = 1.0f / 48000;
    static float lp[2][3], rumble[2], drops[2];
    float peak = 0;
    for (int i = 0; i < n; i++) {
        float want[3] = {rooms[is.kind][0], rooms[is.kind][1], rooms[is.kind][2]};
        if (is.kind == ACOUSTICS_CAVE || is.kind == ACOUSTICS_HALL) {   /* a low passage is dull and short */
            want[0] *= 0.75f + 0.45f * is.size;
            want[1] -= 0.20f * (1 - is.size);
            want[2] += 0.22f * (1 - is.size);
        }
        for (int k = 0; k < 3; k++)
            now_[k] += (want[k] - now_[k]) * 4 * dt;
        rain_ += (is.rain - rain_) * 1.5f * dt;
        walls_ += (is.walls - walls_) * 5 * dt;
        float in[2] = {out[2 * i] / 32768.0f, out[2 * i + 1] / 32768.0f}, add[2] = {0, 0};
        /* The rain: a hiss with drops in it. Walls take its high tones. */
        float cut = walls_ > 0.01f ? 0.55f * (1 - walls_) + 0.045f * walls_ : 0.55f;
        for (int s = 0; s < 2 && rain_ > 0.0005f; s++) {
            float r = noise(), d = noise();
            drops[s] = drops[s] * 0.985f + (d > 0.9988f ? 2.2f * r : 0);
            float v = 0.030f * r + 0.05f * drops[s] * noise();
            lp[s][0] += (v - lp[s][0]) * cut;
            lp[s][1] += (lp[s][0] - lp[s][1]) * cut;
            lp[s][2] += (lp[s][1] - lp[s][2]) * 0.004f;   /* (and no boom) */
            add[s] = (lp[s][1] - lp[s][2]) * rain_ * (1 + 0.8f * walls_);
        }
        /* Thunder: low, in rolls that grow fainter. */
        for (int k = 0; k < 3; k++) {
            if (boom[k].loud <= 0)
                continue;
            if (boom[k].wait > 0) {
                boom[k].wait -= dt;
                continue;
            }
            float t = boom[k].t += dt, roll = 0.55f + 0.45f * sinf(5.1f * t + 1.7f * sinf(2.3f * t));
            float env = (1 - expf(-9 * t)) * expf(-0.85f * t) * roll * boom[k].loud * (1 - 0.45f * walls_);
            for (int s = 0; s < 2; s++) {
                rumble[s] += (noise() - rumble[s]) * 0.0085f;
                add[s] += 1.5f * env * rumble[s];
            }
            if (t > 6)
                boom[k].loud = 0;
        }
        cave.amt += ((is.kind == ACOUSTICS_CAVE ? 1.0f : 0.0f) - cave.amt) * 1.5f * dt;
        float own = 0, side = 0;
        if (cave.amt > 0.002f)
            own = cave.amt * cave_sound(dt, &side);
        for (int s = 0; s < 2; s++)
            add[s] += own * (1 + (s ? side : -side));
        /* The echo of it all. */
        for (int s = 0; s < 2; s++) {
            float feed = 0.5f * (in[s] + 0.5f * (in[0] + in[1])) + 3.0f * own, wet = 0;
            for (int k = 0; k < COMBS; k++) {
                int len = comb_len[k] + 37 * s, at = comb_at[k] % len;
                float v = comb[s][k][at];
                low[s][k] += (v - low[s][k]) * (1 - now_[2]);
                comb[s][k][at] = feed + low[s][k] * now_[1] + 1e-18f;
                wet += v;
            }
            for (int k = 0; k < 2; k++) {
                int len = pass_len[k] + 19 * s, at = pass_at[k] % len;
                float v = pass[s][k][at];
                pass[s][k][at] = wet + 0.5f * v;
                wet = v - 0.5f * wet;
            }
            dc[s] += (wet - dc[s]) * 0.01f;   /* (the low tones don't pile up) */
            add[s] += (wet - dc[s]) * now_[0];
            peak = fabsf(add[s]) > peak ? fabsf(add[s]) : peak;
        }
        for (int k = 0; k < COMBS; k++)
            if (++comb_at[k] == comb_len[k] * (comb_len[k] + 37))
                comb_at[k] = 0;
        for (int k = 0; k < 2; k++)
            if (++pass_at[k] == pass_len[k] * (pass_len[k] + 19))
                pass_at[k] = 0;
        for (int s = 0; s < 2; s++) {
            float v = in[s] + add[s], a = fabsf(v);
            if (a > 0.9f)   /* never a hard clip */
                v = (v < 0 ? -1 : 1) * (0.9f + 0.1f * (1 - expf(-(a - 0.9f) / 0.1f)));
            out[2 * i + s] = (int16_t)(v * 32767.0f);
        }
    }
    int idle = rooms[is.kind][0] <= 0 && is.rain <= 0 && now_[0] < 0.0002f && cave.amt < 0.003f && rain_ < 0.0005f && peak < 1e-5f;
    for (int k = 0; k < 3; k++)
        idle &= boom[k].loud <= 0;
    if (idle) {
        silent = 1;
        memset(comb, 0, sizeof comb);
        memset(pass, 0, sizeof pass);
        memset(low, 0, sizeof low);
    }
}
