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
        vec3 m = (texture(uMath, clamp(sp, vec2(0.004), vec2(0.996))).rgb * 2.0 - 1.004) * uMathAmt;
        c = max(c + m * step(vec3(0.012), abs(m)), vec3(0.0));
    }
    oLit = vec4(c * uBright, 1.0);
    oMat = vec4(0.0, 0.0, 1.0, 0.0);
}
