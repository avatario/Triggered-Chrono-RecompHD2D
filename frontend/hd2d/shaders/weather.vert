// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Weather, and what else drifts in the air: no buffers, each flake, drop or
// leaf is worked out here from its number. They fill a box about the place
// looked at, and what leaves it on one side comes in on the other.
uniform mat4 uMVP;
uniform int uWhere;              // over a world map: 1: where it is frozen, 2: near fire, 3: where it is not frozen
uniform float uLand;            // 0: there is no map from above to land on
uniform vec3 uBox, uBoxSize;     // the middle of its floor; how large it is, px
uniform vec3 uGone, uBlow;       // how far the air has carried them, and how fast it does, px a second
uniform vec3 uRight, uUp, uEye;
uniform vec4 uKind;              // kind, time (s), size (px), opacity
uniform highp sampler2D uTop;    // the map from above
uniform sampler2D uWet;          // its water (scene3d_water.h), by place in the picture
uniform int uWins;               // windows the sun comes in through (rays.frag)
uniform vec4 uWin[8];
uniform float uWinZ[8];
uniform vec3 uBeam;
out vec2 vUV;
out vec3 vWorld;
flat out vec4 vWhat;             // kind, opacity, size, a number of its own

uint mixed(uint h)
{
    h ^= h >> 16u;
    h *= 0x7feb352du;
    h ^= h >> 15u;
    h *= 0x846ca68bu;
    return h ^ (h >> 16u);
}
vec4 numbers(uint n)
{
    uint a = mixed(n * 4u + 1u), b = mixed(n * 4u + 2u), c = mixed(n * 4u + 3u), d = mixed(n * 4u + 4u);
    return vec4(uvec4(a, b, c, d) >> 8u) / 16777216.0;
}

// How high the ground is there (or who stands on it).
float groundAt(vec2 xz)
{
    return max((1.0 - textureLod(uTop, xz / vec2(1024.0, 1152.0), 0.0).r) * 272.0 - 16.0, 0.0);
}
// A raindrop's fall: each has a place on the ground where it lands, another
// every time. How long until it does, s (less than 0: since).
float landing(uint drop, out vec3 land)
{
    vec4 r = numbers(drop);
    float every = uBoxSize.y / max(-uBlow.y, 1.0) + 0.45, turns = uKind.y / every + r.w, turn = floor(turns);
    vec4 q = numbers(drop + 977u * uint(mod(turn, 4096.0)));
    vec2 low = uBox.xz - 0.5 * uBoxSize.xz;
    vec2 xz = low + mod(q.xy * uBoxSize.xz - low, uBoxSize.xz);   // (it stays where it is on the map)
    land = vec3(xz.x, groundAt(xz) + 0.4, xz.y);
    return (1.0 - (turns - turn)) * every - 0.45;
}

void main()
{
    vec2 corner[6] = vec2[6](vec2(-1.0, 1.0), vec2(1.0, 1.0), vec2(-1.0, -1.0), vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(1.0, -1.0));
    int kind = int(uKind.x + 0.5);
    uint id = uint(gl_VertexID / 6);
    vec2 uv = corner[gl_VertexID % 6];
    vec4 r = numbers(id), s = numbers(id + 70001u);
    float t = uKind.y, amt = uKind.w, size = uKind.z;
    vec3 low = uBox - vec3(0.5 * uBoxSize.x, 0.0, 0.5 * uBoxSize.z), p;
    vec3 a = uRight, c = uUp;
    if (kind == 1) {             // a drop, a line in the world along its way down
        float left = landing(id, p), len = 0.5 * length(uBlow) * (0.018 + 0.014 * s.x);
        vec3 way = normalize(uBlow);
        float high = -uBlow.y * left;
        p += uBlow * -left - way * min(len, 0.5 * max(high, 0.0) + 0.4);
        amt *= (left < 0.0 ? 0.0 : 1.0) * (1.0 - smoothstep(0.8, 1.0, high / uBoxSize.y)) * (0.45 + 0.55 * s.y);
        c = way * (min(len, 0.5 * max(high, 0.0) + 0.4) / size);
        a = cross(way, normalize(p - uEye));
        a /= max(length(a), 0.05);
    } else if (kind == 2) {      // some that land on standing water: a ring that opens
        float since = -landing(id * 3u, p);
        vec4 wet = texture(uWet, vec2(p.x, p.z - p.y) / 1024.0);
        vec2 flow = (wet.xy * 255.0 - 128.0) / 127.0;
        float life = since / 0.45;
        amt *= (1.0 - wet.w) * 32.0 - 4.0 < 2.0 || length(flow) > 0.12 || life < 0.0 ? 0.0 : 1.0;
        life = clamp(life, 0.0, 1.0);
        size *= 0.6 + 5.0 * sqrt(life);
        amt *= (1.0 - life) * (1.0 - life);
        a = vec3(1.0, 0.0, 0.0);
        c = vec3(0.0, 0.0, -1.0);
    } else if (kind == 3) {      // and some splash: five specks up, out and down again
        float w = -landing((id / 5u) * 3u + 1u, p) / (0.20 + 0.12 * r.x), way = 6.28 * r.y, high = 1.8 + 3.8 * r.z;
        amt *= w > 0.0 && w < 1.0 ? 1.0 - 0.6 * w : 0.0;
        p += vec3(cos(way) * (1.0 + 2.6 * r.x) * w, 4.0 * high * w * (1.0 - w), sin(way) * (0.8 + 1.8 * r.x) * w);
        size *= 0.7 + 0.6 * s.x;
    } else {
        // (eighths: how far the air has carried them starts over, unseen)
        float pace = (6.0 + floor(5.0 * r.w)) / 8.0;
        vec3 sway = vec3(0.0), v = uBlow * pace;
        if (kind == 0)
            sway = vec3(sin(t * (0.5 + 0.6 * s.x) + 6.28 * s.y), 0.0, cos(t * (0.4 + 0.6 * s.z) + 6.28 * s.w)) * (2.0 + 4.0 * s.x);
        else if (kind == 7)      // a light flake: it wanders, sinks, and is lifted again
            sway = vec3(sin(t * (0.35 + 0.3 * s.x) + 6.28 * s.y) * 17.0 + sin(t * (1.1 + 0.5 * s.z) + 6.28 * s.x) * 5.0,
                        sin(t * (0.5 + 0.4 * s.y) + 6.28 * s.z) * 9.0, cos(t * (0.3 + 0.3 * s.z) + 6.28 * s.w) * 14.0);
        else if (kind == 4)
            sway = vec3(sin(t * (0.9 + 0.6 * s.x) + 6.28 * s.y) * 12.0, sin(t * (1.8 + 1.2 * s.x) + 12.56 * s.y) * 2.5, cos(t * (0.7 + s.z) + 6.28 * s.w) * 6.0);
        else
            sway = vec3(sin(t * (0.21 + 0.2 * s.x) + 6.28 * s.y), sin(t * (0.17 + 0.2 * s.z) + 6.28 * s.w), cos(t * (0.19 + 0.2 * s.y) + 6.28 * s.x)) * 9.0;
        p = r.xyz * uBoxSize + uGone * pace + sway;
        p = low + mod(p - low, uBoxSize);
        vec3 in_ = (p - low) / uBoxSize;
        vec3 e = smoothstep(vec3(0.0), vec3(0.08, 0.03, 0.08), in_) * smoothstep(vec3(0.0), vec3(0.08, 0.12, 0.08), 1.0 - in_);
        amt *= e.x * e.y * e.z;
        size *= 0.6 + 0.9 * s.x * s.x;
        if (kind == 0 || kind == 7) {   // it settles where it comes down, and is gone a little later
            float deep = groundAt(p.xz) + 0.35 - p.y;
            if (deep > 0.0 && uLand > 0.0) {
                float since = deep / max(-v.y, 1.0);
                p.xz -= v.xz * since;
                p.y += deep;
                amt *= 1.0 - smoothstep(0.2, 1.1, since);
            }
        }
        if (kind == 5 && uWins > 0 && id % 4u == 0u) {   // dust turns over in each beam
            int k = int(id / 4u) % uWins;
            vec2 q = mix(uWin[k].xz, uWin[k].yw, fract(r.xy + 0.011 * t * (s.xy - 0.5)));
            float far_ = fract(r.z + t * (0.006 + 0.014 * s.z));
            p = vec3(q, uWinZ[k]) + uBeam * far_ * q.y / max(-uBeam.y, 0.1);
            p += vec3(sin(0.5 * t + 6.28 * s.w), 0.6 * sin(0.7 * t + 6.28 * s.x), 0.0) * 1.5;
            size *= 0.72;
            amt = uKind.w * smoothstep(0.0, 0.15, far_) * smoothstep(1.0, 0.85, far_) * (0.5 + 0.5 * sin(t * (0.6 + s.x) + 6.28 * s.y));
        }
        if (kind == 8) {         // a bank of mist, low over the land
            p.y = low.y + 24.0 + 10.0 + 12.0 * r.y;
            size = uKind.z * (0.7 + 0.6 * s.x);
            amt = uKind.w * e.x * e.z * (0.6 + 0.4 * sin(t * (0.1 + 0.1 * s.y) + 6.28 * s.z));
            c *= 0.42;
        } else if (kind == 9)    // it glows, and flickers
            amt *= 0.65 + 0.35 * sin(t * (3.0 + 5.0 * s.z) + 6.28 * s.y);
        if (uWhere > 0) {
            vec2 there = texture(uWet, p.xz / 2048.0).ba;
            amt *= uWhere == 1 ? there.x : uWhere == 2 ? there.y : 1.0 - there.x;
        }
        if ((kind == 0 || kind == 7) && length(v) > 110.0) {   // a gust: drawn out along its way
            vec3 way = normalize(v);
            c = way * (1.0 + 0.5 * (length(v) - 110.0) * 0.014 / size);
            a = cross(way, normalize(p - uEye));
            a /= max(length(a), 0.3);
        } else if (kind == 4) {  // it tumbles
            float w = t * (1.3 + 1.6 * s.x) + 6.28 * s.z, h = 6.28 * s.y + 0.6 * t * (s.w - 0.5);
            a = vec3(cos(h), 0.0, sin(h));
            vec3 b = vec3(-sin(h), 0.0, cos(h));
            c = b * cos(w) + vec3(0.0, 1.0, 0.0) * sin(w);
        }
    }
    vUV = uv;
    vWorld = p + (a * uv.x + c * uv.y) * size;
    vWhat = vec4(uKind.x, amt, size, s.w);
    gl_Position = amt < 0.01 ? vec4(2.0, 2.0, 2.0, 1.0) : uMVP * vec4(vWorld, 1.0);
}
