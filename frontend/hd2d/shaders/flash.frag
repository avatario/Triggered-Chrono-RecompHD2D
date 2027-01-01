// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Lightning: a light from far off, for a moment, on top of what the lit
// picture has (multiplied in: the art's own colors, brighter). The shadow
// map is drawn from where it strikes, so what stands up throws its shade.
uniform highp sampler2D uDepth;
uniform highp sampler2DShadow uShadowMap;
uniform mat4 uLightMVP;
uniform vec3 uEye, uRight, uUp, uFwd, uLightDir;
uniform vec4 uProj;              // the projection's two scales, near, far
uniform vec3 uFlash;
in vec2 vUV;
layout(location = 0) out vec4 oLit;

vec3 placeAt(vec2 uv)
{
    float z = texture(uDepth, uv).r * 2.0 - 1.0, n = uProj.z, f = uProj.w;
    vec2 ndc = uv * 2.0 - 1.0;
    return uEye + (uFwd + uRight * (ndc.x / uProj.x) + uUp * (ndc.y / uProj.y)) * (2.0 * n * f / (f + n - z * (f - n)));
}
// The nearer neighbor on either side, so that edges keep their own slope.
vec3 along(vec3 p, vec2 d)
{
    vec3 a = placeAt(vUV + d) - p, b = p - placeAt(vUV - d);
    return dot(a, a) < dot(b, b) ? a : b;
}

void main()
{
    if (texture(uDepth, vUV).r > 0.9999) {
        oLit = vec4(uFlash * 0.35, 0.0);
        return;
    }
    vec2 px = 1.0 / vec2(textureSize(uDepth, 0));
    vec3 p = placeAt(vUV), n = normalize(cross(along(p, vec2(px.x, 0.0)), along(p, vec2(0.0, px.y))));
    n = dot(n, uEye - p) < 0.0 ? -n : n;
    vec4 s = uLightMVP * vec4(p + n * 1.2, 1.0);
    vec3 q = s.xyz * 0.5 + 0.5;
    float open = 1.0;
    if (all(greaterThan(q.xy, vec2(0.0))) && all(lessThan(q.xy, vec2(1.0)))) {
        vec2 t = 1.0 / vec2(textureSize(uShadowMap, 0));
        open = 0.0;
        for (int y = -1; y <= 1; y++)
            for (int x = -1; x <= 1; x++)
                open += texture(uShadowMap, vec3(q.xy + vec2(x, y) * t, q.z - 0.0015)) / 9.0;
    }
    float face = smoothstep(-0.05, 0.75, dot(n, uLightDir));
    oLit = vec4(uFlash * (0.10 + 0.90 * face * open), 0.0);
}
