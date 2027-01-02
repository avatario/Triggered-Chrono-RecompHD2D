// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Snow, rain, leaves and dust in the air (weather.vert), lit by the place's
// light, behind what stands before them and soft where they come near it.
uniform highp sampler2D uDepth;
uniform sampler2D uMat;          // the picture's material: b = 1 / 8: the void about a room
uniform highp sampler2DShadow uShadowMap;
uniform mat4 uLightMVP;
uniform vec3 uEye, uFwd;
uniform vec4 uProj;              // near, far, 1 / the picture's size
uniform vec4 uAir;               // brightness, time (s), sun's part, 0
uniform vec3 uTint, uRoom;
uniform vec3 uColor;
uniform int uLamps;
uniform vec3 uLampPos[12], uLampCol[12], uLampEtc[12];
uniform vec3 uLampDir[12];       // the way one shines (0: all ways)
// How much of lamp k gets to where it is at to from: all, or what is in its beam.
float beamed(int k, vec3 to)
{
    if (dot(uLampDir[k], uLampDir[k]) < 0.25)
        return 1.0;
    return 2.2 * smoothstep(0.78, 0.96, dot(-to / max(length(to), 0.01), uLampDir[k]));
}
uniform vec3 uEdge;              // one world px in the picture; 1: not over the black about a place
// The black about a place (the picture's material, b = 1 / 8, or nothing at
// all) is no part of it: nothing that drifts or lives here goes there. 1 in
// the place, 0 over the black, soft along the edge; a thin black line in the
// art doesn't count. px: one world px in the picture.
float kept(vec2 uv, vec2 px)
{
    float in_ = 0.0;
    for (int k = 0; k < 12; k++) {
        float w = 2.39996 * float(k);
        vec2 at = clamp(uv + vec2(cos(w), sin(w)) * sqrt((float(k) + 0.5) / 12.0) * 7.0 * px, vec2(0.001), vec2(0.999));
        vec2 on = texture(uMat, at).gb;
        in_ += on.x < 0.5 && on.y < 0.19 ? 0.0 : 1.0 / 12.0;
    }
    return smoothstep(0.35, 0.85, in_);
}
in vec2 vUV;
in vec3 vWorld;
flat in vec4 vWhat;
layout(location = 0) out vec4 oLit;

float noise2(vec2 p)
{
    vec2 i = floor(p), f = p - i;
    vec4 h = fract(sin(vec4(dot(i, vec2(12.9898, 78.233)), dot(i + vec2(1.0, 0.0), vec2(12.9898, 78.233)),
                            dot(i + vec2(0.0, 1.0), vec2(12.9898, 78.233)), dot(i + 1.0, vec2(12.9898, 78.233)))) * 43758.5453);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y);
}

// The sun through the windows (rays.frag).
uniform int uWins;
uniform vec4 uWin[8];
uniform float uWinZ[8];
uniform vec3 uBeam;
float beamAt(vec3 p)
{
    float sum = 0.0;
    for (int k = 0; k < 8; k++) {
        if (k >= uWins)
            break;
        float s = (p.z - uWinZ[k]) / uBeam.z;
        if (s < 0.5)
            continue;
        vec2 q = p.xy - uBeam.xy * s;
        vec4 w = uWin[k];
        float soft = 0.6 + 0.03 * s;   // the sun is no point: edges blur with the way
        vec2 lo = smoothstep(vec2(-soft), vec2(soft), q - w.xz), hi = smoothstep(vec2(-soft), vec2(soft), w.yw - q);
        vec2 bar = abs(q - 0.5 * (w.xz + w.yw));   // its cross bars
        float open = smoothstep(0.3, 1.0 + soft, bar.x) * smoothstep(0.3, 1.0 + soft, bar.y);
        sum += lo.x * lo.y * hi.x * hi.y * mix(open, 1.0, clamp(s / 160.0, 0.0, 0.7)) * exp(-s / 110.0);
    }
    return min(sum, 1.0);
}

void main()
{
    int kind = int(vWhat.x + 0.5);
    float behind = texture(uDepth, gl_FragCoord.xy * uProj.zw).r * 2.0 - 1.0, r = length(vUV), a;
    float gap = 2.0 * uProj.x * uProj.y / (uProj.y + uProj.x - behind * (uProj.y - uProj.x)) - dot(vWorld - uEye, uFwd);
    if (gap < (kind == 2 || kind == 3 ? -2.5 : -0.3) || (kind == 2 && gap > 3.0))
        discard;
    float keep = uEdge.z > 0.5 ? kept(gl_FragCoord.xy * uProj.zw, uEdge.xy) : 1.0;
    if (keep < 0.01)
        discard;
    vec3 col = uColor;
    if (kind == 1) {             // a drop: thin, its head the brightest
        a = (1.0 - smoothstep(0.2, 1.0, abs(vUV.x))) * smoothstep(-1.0, 0.7, vUV.y) * (1.0 - smoothstep(0.8, 1.0, vUV.y));
    } else if (kind == 2) {
        a = (1.0 - smoothstep(0.0, 0.22, abs(r - 0.76)));
    } else if (kind == 4) {      // a leaf: pointed, with a darker rib
        float wide = 0.62 * (1.0 - vUV.y * vUV.y);
        if (abs(vUV.x) > wide)
            discard;
        a = 1.0;
        col = mix(uColor, uColor.grb * vec3(1.15, 0.85, 1.0), 0.45 * vWhat.w);
        col *= (abs(vUV.x) < 0.10 ? 0.62 : 0.88 + 0.16 * vUV.x) * (0.78 + 0.35 * fract(vWhat.w * 7.0));
    } else {
        a = 1.0 - smoothstep(kind == 0 || kind == 7 ? 0.35 : 0.0, 1.0, r);
    }
    if (kind == 8) {             // mist: it thins and thickens, and meets the land softly
        vec2 q = vUV * vec2(2.2, 1.6) + vWhat.w * vec2(31.0, 17.0);
        float n = 0.6 * noise2(q + 0.05 * uAir.y) + 0.4 * noise2(q * 2.3 - 0.07 * uAir.y);
        a = smoothstep(1.0, 0.15, r) * smoothstep(0.12, 0.70, n) * smoothstep(0.0, 12.0, gap);
    }
    if (kind == 9) {
        float glow = (exp(-r * r * 9.0) + 0.35 * exp(-r * r * 2.5)) * (1.0 - smoothstep(0.8, 1.0, r)) * vWhat.y * smoothstep(-0.3, 1.5, gap);
        oLit = vec4(min(mix(uColor, vec3(1.0), 0.4 * exp(-r * r * 16.0)) * glow, vec3(1.0)) * uAir.x * keep, 0.0);
        return;
    }
    a *= keep * vWhat.y * (kind == 2 || kind == 3 ? 1.0 : smoothstep(-0.3, 1.5, gap));
    if (a < 0.006)
        discard;
    if (behind > 0.9998)
        discard;
    vec4 s = uLightMVP * vec4(vWorld, 1.0);
    s.xyz = s.xyz / s.w * 0.5 + 0.5;
    float sun = any(lessThan(s.xy, vec2(0.0))) || any(greaterThan(s.xy, vec2(1.0))) ? 1.0 : texture(uShadowMap, vec3(s.xy, s.z - 0.002));
    vec3 lit = mix(1.0 - uAir.z, 1.0, sun) * uTint * (1.0 - uRoom.x);
    for (int k = 0; k < 12; k++) {
        if (k >= uLamps)
            break;
        vec3 to = uLampPos[k] - vWorld;
        float d = length(to) / uLampEtc[k].x;
        lit += beamed(k, to) * uLampCol[k] * 0.7 * max(1.0 - d, 0.0) * max(1.0 - d, 0.0);
    }
    if (kind == 5 && uWins > 0) {   // dust: hardly there, but for where the sun comes in
        float b = beamAt(vWorld);
        if (b > 0.02) {
            oLit = vec4(vec3(1.0, 0.88, 0.60) * min(a * 3.4 * b, 0.8) * uAir.x, 0.0);
            return;
        }
        a *= 0.8;
    }
    oLit = vec4(min(col * lit, vec3(0.94)) * uAir.x * a, a);
}
