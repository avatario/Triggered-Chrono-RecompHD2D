// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A sea of clouds far under what flies, where the console has a flat picture
// of one that runs by (back.frag): heaped, lit by the sun, with what flies
// casting its shadow down on it. Over the lit picture, wherever that shows
// nothing else.
uniform highp sampler2D uDepth;
uniform vec3 uEye, uRight, uUp, uFwd;
uniform vec4 uProj;              // P[0][0], P[1][1], near, far
uniform vec4 uGone;              // how far it has run by, px; time, s; brightness
uniform vec3 uCol;               // the console's picture of it, on the average
uniform vec2 uSun;               // beams from beside the picture; the shadow's depth
uniform float uAspect;
uniform float uRace;             // 1: it races by, drawn out into streaks
uniform float uOver;             // clouds far over it all: how dark their shadows are
uniform float uLine;             // where the horizon is, for a land that floats (-1: looked at from straight above)
in vec2 vUV;
layout(location = 0) out vec4 oLit;

const float TOP = -96.0, FOOT = -196.0;
const vec3 L = vec3(-0.42, 1.0, 0.16);   // (to the sun; up is 1)

float hash2(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float noise2(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1.0, 0.0)), f.x),
               mix(hash2(i + vec2(0.0, 1.0)), hash2(i + vec2(1.0, 1.0)), f.x), f.y);
}
float noise3(vec3 p)
{
    float i = floor(p.y), f = fract(p.y);
    f = f * f * (3.0 - 2.0 * f);
    return mix(noise2(p.xz + i * 37.0), noise2(p.xz + (i + 1.0) * 37.0), f);
}
float dens(vec3 p, bool fine)
{
    float h = (p.y - FOOT) / (TOP - FOOT);
    if (h >= 1.0)
        return 0.0;
    vec3 q = vec3(p.x + uGone.x, p.y - 1.6 * uGone.z, p.z + uGone.y);
    if (uRace > 0.5)
        q = vec3(q.x * 1.5, q.y, q.z * 0.16);   // (from its nose to its tail)
    float big = noise2(q.xz / 150.0) * 0.55 + noise2(q.xz / 62.0 + 9.0) * 0.45;   // (banks, and the heaps on them)
    float tall = uLine > 0.0 ? 1.9 * big - 0.52 : 0.16 + 1.05 * big;   // (from a land: with the sea blue between them)
    float n = noise3(q / vec3(34.0, 26.0, 34.0)) * 0.6 + (fine ? noise3(q / 13.0 + 5.0) * 0.27 + noise3(q / 5.0 + 2.0) * 0.13 : 0.2);
    return smoothstep(0.0, 0.30, tall - h + 0.75 * (n - 0.5));
}
// How much of the sun what flies keeps from p: whether it is in the picture where p's light would come through.
float under(vec3 p)
{
    vec3 v = p + L * -p.y - uEye;
    float w = dot(v, uFwd);
    vec2 uv = vec2(dot(v, uRight) * uProj.x, dot(v, uUp) * uProj.y) / max(w, 1.0) * 0.5 + 0.5, one = vec2(uProj.x, uProj.y) / max(w, 1.0) * 0.5;
    float s = 0.0;
    for (int k = 0; k < 9; k++) {
        vec2 o = uv + (vec2(float(k % 3), float(k / 3)) - 1.0) * 3.2 * one;
        if (min(o.x, o.y) > 0.0 && max(o.x, o.y) < 1.0)
            s += step(textureLod(uDepth, o, 0.0).r, 0.99999);
    }
    return s / 9.0;
}

void main()
{
    float there = step(texture(uDepth, vUV).r, 0.99999);
    vec2 ndc = vUV * 2.0 - 1.0;
    vec3 dir = uFwd + uRight * (ndc.x / uProj.x) + uUp * (ndc.y / uProj.y);
    dir.y = min(dir.y, -0.12);
    float haze = 0.0;
    vec3 eye = uEye;
    if (uLine > 0.0) {   // (the land is painted from lower down than it is looked at)
        float up = (uLine - vUV.y) / (1.0 - uLine);
        if (up > 0.0 && there < 0.5) {
            vec3 sky = mix(vec3(0.86, 0.91, 0.95), vec3(0.20, 0.42, 0.74), smoothstep(0.0, 0.30, up));
            float wisp = noise2(vec2(vUV.x * uAspect * 3.0 + uGone.z * 0.004, up * 26.0)) * noise2(vec2(vUV.x * uAspect * 9.0, up * 60.0));
            oLit = vec4(mix(sky, vec3(0.97), smoothstep(0.24, 0.6, wisp) * 0.55) * uGone.w, 1.0);
            return;
        }
        dir = normalize(vec3(ndc.x * uAspect * 0.62, 0.70 * min(up, -0.012), -1.0));
        eye = vec3(uEye.x, 120.0, uEye.z);
        haze = exp(up * 9.0);
    }
    vec3 got = vec3(0.0);
    if (there < 0.5) {
        const int N = 22;
        float w0 = (TOP - eye.y) / dir.y, w1 = (FOOT - eye.y) / dir.y, left = 1.0;
        float jit = fract(52.9829 * fract(dot(gl_FragCoord.xy, vec2(0.06711, 0.00584))));
        float st = (w1 - w0) / float(N), each = st * length(dir), shade = -1.0;
        for (int k = 0; k < N; k++) {
            vec3 p = eye + dir * (w0 + st * (float(k) + jit));
            float d = dens(p, true);
            if (d < 0.01)
                continue;
            if (shade < 0.0)
                shade = uLine > 0.0 ? 1.0 : 1.0 - uSun.y * under(p);
            float h = (p.y - FOOT) / (TOP - FOOT);
            float deep = dens(p + L * 9.0, false) * 9.0 + dens(p + L * 26.0, false) * 17.0;
            float sun = exp(-0.085 * deep) * shade;
            if (uOver > 0.0) {   // (as scene3d.frag's cloudAt has them on what flies)
                vec2 q = p.xz - L.xz * p.y + vec2(9.0, 3.5) * uGone.z + uGone.xy;
                float o = 0.55 * noise2(q / 170.0) + 0.3 * noise2(q / 75.0 + 17.0) + 0.15 * noise2(q / 32.0 + 5.0);
                sun *= 1.0 - uOver * smoothstep(0.5, 0.66, o);
            }
            vec3 c = uCol * (vec3(0.52, 0.58, 0.70) * (0.50 + 0.50 * h) + vec3(0.58, 0.53, 0.44) * sun);
            float a = 1.0 - exp(-d * each * 0.11);
            got += left * a * c;
            left *= 1.0 - a;
            if (left < 0.02)
                break;
        }
        got += left * (uLine > 0.0 ? vec3(0.16, 0.36, 0.66) : uCol * vec3(0.34, 0.42, 0.58));   // (what lies under them, in their shade)
        if (uLine > 0.0) {   // the land's shadow, somewhere below it
            float s = 0.0;
            for (int k = 0; k < 16; k++) {
                float a = float(k) * 2.4, r = 0.011 * sqrt(float(k));
                s += step(textureLod(uDepth, vUV + vec2(-0.03, -0.17) + r * vec2(cos(a) / uAspect, sin(a)), 0.0).r, 0.99999);
            }
            got *= 1.0 - 0.34 * s / 16.0 * (1.0 - haze);
        }
        got = mix(got, vec3(0.86, 0.91, 0.95), haze);
    }
    vec3 beam = vec3(0.0);
    if (uSun.x > 0.0) {
        vec2 o = vec2(vUV.x * uAspect + 0.42, 0.30 + vUV.y);
        float way = atan(o.y, o.x), far = length(o), t = uGone.z;
        float b = 0.60 * noise2(vec2(way * 11.0 + 0.030 * t, 0.05 * t)) + 0.40 * noise2(vec2(way * 31.0 - 0.045 * t, 7.0 + 0.08 * t));
        b = smoothstep(0.42, 0.86, b) * (1.0 - smoothstep(0.35, 0.55 * uAspect + 1.15, far)) + 0.10 * exp(-far * 1.2);
        beam = vec3(1.0, 0.91, 0.70) * b * uSun.x;
    }
    oLit = vec4((got + beam) * uGone.w, 1.0 - there);
}
