// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sky over the world map, over the lit picture: clouds with a body where
// the console has its layer of them, what they and what flies throw on the
// ground (and a flyer on the clouds), and beams from a sun beside the picture.
uniform highp sampler2D uDepth;
uniform sampler2D uCover;        // where there are clouds, and how tall (4 px a texel, repeats)
uniform sampler2D uForms;        // the flyers' own outlines, 64 x 64 each, side by side
uniform sampler2D uMat;
uniform vec3 uEye, uRight, uUp, uFwd;
uniform vec4 uProj;              // P[0][0], P[1][1], near, far
uniform vec3 uLightDir;
uniform vec4 uSheet;             // how far the wind has them, 1 / the map's size
uniform vec4 uSlab;              // the clouds' foot, their top, how thick, 1 = seen from above only
uniform vec3 uClear;             // thin round this line of sight's place (x, z), how much
uniform vec3 uCloudCol;
uniform vec4 uAir;               // brightness, time (s), beams, shadows
uniform int uFlyers;
uniform vec4 uFlyer[4];          // where, and how far up (0-1)
uniform float uAspect;
in vec2 vUV;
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
    float i = floor(p.y), f = fract(p.y);
    f = f * f * (3.0 - 2.0 * f);
    return mix(noise2(p.xz + i * 37.0), noise2(p.xz + (i + 1.0) * 37.0), f);
}
vec3 cover(vec2 p) { return textureLod(uCover, (p + uSheet.xy) * uSheet.zw, 0.0).rgb; }   // how far inside one; how tall it is; how thick
float dens(vec3 p, bool fine)
{
    float h = (p.y - uSlab.x) / (uSlab.y - uSlab.x);
    if (h <= 0.0 || h >= 1.0)
        return 0.0;
    vec3 c2 = cover(p.xz);
    float c = c2.x;
    if (c < 0.03 || h >= c2.y)
        return 0.0;
    h /= c2.y;
    vec3 q = p + vec3(uSheet.x, -1.1 * uAir.y, uSheet.y);   // (the same cloud wherever it goes; it billows slowly)
    float n = noise3(q / vec3(19.0, 14.0, 19.0));
    n = fine ? 0.50 * n + 0.30 * noise3(q / 7.5 + 11.0) + 0.20 * noise3(q / 3.1 + 5.0) : 0.50 * n + 0.25;
    float d = c * 1.18 - 0.20 - 0.80 * h * h + 1.5 * (n - 0.5);   // heaped: wide at the foot
    return smoothstep(0.0, 0.42, d) * smoothstep(0.0, 0.16, h) * (0.07 + 0.93 * c2.z * c2.z);
}
// How much of the sun a flyer keeps from p.
float under(vec3 p)
{
    vec3 L = normalize(vec3(-0.24, 1.0, 0.18));   // (nearly overhead: its shadow says where it is)
    float all_ = 0.0;
    for (int k = 0; k < 4; k++) {
        if (k >= uFlyers)
            break;
        float up = uFlyer[k].y - p.y;
        if (up < 3.0)
            continue;
        vec2 d = p.xz + L.xz / L.y * up - uFlyer[k].xz;
        vec2 q = vec2(d.x, d.y * 1.15) / uFlyer[k].w + vec2(32.0, 32.0);   // (w: px of the world to one of its outline)
        float soft = (0.5 + 0.012 * up) / sqrt(uFlyer[k].w), s = 0.0;
        for (int j = 0; j < 9; j++) {
            vec2 o = q + (vec2(float(j % 3), float(j / 3)) - 1.0) * soft;
            if (min(o.x, o.y) > 1.0 && max(o.x, o.y) < 63.0)
                s += textureLod(uForms, vec2((o.x + 64.0 * float(k)) / 256.0, o.y / 64.0), 0.0).r;
        }
        all_ = max(all_, s / 9.0);
    }
    return all_;
}

void main()
{
    float z = texture(uDepth, vUV).r * 2.0 - 1.0, n = uProj.z, f = uProj.w;
    float w = 2.0 * n * f / (f + n - z * (f - n));
    vec2 ndc = vUV * 2.0 - 1.0;
    vec3 dir = uFwd + uRight * (ndc.x / uProj.x) + uUp * (ndc.y / uProj.y);
    vec3 end = uEye + dir * w, L = normalize(uLightDir);
    bool sprite = texture(uMat, vUV).g > 0.5;

    // On the ground, and what stands on it.
    float mid = mix(uSlab.x, uSlab.y, 0.3), sh = 0.0;
    if (uSlab.z > 0.0 && end.y < mid)
    {   // (on what flies below them as well)
        vec3 c = cover(end.xz + L.xz / max(L.y, 0.2) * (mid - end.y));
        sh = (0.16 + 0.34 * c.z) * smoothstep(0.20, 0.85, c.x);
    }
    if (!sprite)
        sh = 1.0 - (1.0 - sh) * (1.0 - 0.68 * under(end));
    sh *= uAir.w;

    // Down through the clouds.
    vec3 got = vec3(0.0);
    float left = 1.0;
    if (uSlab.z > 0.0 && dir.y < -0.05) {
        float w0 = max((uSlab.y - uEye.y) / dir.y, 0.0), w1 = min((uSlab.x - uEye.y) / dir.y, w);
        const int N = 34;
        float jit = fract(52.9829 * fract(dot(gl_FragCoord.xy, vec2(0.06711, 0.00584))));   // (no rings where the steps are)
        float st = (w1 - w0) / float(N), each = st * length(dir);
        if (w1 > w0)
            for (int k = 0; k < N; k++) {
                vec3 p = uEye + dir * (w0 + st * (float(k) + jit));
                float d = dens(p, true);
                if (d < 0.01)
                    continue;
                float h = (p.y - uSlab.x) / (uSlab.y - uSlab.x);
                float deep = dens(p + L * 5.0, false) * 5.0 + dens(p + L * 13.0, false) * 9.0;
                float sun = exp(-0.15 * deep) * (1.0 - 0.72 * under(p));
                vec3 c = uCloudCol * (vec3(0.44, 0.50, 0.62) * (0.55 + 0.45 * h) + vec3(0.58, 0.52, 0.43) * sun);
                float a = 1.0 - exp(-d * each * 0.13 * uSlab.z);
                got += left * a * c;
                left *= 1.0 - a;
                if (left < 0.02)
                    break;
            }
        float thin = uClear.z * (1.0 - smoothstep(26.0, 88.0, distance((uEye + dir * (uSlab.x - uEye.y) / dir.y).xz, uClear.xy)));
        thin = 1.0 - (1.0 - thin) * mix(0.62, 1.0, smoothstep(0.0, 0.26, 1.0 - vUV.y));   // (fainter right at the picture's foot)
        got *= 1.0 - thin;
        left = mix(left, 1.0, thin);
    }

    // The sun is up to the left, out of the picture; its light comes in past the clouds.
    vec3 beam = vec3(0.0);
    if (uAir.z > 0.0) {
        vec2 o = vec2(vUV.x * uAspect + 0.42, 0.30 + vUV.y);
        float way = atan(o.y, o.x), far = length(o), t = uAir.y;
        float b = 0.60 * noise2(vec2(way * 11.0 + 0.030 * t, 0.05 * t)) + 0.40 * noise2(vec2(way * 31.0 - 0.045 * t, 7.0 + 0.08 * t));
        b = smoothstep(0.42, 0.86, b) * (1.0 - smoothstep(0.35, 0.55 * uAspect + 1.15, far)) + 0.10 * exp(-far * 1.2);
        beam = vec3(1.0, 0.91, 0.70) * b * uAir.z;
    }
    oLit = vec4((got + beam) * uAir.x, 1.0 - (1.0 - sh) * left);
}
