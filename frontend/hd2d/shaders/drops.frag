// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What is in the air, blended over the lit picture (whose alpha, the lens'
// depth, stays) and soft where it meets what the depth buffer has: water at
// the foot of a fall, lit by the sun where the sun gets to it; and what
// gives light: fires, sparks, lamps, gates, the glow about them.
uniform highp sampler2D uDepth;
uniform highp sampler2DShadow uShadowMap;
uniform mat4 uLightMVP;
uniform vec3 uEye, uFwd;
uniform vec4 uProj;              // near, far, 1 / the picture's size
uniform vec4 uAir;               // brightness, time (s), sun's part, 0
uniform vec3 uTint, uRoom;
uniform vec3 uLightDir;
uniform sampler2D uLife;         // small creatures' pictures (scene3d_life.c)
uniform sampler2D uMath;         // what a spell does to the place's light (scene3d.frag)
uniform vec3 uMathAt;            // the screen's corner on the map, how much
uniform vec3 uFaded, uBleached;  // the place's colors in a fight: what is left of them; how far to white
uniform int uLamps;
uniform vec3 uLampPos[12], uLampCol[12], uLampEtc[12];
in vec2 vUV;                     // -1 to 1
in vec3 vWorld;
flat in vec4 vWhat;
flat in vec3 vCol;
in vec2 vThick;
layout(location = 0) out vec4 oLit;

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
    float i = floor(p.z), f = p.z - i;
    f = f * f * (3.0 - 2.0 * f);
    return mix(noise2(p.xy + i * vec2(37.0, 17.0)), noise2(p.xy + (i + 1.0) * vec2(37.0, 17.0)), f);
}

// Gradient noise, about -0.7 to 0.7; and how far to the nearest of scattered points.
float perlin(vec2 p)
{
    vec2 i = floor(p), f = fract(p), u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec4 a = 6.28318 * vec4(hash2(i), hash2(i + vec2(1.0, 0.0)), hash2(i + vec2(0.0, 1.0)), hash2(i + vec2(1.0, 1.0)));
    return mix(mix(dot(vec2(cos(a.x), sin(a.x)), f), dot(vec2(cos(a.y), sin(a.y)), f - vec2(1.0, 0.0)), u.x),
               mix(dot(vec2(cos(a.z), sin(a.z)), f - vec2(0.0, 1.0)), dot(vec2(cos(a.w), sin(a.w)), f - vec2(1.0, 1.0)), u.x), u.y);
}
float voronoi(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    float d = 4.0;
    for (int k = 0; k < 9; k++) {
        vec2 o = vec2(float(k % 3 - 1), float(k / 3 - 1)), q = o + vec2(hash2(i + o), hash2(i + o + 57.0)) - f;
        d = min(d, dot(q, q));
    }
    return sqrt(d);
}

// How hot (0-1) to what color, for a fire that is tint at its middle.
vec3 fireColor(float t, vec3 tint)
{
    vec3 rim, mid, hot;
    if (tint.r >= max(tint.g, tint.b) - 0.02)   // wood and wax
        rim = vec3(0.78, 0.15, 0.03), mid = vec3(1.0, 0.47, 0.09), hot = vec3(1.0, 0.83, 0.40);
    else
        rim = tint * tint * 0.55, mid = tint * 0.92, hot = mix(tint, vec3(1.0), 0.45);
    vec3 c = mix(rim, mid, smoothstep(0.0, 0.38, t));
    c = mix(c, hot, smoothstep(0.34, 0.72, t));
    return mix(c, vec3(1.0, 0.97, 0.88), 0.6 * smoothstep(0.75, 1.05, t));
}

// A fire: heat in a volume, seen through (color times opacity, opacity).
vec4 fire(vec2 uv, float tall, float seed, vec3 tint)
{
    float y = uv.y * 0.5 + 0.5, t = uAir.y + seed * 9.0, left = 1.0, calm = clamp(0.55 * tall, 0.45, 1.0);
    vec3 sum = vec3(0.0);
    if (y < 0.0)
        return vec4(0.0);
    for (int k = 0; k < 12; k++) {
        float z = (float(k) + 0.5) / 6.0 - 1.0;
        float sway = (noise3(vec3(y * 1.7 - t * 1.5, seed * 5.0, z * 0.7 + t * 0.5)) - 0.5) * 1.15 * y;
        vec2 q = vec2(uv.x + sway, z);
        float lick = 0.62 * noise3(vec3(q.x * 2.4 + seed * 3.0, y * 2.2 * tall - t * 2.6, z * 1.7)) +
                     0.38 * noise3(vec3(q.x * 5.2 - seed, y * 4.6 * tall - t * 4.4, z * 3.1));
        float wide = 0.80 * smoothstep(-0.10, 0.20, y) * pow(max(1.0 - y, 0.0), 0.62);
        float heat = 1.0 - length(q) / max(wide, 0.02) + (lick - 0.52) * (0.5 + 1.5 * y) * (0.6 + 0.6 * calm);
        float a = 1.0 - exp(-0.62 * smoothstep(0.0, 0.42, heat));
        sum += left * a * fireColor(heat * 0.95 - 0.30 * y + 0.12, tint);
        left *= 1.0 - a;
    }
    float a = 1.0 - left;
    return vec4(sum, a) * smoothstep(0.03, 0.30, a) * smoothstep(1.0, 0.86, abs(uv.x));
}

vec3 gateColor(float v)
{
    vec3 c = mix(vec3(0.03, 0.03, 0.24), vec3(0.07, 0.16, 0.52), smoothstep(0.10, 0.32, v));
    c = mix(c, vec3(0.13, 0.36, 0.78), smoothstep(0.32, 0.51, v));
    c = mix(c, vec3(0.36, 0.68, 0.95), smoothstep(0.51, 0.68, v));
    c = mix(c, vec3(0.66, 0.90, 1.0), smoothstep(0.68, 0.83, v));
    return mix(c, vec3(0.98), smoothstep(0.83, 0.95, v));
}
// A time gate, a ball whose inside turns: the small one, the open one.
vec4 gate(vec2 p, bool small)
{
    float r2 = dot(p, p), t = uAir.y, v;
    if (r2 > 1.0)
        return vec4(0.0);
    vec3 n = vec3(p, sqrt(1.0 - r2));
    if (small) {   // dark, with a star in it that beats
        float beat = 0.5 + 0.5 * sin(t * 6.0), core = 1.0 - sqrt(r2);
        float rim = 0.5 + 0.5 * sin(atan(-p.y, p.x) * 3.0 + t * 3.0 - sqrt(r2) * 7.0);
        float star = max(core * core * (0.95 + 0.35 * beat),
                         (0.09 + 0.05 * beat) / (0.06 + 14.0 * abs(p.x * p.y) + 0.4 * r2) * 0.32);
        v = max(star, 0.12 + 0.24 * rim * sqrt(r2) + 0.25 * max(n.y * n.z, 0.0));
    } else {       // its axis leans towards us; stripes wind from pole to pole
        vec3 ax = normalize(vec3(0.28, 0.34, 0.9)), e1 = normalize(cross(vec3(0.0, 1.0, 0.0), ax)), e2 = cross(ax, e1);
        float lat = acos(clamp(dot(n, ax), -1.0, 1.0)), lon = atan(dot(n, e2), dot(n, e1));
        float wave = 0.5 + 0.5 * sin(lon * 4.0 + lat * 3.4 - t * 3.2 + 0.5 * sin(lat * 5.0 - t));
        v = wave * wave * (0.62 + 0.3 * n.z) + 0.12 * max(n.y, 0.0) + 0.3 * smoothstep(0.35, 0.0, lat);
    }
    float a = smoothstep(1.0, 0.86, sqrt(r2));
    return vec4(gateColor(v) * a, a);
}

// What gives light, k as in scene3d_fx.c: color times opacity, opacity
// (0: it only adds to what is there).
vec4 glowing(int k, float r)
{
    float soft = 1.0 - smoothstep(0.75, 1.0, r);
    if (k == 3)
        return fire(vUV, vWhat.y, vWhat.z, vCol);
    if (k == 4)   // a spark
        return vec4((mix(vCol, vec3(1.0), 0.45) * exp(-r * r * 22.0) + 0.42 * vCol * exp(-r * r * 5.0)) * soft, 0.0);
    if (k == 5)   // the glow in the air
        return vec4(vCol * exp(-r * r * 4.2) * soft * (0.94 + 0.06 * sin(uAir.y * 9.0 + vWhat.z * 40.0)), 0.0);
    if (k == 6 || k == 7)
        return gate(vUV, k == 6);
    if (k == 8) {   // a lamp behind its glass
        float a = 0.92 * (1.0 - smoothstep(0.62, 1.0, r));
        return vec4(mix(vCol * 0.86, vec3(1.0), 0.55 * exp(-r * r * 5.0)) * a, a);
    }
    vec2 q = vUV * 1.5 + vWhat.z * vec2(17.0, 9.0);   // a ball of fire
    float n = 0.6 * noise2(q * 1.4 - vec2(0.0, 1.6) * uAir.y) + 0.4 * noise2(q * 3.1 - vec2(0.0, 2.4) * uAir.y);
    float a = smoothstep(0.0, 0.6, 1.0 - r - 0.6 * (n - 0.4));
    return vec4(vCol * (0.45 + 0.75 * n + 0.25 * (1.0 - r)) * a, 0.85 * a);
}

void main()
{
    float r = length(vUV), a, white = 1.0;
    int kind = int(vWhat.w + 0.5);
    float behind = texture(uDepth, gl_FragCoord.xy * uProj.zw).r * 2.0 - 1.0;
    float gap = 2.0 * uProj.x * uProj.y / (uProj.y + uProj.x - behind * (uProj.y - uProj.x)) - dot(vWorld - uEye, uFwd) + (kind == 7 ? 176.0 : 0.0);
    if (kind == 45 || kind == 49) {             // a thread of the dark: cut out hard, black, its very edge a dim crimson glow
        float t = 0.69 * uAir.y, o = vWhat.z * 61.0, y = vUV.y * 0.5 + 0.5, x = vUV.x * (kind == 45 ? 8.0 : 5.0), up = y * vCol.x;   // (px)
        if (gap < -0.5)
            discard;
        x += 1.5 * perlin(vec2(o, up * 0.13 - t * 1.1)) + 0.7 * perlin(vec2(o + 9.0, up * 0.30 - t * 2.0));
        float n = perlin(vec2(x * 0.30 + o, up * 0.085 - t * 0.9)), v = voronoi(vec2(x * 0.34 - o, up * 0.10 - t * 0.75));
        vec3 own = fract(vWhat.z * vec3(5.17, 11.9, 23.3));   // how stout it is, where it may fork, whether
        float wide = (1.25 + 1.0 * own.x + 1.3 * vCol.z * (1.0 - smoothstep(0.0, 0.20, y))) * mix(smoothstep(0.0, 0.16, y), 1.0, min(2.0 * vCol.z, 1.0)) * pow(max(1.0 - y, 0.0), 0.6);
        // some come apart into two tongues, for a while, one of them the shorter
        float fork = (kind == 45 ? vWhat.y : 0.0) * smoothstep(-0.55, -0.15, perlin(vec2(o + 3.0, t * 0.55)));
        float at = 0.16 + 0.26 * own.y, part = fork * smoothstep(9.0, 19.0, vCol.x) * smoothstep(at, at + 0.36, y), side = own.x < 0.5 ? 1.0 : -1.0;
        float one = abs(x - 3.6 * side * part), two = abs(x + 4.0 * side * part) + 1.8 * part * smoothstep(at + 0.26, at + 0.50, y);
        x = min(one, two);
        wide *= 1.0 - 0.25 * part;
        float d = wide + (1.2 + 0.8 * own.y) * n * smoothstep(0.0, 0.2, y) - 1.2 * max(v - 0.40, 0.0) - x - 1.1 * vCol.y;
        float al = clamp(d / max(fwidth(d), 1e-4) + 0.5, 0.0, 1.0);   // (one screen pixel of edge, no softness)
        if (al <= 0.0)
            discard;
        float rim = (1.0 - smoothstep(0.0, 0.75, d)) * mix(1.0, smoothstep(0.04, 0.26, y), 1.0 - vCol.y);   // (no line where it stands in its puddle)
        al *= (1.0 + 0.5 * rim) * vWhat.x * mix(0.58, 0.035, smoothstep(0.06, 0.80, y));   // (solid where it leaves the floor, thin air above)
        oLit = vec4((vec3(0.0015, 0.0, 0.001) + vec3(0.42, 0.018, 0.05) * rim) * uAir.x * al, al);
        return;
    }
    if (kind == 47) {             // an arch of it, foot to foot: climbs from both, tears loose from both
        if (gap < -0.5)
            discard;
        float t = 0.69 * uAir.y, o = vWhat.z * 61.0, k = vUV.y * 0.5 + 0.5, foot = 2.0 * min(k, 1.0 - k), x = vUV.x * vWhat.y, s = (k < 0.5 ? k : 1.0 - k) * vCol.z;   // (px from its foot)
        float half_ = k < 0.5 ? 0.0 : 31.0;
        x += 1.1 * perlin(vec2(o + half_, s * 0.13 - t * 1.0)) * smoothstep(0.0, 0.2, foot) * (1.0 - smoothstep(0.85, 1.0, foot));
        float n = mix(perlin(vec2(x * 0.30 + o + half_, s * 0.11 - t * 0.9)), perlin(vec2(x * 0.30 + o, t * 0.5)), smoothstep(0.75, 1.0, foot));
        float wide = (1.0 + 1.0 * (1.0 - smoothstep(0.0, 0.28, foot)) * (1.0 - vCol.y) + 0.5 * smoothstep(0.7, 1.0, foot)) * sqrt(clamp(s / 2.6, 0.0, 1.0));   // (its feet round)
        float d = wide + 1.1 * n * smoothstep(0.0, 0.15, foot) - abs(x);
        d -= 3.5 * smoothstep(-0.20, 0.06, foot - 1.06 * vCol.x) * (1.0 - step(0.999, vCol.x));   // (as far as it has come)
        d -= 3.8 * (1.0 - smoothstep(0.0, 0.30, foot + 0.30 - 1.2 * vCol.y + 0.35 * n)) * step(0.001, vCol.y);
        float al = clamp(d / max(fwidth(d), 1e-4) + 0.5, 0.0, 1.0);
        if (al <= 0.0)
            discard;
        float rim = (1.0 - smoothstep(0.0, 0.75, d)) * mix(smoothstep(0.03, 0.20, foot), 1.0, vCol.y);
        al *= (1.0 + 0.5 * rim) * vWhat.x * mix(0.56, 0.15, smoothstep(0.06, 0.70, foot));
        oLit = vec4((vec3(0.0015, 0.0, 0.001) + vec3(0.42, 0.018, 0.05) * rim) * uAir.x * al, al);
        return;
    }
    if (kind == 50 || kind == 51) {   // the dark that lies about (or mist, pale), as high as a waist; vUV: where on the floor it came from
        if (gap < -0.5)
            discard;
        float t = uAir.y;
        vec2 p = vUV * vec2(1.0, 1.35);
        vec2 warp = vec2(perlin(p * 0.045 + vec2(t * 0.10, 3.0)), perlin(p * 0.045 + vec2(7.0, -t * 0.09)));   // (slow coils of its own)
        p += 15.0 * warp + vec2(1.6, -0.9) * t;
        float n = perlin(p * 0.036) + 0.5 * perlin(p * 0.085 - t * 0.07) + 0.25 * perlin(p * 0.20 + t * 0.12), v = voronoi(p * 0.060 + 0.35 * warp);
        float d = 2.3 * vThick.x - 1.15 + 0.60 * n - 0.42 * max(v - 0.42, 0.0);
        if (d <= 0.0 && kind == 50)
            discard;
        if (kind == 51) {         // (soft, lit as the air is; it heaps up in billows that roll along, lit from one side)
            vec2 q = vUV * vec2(1.0, 1.35) + 12.0 * warp - vec2(7.0, 1.6) * t, lean = vec2(5.0, 6.0);
            float a = perlin(q * 0.028 + 0.5 * warp) + 0.55 * perlin(q * 0.062 - t * 0.11) + 0.28 * perlin(q * 0.14 + t * 0.17);
            float b = perlin((q - lean) * 0.028 + 0.5 * warp) + 0.55 * perlin((q - lean) * 0.062 - t * 0.11) + 0.28 * perlin((q - lean) * 0.14 + t * 0.17);
            float heap = smoothstep(-0.55, 0.55, a), lit = clamp(0.5 + 1.1 * (a - b), 0.0, 1.0);
            float am = smoothstep(0.0, 0.34, 2.3 * vThick.x - 1.15 + 0.35 * a) * smoothstep(-0.5, 7.0, gap) * vThick.y * vWhat.z * mix(0.08, 0.50, heap);
            oLit = vec4(vCol * mix(0.66, 1.10, lit) * uAir.x * am, am);
            return;
        }
        float rim = smoothstep(0.0, 0.04, d) * (1.0 - smoothstep(0.04, 0.24, d)), fold = 1.0 - smoothstep(0.0, 0.16, abs(n + 0.08)), lit = smoothstep(-0.1, 0.8, n);
        float al = smoothstep(0.0, 0.07, d) * smoothstep(-0.5, 2.5, gap) * vThick.y * vWhat.z * mix(0.20, 0.38, smoothstep(-0.55, 0.45, n)) * (1.0 + 0.7 * max(rim, 0.5 * fold));
        oLit = vec4((vec3(0.005, 0.0, 0.003) + vec3(0.50, 0.022, 0.06) * max(rim, 0.55 * fold + 0.16 * lit)) * uAir.x * al, al);
        return;
    }
    if (kind == 46 || kind == 48) {   // the puddle it comes from: round, its rim alive; or one that is drawn out to a line, and parts
        if (gap < -0.5)
            discard;
        float t = 0.69 * uAir.y, o = vWhat.z * 61.0, R = length(vUV) * vWhat.y;
        vec2 w = vUV / max(length(vUV), 1e-3);
        float line = 0.0;
        if (kind == 48) {
            vec2 p = vec2(abs(vUV.x) * vWhat.y, vUV.y * 9.0);
            float mid = 1.0 - clamp(p.x / max(vCol.y, 0.1), 0.0, 1.0), thin = vCol.x * 0.66 * (1.0 - 0.35 * mid) - 3.2 * vCol.z * (0.25 + 0.75 * mid);
            float ends = vCol.x - length(vec2(p.x - vCol.y, p.y)), bar = thin - length(vec2(max(p.x - vCol.y, 0.0), p.y));
            float h = clamp(0.5 + 0.5 * (ends - bar) / 1.6, 0.0, 1.0);   // (they run into each other)
            line = mix(bar, ends, h) + 0.4 * h * (1.0 - h) + 0.55 * perlin(vec2(vUV.x * vWhat.y * 0.28 + o, vUV.y * 2.0 + t * 0.4));
        }
        vec2 own = fract(vWhat.z * vec2(5.17, 11.9));   // (none quite round, no two alike)
        float a = 6.2832 * own.y, along = dot(w, vec2(cos(a), sin(a)));
        float d = vCol.x * (1.0 + 0.30 * own.x * (2.0 * along * along - 1.0) + 0.55 * perlin(w * 0.8 + vec2(o, t * 0.35))) - R;
        d = kind == 48 ? line : d;
        float al = clamp(d / max(fwidth(d), 1e-4) + 0.5, 0.0, 1.0);
        if (al <= 0.0)
            discard;
        float rim = 1.0 - smoothstep(0.0, 1.0, d);
        al *= (1.0 + 0.5 * rim) * 0.58 * vWhat.x;
        oLit = vec4((vec3(0.0015, 0.0, 0.001) + vec3(0.42, 0.018, 0.05) * rim) * uAir.x * al, al);
        return;
    }
    if (kind == 44) {             // the shadow of one who stands in the shaft, away from it
        float d = 0.5 - 0.5 * vUV.y, w = mix(0.62, 0.92, d);
        float al = vWhat.x * (1.0 - smoothstep(0.25, 1.0, abs(vUV.x) / w)) * smoothstep(0.0, 0.10, d) * (1.0 - smoothstep(0.35, 1.0, d));
        oLit = vec4(0.0, 0.0, 0.0, al);
        return;
    }
    if (kind == 43) {             // daylight through a painted window (scene3d_stage.c); vCol: where it is, where the floor is
        vec2 p = vWorld.xz;
        float t = (p.y - vCol.y) / (vCol.z - vCol.y), wide = mix(21.0, 50.0, clamp(t, 0.0, 1.1));
        float u = (p.x - vCol.x) / wide, at = uAir.y;
        vec3 hue = mix(vec3(0.42, 0.62, 1.0), vec3(1.0, 0.80, 0.40), smoothstep(-1.0, -0.35, u));
        hue = mix(hue, vec3(0.55, 1.0, 0.62), 0.55 * smoothstep(0.10, 0.45, u));
        hue = mix(hue, vec3(1.0, 0.48, 0.42), 0.8 * smoothstep(0.50, 0.95, u));
        // rays, each of the glass it came through, that come and go
        float ray = 0.45 * noise2(vec2(u * 4.5 + 3.0, at * 0.11)) + 0.35 * noise2(vec2(u * 10.0 - 7.0, at * 0.17 + 5.0)) + 0.20 * noise2(vec2(u * 21.0, at * 0.23));
        float haze = 0.75 + 0.5 * (noise2(p * 0.045 + vec2(at * 0.10, -at * 0.16)) - 0.5);
        float shaft = smoothstep(1.02, 0.25, abs(u)) * smoothstep(0.10, 0.42, t) * (1.0 - smoothstep(0.72, 1.06, t)) * mix(0.85, 1.0, t) * smoothstep(0.24, 0.72, ray) * haze;
        // the window itself, lit from behind
        vec2 w = (p - vCol.xy) / vec2(40.0, 52.0);
        float glow = exp(-2.6 * dot(w, w));
        // and its picture on the floor, out of focus
        vec2 f = (p - vec2(vCol.x, vCol.z)) / vec2(47.0, 31.0);
        float on = 1.0 - smoothstep(0.55, 1.02, length(f));
        vec2 g = vec2(f.x * 3.4 + 0.4 * sin(f.y * 3.0), f.y * 3.0), c = floor(g), e = abs(fract(g) - 0.5);
        float pick = hash2(c + 11.0), pane = smoothstep(0.50, 0.30, max(e.x, e.y));
        vec3 glass = pick < 0.34 ? vec3(1.0, 0.78, 0.34) : pick < 0.56 ? vec3(0.40, 0.62, 1.0) : pick < 0.78 ? vec3(0.45, 0.95, 0.55) : vec3(1.0, 0.42, 0.36);
        vec3 sum = mix(hue, vec3(1.0, 0.93, 0.74), 0.45) * shaft * 0.32 + vec3(1.0, 0.82, 0.45) * glow * 0.07 +
                   (mix(vec3(1.0, 0.9, 0.7), glass, 0.75) * pane * 0.13 + vec3(0.05, 0.045, 0.035)) * on;
        oLit = vec4(sum * vWhat.x * uAir.x, 0.0);
        return;
    }
    if (kind == 42) {             // a ball of an explosion (scene3d_bolt.c); vCol.x: how old, 0-1
        float age = vCol.x, t = uAir.y * 1.2 + vWhat.z * 31.0;
        vec2 q = vUV * 1.7 + vWhat.z * vec2(17.0, 9.0);
        float n = 0.62 * noise3(vec3(q * 1.3, t)) + 0.38 * noise3(vec3(q * 3.1, t * 1.7));
        float body = smoothstep(0.0, 0.34, 1.0 - r - 0.75 * (n - 0.30) - 0.35 * age);
        float heat = clamp(0.62 * (1.0 - r) + 0.85 * n + 0.24 - 1.45 * age, 0.0, 1.05);
        vec3 c = mix(vec3(0.075, 0.062, 0.058) * (0.7 + 0.6 * n), fireColor(heat, vec3(1.0, 0.6, 0.2)), smoothstep(0.02, 0.30, heat));
        float al = body * vWhat.x * mix(0.50, 0.88, smoothstep(0.0, 0.4, heat)) * (1.0 - smoothstep(0.55, 1.0, age)) * smoothstep(-3.0, 1.0, gap);
        if (al < 0.004)
            discard;
        oLit = vec4(c * uAir.x * al, al);
        return;
    }
    if (kind == 41) {             // lightning: a piece of a stroke (scene3d_bolt.c); vUV.x: across it
        if (gap < -1.5)
            discard;
        float x = abs(vUV.x), hot = 1.0 - smoothstep(0.10, 0.24, x), glow = exp(-5.0 * x * x) - exp(-5.0);
        oLit = vec4((vec3(0.95, 0.98, 1.0) * hot * 1.25 + vCol * glow * 0.38) * uAir.x * vWhat.x, 0.5 * hot * vWhat.x);
        return;
    }
    if (kind == 40) {             // ice: a facet (scene3d_ice.c); vUV: where between its corners, .y: which edges are edges
        if (gap < -0.5)
            discard;
        vec3 n = normalize(cross(dFdx(vWorld), dFdy(vWorld))), V = normalize(uEye - vWorld);
        bool front = dot(n, V) > 0.0;
        n = front ? n : -n;
        vec3 b = vec3(vUV, 1.0 - vUV.x - vUV.y), w = max(fwidth(b), vec3(1e-4));
        int real = int(vWhat.y + 0.5);
        vec3 line = 1.0 - smoothstep(vec3(0.6) * w, 2.0 * w, b), soft = 1.0 - smoothstep(0.0, 0.16, b) ;
        vec3 is = vec3(real & 1, (real >> 1) & 1, (real >> 2) & 1);
        float edge = max(line.x * is.x, max(line.y * is.y, line.z * is.z)), near_ = max(soft.x * is.x, max(soft.y * is.y, soft.z * is.z));
        float rim = pow(1.0 - clamp(dot(n, V), 0.0, 1.0), 2.5);
        vec3 h = normalize(V + uLightDir);
        float shine = pow(max(dot(n, h), 0.0), 38.0) + 0.22 * pow(max(dot(n, normalize(V + vec3(-0.5, 0.7, 0.4))), 0.0), 16.0);
        // cloudy veins and a few trapped bubbles in it
        float vein = noise3(vWorld * vec3(0.16, 0.055, 0.16) + vWhat.z * 7.0), fine = noise3(vWorld * vec3(0.45, 0.20, 0.45));
        float cloud = smoothstep(0.52, 0.82, vein) * 0.5 + smoothstep(0.60, 0.85, fine) * 0.25;
        float deep = 0.58 + 0.42 * clamp(0.5 + 0.6 * dot(n, normalize(vec3(-0.35, 0.8, 0.5))), 0.0, 1.0);
        edge *= 1.0 - 0.75 * smoothstep(0.05, 0.16, max(w.x, max(w.y, w.z)));   // (a small piece is no outline)
        vec3 c = mix(vec3(0.09, 0.17, 0.52), vec3(0.34, 0.58, 1.0), clamp(deep * deep + 0.45 * vWhat.z - 0.25, 0.0, 1.0));
        c += vec3(0.30, 0.42, 0.55) * cloud + vec3(0.72, 0.86, 1.0) * (0.50 * edge + 0.10 * near_) + vec3(0.55, 0.72, 0.95) * rim * 0.35 + vec3(1.0) * shine * 0.7;
        float alpha = (front ? 0.50 : 0.34) + 0.35 * cloud + 0.30 * edge + 0.12 * near_ + 0.35 * rim + 0.7 * shine;
        alpha = clamp(alpha, 0.0, 0.96) * vWhat.x * smoothstep(-0.5, 1.5, gap);
        oLit = vec4(min(c, vec3(1.0)) * uAir.x * alpha, alpha);
        return;
    }
    if (kind >= 20) {             // what boils (scene3d_pits.c): 20 a bubble, 21 a splash, 22 a ring, 23 smoke; 10 more: lava
        bool hot = kind >= 30;
        int k = hot ? kind - 10 : kind;
        vec3 n = vec3(vUV, sqrt(max(1.0 - r * r, 0.0))), c = vCol;
        if (k == 20) {
            float shine = smoothstep(0.22, 0.0, length(vUV - vec2(-0.32, 0.38)));
            a = (1.0 - smoothstep(0.88, 1.0, r)) * (0.72 + 0.28 * r * r) * smoothstep(-0.75, -0.2, vUV.y);
            c = c * (0.72 + 0.40 * max(n.y, -0.5) + 0.22 * smoothstep(0.55, 0.9, r)) + (hot ? vec3(0.9, 0.7, 0.25) : vec3(0.75)) * shine * 0.7;
        } else if (k == 21) {
            a = 1.0 - smoothstep(0.65, 1.0, r);
            c = c * (0.85 + 0.35 * n.y) + 0.3 * smoothstep(0.35, 0.0, length(vUV - vec2(-0.25, 0.3)));
        } else if (k == 22) {
            a = (1.0 - smoothstep(0.0, 0.2, abs(r - 0.78))) * 0.85;
            c *= 1.12;
        } else {
            vec2 q = vUV * 1.5 + vWhat.z * vec2(17.0, 9.0);
            float m = 0.6 * noise2(q + 0.25 * uAir.y) + 0.4 * noise2(q * 2.4 - 0.3 * uAir.y);
            a = smoothstep(0.0, 0.8, 1.0 - r - 0.6 * (m - 0.35)) * smoothstep(0.0, 4.0, gap);
            c *= 0.85 + 0.3 * vUV.y + 0.2 * m;
        }
        a *= vWhat.x * (k == 23 ? 1.0 : smoothstep(-2.5, -1.0, gap));
        if (a < 0.006)
            discard;
        vec3 light = vec3(1.05);
        if (!hot) {
            vec4 m = uLightMVP * vec4(vWorld, 1.0);
            m.xyz = m.xyz / m.w * 0.5 + 0.5;
            float day = any(lessThan(m.xy, vec2(0.0))) || any(greaterThan(m.xy, vec2(1.0))) ? 1.0 : texture(uShadowMap, vec3(m.xy, m.z - 0.004));
            light = mix(1.0 - uAir.z, 1.0, day) * uTint * (1.0 - uRoom.x);
            for (int i = 0; i < 12; i++) {
                if (i >= uLamps)
                    break;
                float d = max(1.0 - length(uLampPos[i] - vWorld) / uLampEtc[i].x, 0.0);
                light += uLampCol[i] * 0.7 * d * d;
            }
        }
        oLit = vec4(min(c * light, vec3(0.94)) * uAir.x * a, a);
        return;
    }
    if (kind >= 13 && kind <= 15) {             // dust (scene3d_air.h), in the light here
        float t = uAir.y, y = vUV.y * 0.5 + 0.5;
        if (kind == 13) {         // a puff that comes apart
            vec2 q = vUV * 1.5 + vWhat.z * vec2(17.0, 9.0);
            float n = 0.6 * noise2(q + 0.25 * t) + 0.4 * noise2(q * 2.4 - 0.3 * t);
            a = smoothstep(0.0, 0.9, 1.0 - r - 0.5 * (n - 0.35)) * smoothstep(0.0, 0.6 * vWhat.y, gap + 0.15 * vWhat.y);
        } else if (kind == 14) {  // a whirl: bands that climb round a funnel
            float x = vUV.x - 0.16 * sin(2.6 * y - 2.2 * t) * y - 0.05 * sin(9.0 * y - 5.0 * t);
            float wide = 0.17 + 0.58 * pow(y, 1.2), u = x / wide;
            if (abs(u) > 1.0)
                discard;
            float way = asin(u), spin = 7.0 * t;
            float n = 0.62 * noise3(vec3(2.0 * cos(way + spin) + 9.0, 2.0 * sin(way + spin), 5.0 * y - 2.4 * t)) +
                      0.38 * noise3(vec3(4.5 * cos(way + spin) + 9.0, 4.5 * sin(way + spin), 13.0 * y - 4.0 * t));
            float m = noise3(vec3(2.0 * cos(spin - way) + 3.0, 2.0 * sin(spin - way), 5.0 * y - 2.4 * t));   // its far side
            a = (0.26 + 0.70 * smoothstep(0.34, 0.72, n) + 0.30 * smoothstep(0.40, 0.75, m)) * sqrt(max(1.0 - u * u, 0.0)) *
                (1.0 - smoothstep(0.55, 1.0, y)) * smoothstep(-2.0, 1.0, gap);
            white = 0.42 + 0.72 * smoothstep(0.30, 0.75, n) - 0.22 * u;
        } else {                  // sand that runs from above
            float fall = vWhat.y, head = 1.0 - fall * 2.6, tail = 1.0 - max(fall - 5.0, 0.0) * 1.6;
            float n = noise2(vec2(vUV.x * 3.0 + vWhat.z * 40.0, y * 26.0 + 30.0 * t)), thin = 0.30 + 0.40 * (1.0 - y);
            a = (1.0 - smoothstep(0.3 * thin, thin, abs(vUV.x + 0.10 * sin(y * 9.0 + t)))) * (0.35 + 0.65 * n) * step(head, y) *
                (1.0 - smoothstep(tail - 0.1, tail, y)) * (1.0 - smoothstep(0.7, 1.0, y)) * smoothstep(-1.0, 0.6, gap);
        }
        a *= vWhat.x;
        if (a < 0.004)
            discard;
        vec4 m = uLightMVP * vec4(vWorld, 1.0);
        m.xyz = m.xyz / m.w * 0.5 + 0.5;
        float day = any(lessThan(m.xy, vec2(0.0))) || any(greaterThan(m.xy, vec2(1.0))) ? 1.0 : texture(uShadowMap, vec3(m.xy, m.z - 0.004));
        vec3 light = mix(1.0 - uAir.z, 1.0, day) * uTint * (1.0 - uRoom.x);
        for (int k = 0; k < 12; k++) {
            if (k >= uLamps)
                break;
            float d = max(1.0 - length(uLampPos[k] - vWorld) / uLampEtc[k].x, 0.0);
            light += uLampCol[k] * 0.7 * d * d;
        }
        oLit = vec4(min(vCol * white * light, vec3(0.94)) * uAir.x * a, a);
        return;
    }
    if (kind >= 11) {             // a shade on the ground
        float dark;
        if (kind == 12) {
            dark = (gap < -2.0 ? 0.0 : 1.0) * (1.0 - smoothstep(0.5, 1.0, r));
        } else {                  // of what flies at vCol: where the light past it gets to
            vec3 to = vWorld - uEye, p = uEye + to * ((gap + dot(to, uFwd)) / dot(to, uFwd));
            float up = vCol.y - p.y, far_ = clamp(up / 90.0, 0.0, 1.0);
            vec2 q = p.xz + uLightDir.xz * up / uLightDir.y - vCol.xz, f = vec2(cos(vWhat.z), sin(vWhat.z));
            q = vec2(dot(q, f), abs(q.x * -f.y + q.y * f.x)) / vWhat.y;   // along, across
            float wide = mix(0.34, 0.06, clamp(q.y, 0.0, 1.0)), soft = 0.10 + 0.30 * far_;
            dark = (1.0 - smoothstep(wide - soft * 0.5, wide + soft, abs(q.x + 0.28 * q.y))) * (1.0 - smoothstep(1.0 - soft, 1.0 + soft * 0.5, q.y));
            dark = up < 0.0 || behind > 0.9998 ? 0.0 : dark;
        }
        if (dark * vWhat.x < 0.004)
            discard;
        oLit = vec4(0.0, 0.0, 0.0, dark * vWhat.x);
        return;
    }
    if (kind == 10) {             // a creature: its picture's pixels, in the light here
        int size = int(vWhat.y + 0.5), cell = int(vWhat.z + 0.5);
        ivec2 wh = ivec2(size & 31, size >> 5);
        vec2 at = clamp(vec2(vUV.x, -vUV.y) * 0.5 + 0.5, 0.0, 0.999);
        vec4 c = texelFetch(uLife, ivec2(cell & 7, cell >> 3) * 16 + ivec2(at * vec2(wh)), 0);
        if (c.a < 0.5 || gap < -1.2)
            discard;
        vec4 m = uLightMVP * vec4(vWorld, 1.0);
        m.xyz = m.xyz / m.w * 0.5 + 0.5;
        float day = any(lessThan(m.xy, vec2(0.0))) || any(greaterThan(m.xy, vec2(1.0))) ? 1.0 : texture(uShadowMap, vec3(m.xy, m.z - 0.004));
        vec3 light = mix(1.0 - uAir.z, 1.0, day) * uTint * (1.0 - uRoom.x);
        for (int k = 0; k < 12; k++) {
            if (k >= uLamps)
                break;
            float d = max(1.0 - length(uLampPos[k] - vWorld) / uLampEtc[k].x, 0.0);
            light += uLampCol[k] * 0.7 * d * d;
        }
        vec3 own = min(c.rgb * vCol * light, vec3(0.94)) * uFaded;
        own += (1.0 - own) * uBleached;
        if (uMathAt.z > 0.0) {    // (a spell's light and dark fall on it too)
            vec2 sp = (vec2(vWorld.x, vWorld.z - vWorld.y) - uMathAt.xy) / vec2(256.0, 224.0);
            vec4 q = texture(uMath, clamp(sp, vec2(0.004), vec2(0.996)));
            own = min(own * mix(1.0, clamp((q.a * 255.0 - 128.0) / 127.0, 0.0, 1.0), uMathAt.z) + max(q.rgb * 2.0 - 1.012, vec3(0.0)) * uMathAt.z, vec3(1.0));
        }
        oLit = vec4(own * uAir.x, 1.0) * vWhat.x;
        return;
    }
    if (kind > 2) {
        if (gap < -6.0)
            discard;
        vec4 g = glowing(kind, r) * vWhat.x * (kind == 5 ? smoothstep(-6.0, 6.0, gap) : smoothstep(-1.5, 1.0, gap));
        if (max(g.a, max(g.r, max(g.g, g.b))) < 0.003)
            discard;
        oLit = vec4(min(g.rgb, vec3(1.0)) * uAir.x, g.a);
        return;
    }
    if (vWhat.w < 0.5) {          // a drop: bright in the middle, a little glint above it
        a = 1.0 - smoothstep(0.55, 1.0, r);
        white = 0.86 + 0.3 * (1.0 - smoothstep(0.0, 0.5, length(vUV - vec2(-0.2, 0.3))));
    } else if (vWhat.w < 1.5) {   // spray: a cloud that comes apart
        vec2 q = vUV * 1.6 + vWhat.z * vec2(17.0, 9.0);
        float n = 0.6 * noise2(q + 0.3 * uAir.y) + 0.4 * noise2(q * 2.3 - 0.4 * uAir.y);
        a = smoothstep(0.0, 0.8, 1.0 - r - 0.55 * (n - 0.35));
        a *= a * (3.0 - 2.0 * a);
        white = 0.94 + 0.12 * vUV.y;
    } else {                      // a ring that runs out over the water
        float n = noise2(vUV * 3.0 + vWhat.z * 23.0);
        a = (1.0 - smoothstep(0.0, 0.16, abs(r - 0.8))) * smoothstep(0.2, 0.7, n);
    }
    // How far in front of the surface behind it: none of it past that.
    a *= vWhat.w < 0.5 ? step(-0.4, gap) : vWhat.w < 1.5 ? smoothstep(0.0, 0.7 * vWhat.y, gap) : step(-1.5, gap);
    a *= vWhat.x;
    if (a < 0.004)
        discard;
    vec4 s = uLightMVP * vec4(vWorld, 1.0);
    s.xyz = s.xyz / s.w * 0.5 + 0.5;
    float sun = any(lessThan(s.xy, vec2(0.0))) || any(greaterThan(s.xy, vec2(1.0))) ? 1.0 : texture(uShadowMap, vec3(s.xy, s.z - 0.002));
    vec3 col = vec3(0.84, 0.90, 0.94) * white * mix(1.0 - uAir.z, 1.0, sun) * uTint * (1.0 - uRoom.x);
    oLit = vec4(min(col, vec3(0.94)) * uAir.x * a, a);
}
