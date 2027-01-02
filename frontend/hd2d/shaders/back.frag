// SPDX-FileCopyrightText: 2026 jerbanpls
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Behind a room that hangs in front of something: the map's back layer where
// it is a small picture of its own that repeats and scrolls by itself (stars,
// a far sky, the clouds under an aircraft). Flat on the screen where the
// console has it, and on past the console's sides.
uniform usampler2D uVram;    // 256 x 128 words
uniform sampler2D uCgram;
uniform usampler2D uMap;     // its tilemap words
uniform ivec4 uSize;         // tiles across, down; characters' address; picture height, px
uniform vec4 uAt;            // scroll, px; the console's picture: left edge, width, px
uniform float uBright;
uniform int uStill;          // a picture, no pattern: mirrored past its sides, not repeated
uniform sampler2D uMath;     // a fight's flashes and spells: what the console adds (scene3d.frag)
uniform float uMathAmt;
uniform vec4 uBeam;          // one from above, upright where it comes down: its picture's left edge, width, px; its top, height (0: none)
uniform float uRim;          // how much its rim shines
uniform vec4 uDisc;          // a black sun: where, its radius (0: none), px; the time, s
in vec2 vUV;
layout(location = 0) out vec4 oLit;
layout(location = 1) out vec4 oMat;

vec3 color(ivec2 p)
{
    p = ((p % (uSize.xy * 8)) + uSize.xy * 8) % (uSize.xy * 8);
    uint e = texelFetch(uMap, p >> 3, 0).r;
    ivec2 q = p & 7;
    if ((e & 0x4000u) != 0u)
        q.x = 7 - q.x;
    if ((e & 0x8000u) != 0u)
        q.y = 7 - q.y;
    int a = (uSize.z + int(e & 0x3FFu) * 16 + q.y) & 0x7FFF, b = (a + 8) & 0x7FFF;
    uint u = texelFetch(uVram, ivec2(a & 255, a >> 8), 0).r, v = texelFetch(uVram, ivec2(b & 255, b >> 8), 0).r;
    uint s = uint(7 - q.x);
    uint c = (u >> s & 1u) | (u >> (s + 8u) & 1u) << 1 | (v >> s & 1u) << 2 | (v >> (s + 8u) & 1u) << 3;
    return texelFetch(uCgram, ivec2(c == 0u ? 0 : int((e >> 10u & 7u) * 16u + c), 0), 0).rgb;
}

uniform vec3 uSeam;   // past a dark side of the place: its x at the top and the foot, 1 / how far until it is light

void main()
{
    vec2 p = vec2((gl_FragCoord.x - uAt.z) * 256.0 / uAt.w, vUV.y * 224.0);
    if (uStill == 1)
        p.x = p.x < 0.0 ? -p.x : p.x > 256.0 ? 512.0 - p.x : p.x;
    p += uAt.xy;
    // (sharp pixels, their borders one screen pixel wide)
    vec2 w = max(fwidth(p), vec2(1e-4)), f = floor(p - 0.5);
    vec2 t = clamp((p - 0.5 - f - 0.5) / w + 0.5, 0.0, 1.0);
    ivec2 i = ivec2(f);
    vec3 c = mix(mix(color(i), color(i + ivec2(1, 0)), t.x), mix(color(i + ivec2(0, 1)), color(i + ivec2(1, 1)), t.x), t.y);
    if (uMathAmt > 0.0) {
        vec2 sp = vec2((gl_FragCoord.x - uAt.z) / uAt.w, vUV.y);
        if (uBeam.w > 0.0)
            sp = vec2((gl_FragCoord.x - uBeam.x) / uBeam.y, (vUV.y - uBeam.z) / uBeam.w);
        vec3 m = (texture(uMath, clamp(sp, vec2(0.004), vec2(0.996))).rgb * 2.0 - 1.004) * uMathAmt;
        if (uBeam.w > 0.0)
            m *= smoothstep(0.0, 0.2, sp.y);   // (it thins out on high)
        c = max(c + m * step(vec3(0.012), abs(m)), vec3(0.0));
    }
    if (uDisc.z > 0.0) {
        float px = (gl_FragCoord.x - uAt.z) * 256.0 / uAt.w;
        c = mix(c, vec3(0.008, 0.015, 0.045), smoothstep(-6.0, 44.0, max(-px, px - 256.0)));   // (one crown only)
        vec2 d = vec2(px, vUV.y * 224.0) - uDisc.xy;
        float r = length(d), a = atan(d.x, d.y), t = uDisc.w;
        // its crown: streams of light that wander, and a thin bright rim
        float ray = 0.5 + 0.5 * sin(a * 9.0 + t * 0.13 + 1.7 * sin(a * 4.0 - t * 0.09));
        ray *= 0.6 + 0.4 * sin(a * 23.0 - t * 0.21 + 2.0 * sin(a * 7.0 + t * 0.11));
        c *= 1.0 + 0.55 * (ray - 0.35) * smoothstep(0.02, 0.2, c.g) * exp(-max(r - uDisc.z, 0.0) / 90.0);
        c += vec3(1.0, 0.97, 0.88) * 0.5 * uRim * exp(-max(r - uDisc.z, 0.0) / 3.5);
        c *= smoothstep(uDisc.z - 0.6, uDisc.z + 0.6, r);
    }
    if (uSeam.z != 0.0 && (gl_FragCoord.x - mix(uSeam.x, uSeam.y, vUV.y)) * uSeam.z > -0.05)   // (beyond it only a dim sky: no bright piece by itself)
        c = vec3(0.10, 0.15, 0.24) * (1.0 - exp(-1.6 * c));
    if (uSeam.z != 0.0)
        c *= smoothstep(0.0, 1.0, (gl_FragCoord.x - mix(uSeam.x, uSeam.y, vUV.y)) * uSeam.z) + step((gl_FragCoord.x - mix(uSeam.x, uSeam.y, vUV.y)) * uSeam.z, -0.05);
    oLit = vec4(c * uBright, 1.0);
    oMat = vec4(0.0, 0.0, 1.0, 0.0);
}
