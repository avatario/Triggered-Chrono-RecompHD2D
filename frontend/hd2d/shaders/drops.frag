// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Water in the air at the foot of a fall, blended over the lit picture
// (whose alpha, the lens' depth, stays): soft where it meets what the depth
// buffer has, lit by the sun where the sun gets to it.
uniform highp sampler2D uDepth;
uniform highp sampler2DShadow uShadowMap;
uniform mat4 uLightMVP;
uniform vec3 uEye, uFwd;
uniform vec4 uProj;              // near, far, 1 / the picture's size
uniform vec4 uAir;               // brightness, time (s), sun's part, 0
uniform vec3 uTint, uRoom;
in vec2 vUV;                     // -1 to 1
in vec3 vWorld;
flat in vec4 vWhat;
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

void main()
{
    float r = length(vUV), a, white = 1.0;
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
    float z = texture(uDepth, gl_FragCoord.xy * uProj.zw).r * 2.0 - 1.0;
    float far_ = 2.0 * uProj.x * uProj.y / (uProj.y + uProj.x - z * (uProj.y - uProj.x));
    float gap = far_ - dot(vWorld - uEye, uFwd);
    a *= vWhat.w < 0.5 ? step(-0.4, gap) : vWhat.w < 1.5 ? smoothstep(0.0, 0.7 * vWhat.y, gap) : step(-1.5, gap);
    a *= vWhat.x;
    if (a < 0.004)
        discard;
    vec4 s = uLightMVP * vec4(vWorld, 1.0);
    s.xyz = s.xyz / s.w * 0.5 + 0.5;
    float sun = any(lessThan(s.xy, vec2(0.0))) || any(greaterThan(s.xy, vec2(1.0))) ? 1.0 : texture(uShadowMap, vec3(s.xy, s.z - 0.002));
    vec3 col = vec3(0.84, 0.90, 0.94) * white * mix(1.0 - uAir.z, 1.0, sun) * uTint * (1.0 - uRoom.x);
    oLit = vec4(min(col, vec3(0.94)) * uAir.x, a);
}
