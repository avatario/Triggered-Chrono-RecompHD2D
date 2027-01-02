// SPDX-License-Identifier: GPL-3.0-or-later
//
// Light in the air, at half the render size, added to the 3D picture:
// outdoors the sun between the clouds and past what stands up, in shafts
// that slant with it; in a room what comes in through its windows. A march
// along each line of sight, up to the surface the depth buffer has.
uniform highp sampler2D uDepth;
uniform highp sampler2DShadow uShadowMap;
uniform mat4 uLightMVP;
uniform vec3 uEye, uRight, uUp, uFwd;
uniform vec4 uProj;              // P[0][0], P[1][1], near, far
uniform vec3 uLightDir;
uniform vec4 uAir;               // outdoors, indoors, brightness, time
uniform float uLowSun;           // 1: it shines from behind the picture
uniform int uLamps;
uniform vec3 uLampPos[12], uLampCol[12], uLampEtc[12];
uniform vec3 uLampDir[12];       // the way one shines (0: all ways)
// How much of lamp k gets to where it is at to from: all, or what is in its beam.
float beamed(int k, vec3 to)
{
    if (dot(uLampDir[k], uLampDir[k]) < 0.25)
        return 1.0;
    return 1.0 * smoothstep(0.78, 0.96, dot(-to / max(length(to), 0.01), uLampDir[k]));
}
// Clouds and mist that lie in a place: how thick, how high, 1: in long
// streaks, 1: they hide what is behind them (0: they only shine).
uniform vec4 uVapor;
uniform vec3 uVaporCol;
in vec2 vUV;
layout(location = 0) out vec4 oLit;
layout(location = 1) out vec4 oMat;

// The clouds between a point and the sun (0: clear, 1: under one): soft
// blobs that drift with the wind, seen where the sun's ray through the
// point crosses their height, so a cloud's shadow climbs a wall with it.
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
float cloudAt(vec3 p, vec3 L, float time)
{
    vec2 q = p.xz - L.xz / max(L.y, 0.2) * p.y + vec2(9.0, 3.5) * time;
    float n = 0.55 * noise2(q / 170.0) + 0.3 * noise2(q / 75.0 + 17.0) + 0.15 * noise2(q / 32.0 + 5.0);
    return smoothstep(0.5, 0.66, n);
}
// Bright windows (s3d_windows): each x0, x1, h0, h1 on a wall at z. The sun
// comes in through them along uBeam: how much of it passes through p.
uniform int uWins;
uniform vec4 uWin[8];
uniform float uWinZ[8];
uniform vec3 uBeam, uBeamCol;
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

// A light of the place's own, from high above (hd2d_sunlight.h): each where it
// meets the floor and how wide; how strong, its beat, 1: through a grate, 1: a lamp's.
uniform int uShafts;
uniform vec4 uShaft[4], uShaftAmt[4];
uniform vec3 uShaftDir, uShaftCol;
float shaftAt(vec3 p, float time)
{
    float sum = 0.0;
    for (int k = 0; k < 4; k++) {
        if (k >= uShafts)
            break;
        if (uShaftAmt[k].w > 1.5)     // (a thin sheet: sheetOn)
            continue;
        float h = max(p.y - uShaft[k].y, 0.0), r = uShaft[k].w * (uShaftAmt[k].w > 0.5 ? max(1.0 - h / 150.0, 0.1) : 1.0 - 0.0016 * h);
        vec2 q = p.xz - uShaft[k].xz - uShaftDir.xz / uShaftDir.y * h;
        if (dot(q, q) > 9.0 * r * r)
            continue;
        if (uShaftAmt[k].w < 0.0) {   // through a crack: long or round, torn, and it stands still
            float c_ = uShaftAmt[k].y, w_;
            q = mat2(cos(c_), -sin(c_), sin(c_), cos(c_)) * q / vec2(1.0, -uShaftAmt[k].w);
            w_ = atan(q.y, q.x);
            float e = length(q) / r * (1.0 + uShaftAmt[k].z * (0.38 * sin(2.0 * w_ + 3.0 * c_) + 0.16 * sin(3.0 * w_ - 5.0 * c_) + 0.07 * sin(5.0 * w_ + c_)));
            sum += smoothstep(1.3, 0.2, e) * uShaftAmt[k].x;
            continue;
        }
        float b = uShaftAmt[k].y, way = atan(q.y, q.x), d = length(q) / r, in_;
        if (uShaftAmt[k].z > 0.5 && uShaftAmt[k].z < 0.9) {   // a manhole: round, its cover's rows of slots
            vec2 s = abs(fract(q / vec2(0.66, 0.40) / r + vec2(0.0, 0.5)) - 0.5);
            in_ = smoothstep(1.08, 0.86, d) * (0.16 + 0.84 * smoothstep(0.46, 0.34, s.x) * smoothstep(0.44, 0.26, s.y));
        } else if (uShaftAmt[k].z > 0.5) {   // bars, one beside the other
            vec2 s = abs(q) / vec2(2.4 * r, 1.1 * r);
            in_ = smoothstep(1.0, 0.8, s.x) * smoothstep(1.0, 0.7, s.y) * smoothstep(0.12, 0.34, abs(fract(q.x / (0.95 * r)) - 0.5) * 1.6);
        } else {
            d *= uShaftAmt[k].w > 0.5 ? 1.0 : 1.0 + 0.16 * sin(3.0 * way + b) + 0.09 * sin(5.0 * way - 2.0 * b + 0.3 * time);
            in_ = smoothstep(1.05, 0.55, d);
        }
        sum += in_ * uShaftAmt[k].x;
    }
    return min(sum, 1.0);
}

// A fan of light from over a hall, thin as paper: where the line of sight goes
// through it, and what hangs up there.
float sheetOn(vec3 dir, float far)
{
    vec3 S = uShaft[0].xyz + vec3(0.0, uShaft[0].w, 0.0);
    float lean = uShaftAmt[0].z;
    vec3 way = vec3(cos(uShaftAmt[0].y), 0.0, sin(uShaftAmt[0].y)), side = vec3(-way.z, 0.0, way.x), n = normalize(way + vec3(0.0, lean, 0.0));
    float turn = dot(dir, n), t = dot(S - uEye, n) / (abs(turn) < 1e-4 ? 1e-4 : turn), sum = 0.0;
    vec3 p = uEye + dir * t;
    float down = S.y - p.y, at = dot(p - S, side) / max(down, 0.01) / (uShaftAmt[0].w - 2.0);
    if (t > 0.0 && t < far && down > 0.0 && p.y > uShaft[0].y && abs(at) < 1.0) {
        float fine = 0.72 + 0.28 * sin(at * 70.0) * sin(at * 23.0 + 1.0);      // (its threads)
        float dust = 0.55 + 0.9 * noise2(vec2(dot(p, side), p.y) / 7.0 + vec2(1.3, -0.8) * uShaftAmt[0].z * 4.0);
        sum = 0.17 * fine * dust * min(1.0 / max(abs(turn) / length(dir), 0.25), 3.0) * (0.5 + 0.5 * exp(-down / 26.0)) + 0.35 * smoothstep(0.985, 1.0, abs(at));
    }
    float q = dot(S - uEye, dir) / dot(dir, dir), d = length(uEye + dir * q - S);
    if (q < far)
        sum += 1.3 * exp(-d * d * 0.5) + 0.22 * exp(-d * 0.35);
    return sum * uShaftAmt[0].x;
}

void main()
{
    oMat = vec4(0.0);
    float z = texture(uDepth, vUV).r * 2.0 - 1.0, n = uProj.z, f = uProj.w;
    float w = 2.0 * n * f / (f + n - z * (f - n));
    vec2 ndc = vUV * 2.0 - 1.0;
    vec3 dir = uFwd + uRight * (ndc.x / uProj.x) + uUp * (ndc.y / uProj.y);
    vec3 end = uEye + dir * w;
    vec3 sum = vec3(0.0);
    vec3 L = normalize(uLightDir);
    float top = uAir.x > 0.0 ? 130.0 : 80.0;
    float w0 = clamp((top - uEye.y) / min(dir.y, -0.05), 0.0, w);
    const int N = 28;
    vec3 a = uEye + dir * w0, st = (end - a) / float(N);
    if (uAir.x > 0.0) {
        float air = 0.0;
        for (int k = 0; k < N; k++) {
            vec3 p = a + st * (float(k) + 0.5);
            vec2 q = p.xz - L.xz / max(L.y, 0.2) * p.y + vec2(9.0, 3.5) * uAir.w;
            float shaft = smoothstep(0.52, 0.8, 0.6 * noise2(q / 26.0) + 0.4 * noise2(q / 60.0 + 9.0));
            vec4 s = uLightMVP * vec4(p, 1.0);
            vec3 c = s.xyz * 0.5 + 0.5;
            float open = any(lessThan(c.xy, vec2(0.0))) || any(greaterThan(c.xy, vec2(1.0)))
                             ? 1.0 : texture(uShadowMap, vec3(c.xy, c.z - 0.002));
            if (uLowSun > 0.5) {   // what comes through the railing, in the dust over the planks
                air += open * 1.5 * smoothstep(0.0, 3.0, p.y) * (1.0 - smoothstep(20.0, 27.0, p.y)) * (0.6 + 0.6 * noise2(vec2(p.x / 14.0 + 0.2 * uAir.w, p.y / 9.0)));
                continue;
            }
            air += shaft * open * (1.0 - cloudAt(p, L, uAir.w)) * (0.35 + 0.65 * p.y / top);
        }
        // (less air over high ground)
        sum += vec3(1.0, 0.9, 0.68) * air / float(N) * uAir.x * clamp((top - end.y) / top, 0.15, 1.0);
    }
    if (uAir.y > 0.0 && uWins > 0) {
        float air = 0.0;
        for (int k = 0; k < N; k++)
            air += beamAt(a + st * (float(k) + 0.5));
        sum += uBeamCol * air / float(N) * uAir.y;
    }
    if (uShafts > 0 && uShaftAmt[0].w > 1.5)
        sum += uShaftCol * sheetOn(dir, w);
    else if (uShafts > 0) {   // with the dust that floats in them
        float air = 0.0, wt = clamp((110.0 - uEye.y) / min(dir.y, -0.05), 0.0, w);
        vec3 b0 = uEye + dir * wt, bs = (end - b0) / float(N);
        for (int k = 0; k < N; k++) {
            vec3 p = b0 + bs * (float(k) + 0.5);
            float s = shaftAt(p, uAir.w);
            if (s > 0.004)
                air += s * (0.55 + 0.9 * noise2(p.xz / 9.0 + vec2(p.y / 11.0 - 0.25 * uAir.w, 0.1 * uAir.w)));
        }
        sum += uShaftCol * air / float(N) * 0.8;
    }
    // Round every lamp a glow: the light its air sends this way, summed
    // along the line of sight (1 / distance squared has a closed form).
    float len = w * length(dir);
    vec3 e = normalize(dir);
    for (int k = 0; k < 12; k++) {
        if (k >= uLamps)
            break;
        vec3 to = uLampPos[k] - uEye;
        float b = dot(to, e), off = sqrt(max(dot(to, to) - b * b, 0.0)), D = sqrt(off * off + 49.0);
        if (dot(uLampDir[k], uLampDir[k]) > 0.25) {   // a beam: what of the sight line is in it
            float reach = uLampEtc[k].x, in_ = 0.0;
            if (off > reach)
                continue;
            for (int i = 0; i < 12; i++) {
                float at = b + reach * ((float(i) + 0.5) / 6.0 - 1.0);
                vec3 q = to - e * at;
                float d = max(1.0 - length(q) / reach, 0.0);
                in_ += at > 0.0 && at < len ? beamed(k, q) * d * d : 0.0;
            }
            sum += uLampCol[k] * in_ * 0.022;
            continue;
        }
        float I = (atan((len - b) / D) + atan(b / D)) / D;
        sum += uLampCol[k] * I * 0.3 * (1.0 - smoothstep(0.25, 0.8, off / uLampEtc[k].x));
    }
    if (z > 0.9999)   // past the map: nothing to see light by
        sum = vec3(0.0);
    float through = 1.0;
    if (uVapor.x > 0.0) {
        float hi = uVapor.y, v0 = clamp((hi - uEye.y) / min(dir.y, -0.05), 0.0, w), v1 = w;
        if (z > 0.9999)
            v1 = min(v1, -uEye.y / min(dir.y, -0.05));
        const int M = 32;
        float each = max(v1 - v0, 0.0) * length(dir) / float(M);
        vec3 got = vec3(0.0);
        for (int k = 0; k < M; k++) {
            vec3 p = uEye + dir * (v0 + (v1 - v0) * (float(k) + 0.5) / float(M));
            float h = clamp(p.y / hi, 0.0, 1.0);
            // billows: every size drifts at its own pace, the small ones rise
            vec2 q = p.xz * (uVapor.z > 0.5 ? vec2(0.32, 1.0) : vec2(1.0));
            float t = uAir.w;
            float n = 0.52 * noise2(q / 74.0 + vec2(0.055, 0.018) * t + 0.35 * h) +
                      0.30 * noise2(q / 31.0 + vec2(0.11, -0.03) * t + vec2(7.0, 3.0) + 0.9 * h) +
                      0.18 * noise2(q / 12.0 + vec2(0.17, 0.09) * t + vec2(1.7, 9.0) - 1.6 * h);
            float d = smoothstep(0.40 + 0.22 * h, 0.72 + 0.12 * h, n) * (1.0 - smoothstep(0.55, 1.0, h));
            d += 0.06 * (1.0 - h);   // a little everywhere low down
            float a = 1.0 - exp(-d * uVapor.x * each);
            got += through * a * uVaporCol * (0.72 + 0.5 * h);
            through *= 1.0 - a;
        }
        sum = sum * through + got;
        through = mix(1.0, through, uVapor.w);
    }
    oLit = vec4(sum * uAir.z, 1.0 - through);
}
