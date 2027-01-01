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

void acoustics_mix(int16_t *out, int n)
{
    if (silent)
        return;
    const float dt = 1.0f / 48000;
    static float lp[2][3], rumble[2], drops[2];
    float peak = 0;
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 3; k++)
            now_[k] += (rooms[is.kind][k] - now_[k]) * 4 * dt;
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
        /* The echo of it all. */
        for (int s = 0; s < 2; s++) {
            float feed = 0.5f * (in[s] + 0.5f * (in[0] + in[1])), wet = 0;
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
    int idle = rooms[is.kind][0] <= 0 && is.rain <= 0 && now_[0] < 0.0002f && rain_ < 0.0005f && peak < 1e-5f;
    for (int k = 0; k < 3; k++)
        idle &= boom[k].loud <= 0;
    if (idle) {
        silent = 1;
        memset(comb, 0, sizeof comb);
        memset(pass, 0, sizeof pass);
        memset(low, 0, sizeof low);
    }
}
