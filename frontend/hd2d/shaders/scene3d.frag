// SPDX-FileCopyrightText: 2026 jerbanpls
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 3D diorama's surfaces. Each quad names an 8x8 tile in VRAM (address,
// palette, depth: scene3d.h's packing), decoded here from the console's
// own VRAM and CGRAM, so animated tiles and palette changes show as they
// happen. Color 0 is transparent (cut-outs, sprites) except on the back
// layer's floor, where it is the backdrop color, as on the console.
//
// Lighting keeps the original's colors where the sun falls on the floor:
// everything is lit relative to that (a south wall a little darker, the
// shaded side of a box more), with the key light's shadow map, the 2D
// path's point-light map looked up where the console drew the pixel, and
// haze with distance. Outputs the lit color with the depth of field's
// depth in alpha (0.5 at the focus), and the material (as light.frag's,
// with the surface's normal in alpha for the ambient occlusion).
//
// With WORLD_MAP defined (a program of its own, so the field's stays as
// it was), the world map's (scene3d_world.c): ground whose normal comes
// from its height map (S3D_N_TERRAIN), water with a shimmer
// (S3D_N_WATER), entrance marks (S3D_N_WATER on a sprite), sprites flat
// over the picture (S3D_OBJ | S3D_OVERHEAD: captions), and the overlay
// layer (clouds), drawn as a plane (uPassKind 1) and as the soft shadows
// it casts.
//
// With MODEL defined: an asset pack's model (hd2d.h hd2d_models), lit
// like the rest, with its own normals, its texture and colors.
//
// With SHADOW_PASS defined: only the cut-out test, for the shadow map.
#ifdef GL_ES
precision highp sampler2DShadow;
#endif
uniform usampler2D uVram;        // 256 x 128 words, then the parts of objects drawn whole
uniform sampler2D uCgram;        // 256 x 1, RGB, then those objects' colors, 16 each
in vec2 vUV;
in vec3 vWorld;
in vec4 vShadow;
flat in uint vTile;

uint vramAt(uint a) { return texelFetch(uVram, ivec2(int(a & 255u), int(a >> 8u)), 0).r; }

// The tile's color index (0-15) at pixel p of it.
int colorIndex(uint tile, ivec2 p)
{
    if ((tile & (1u << 27)) != 0u) {   // S3D_PART: a tile of an object drawn whole
        uint at = 0x8000u + (tile & 0x3FFFFu) * 16u + uint(p.y);
        uint a0 = vramAt(at), a1 = vramAt(at + 8u);
        int s = 7 - p.x;
        return int((a0 >> uint(s)) & 1u) | int((a0 >> uint(s + 8)) & 1u) << 1 |
               int((a1 >> uint(s)) & 1u) << 2 | int((a1 >> uint(s + 8)) & 1u) << 3;
    }
    uint addr = tile & 0x7FFFu;
    uint w0 = vramAt((addr + uint(p.y)) & 0x7FFFu);
    int sh = 7 - p.x;
    int c = int((w0 >> uint(sh)) & 1u) | int((w0 >> uint(sh + 8)) & 1u) << 1;
    if ((tile & (1u << 18)) == 0u) {   // 4 bpp: planes 2 and 3 eight words on
        uint w1 = vramAt((addr + 8u + uint(p.y)) & 0x7FFFu);
        c |= int((w1 >> uint(sh)) & 1u) << 2 | int((w1 >> uint(sh + 8)) & 1u) << 3;
    }
    return c;
}

// THE TILE LOOKUP: what a quad's tile looks like at uv (0-8 px, flips
// applied): rgb, and a = 0 where it is transparent. Everything 3D samples
// its texture through here, keyed by the tile (VRAM address, palette,
// depth, BG or sprite: scene3d.h's packing). An asset pack replaces this
// function (or branches in it on its own flag) to return its own texture
// for a (tile, palette); the console's pixels are the default.
uniform usampler2D uPackRects;   // per entry: (page, x, y, w), (h, src w, src h, 0)
uniform highp sampler2DArray uPackAtlas;
#ifndef SHADOW_PASS
// Asset packs (docs/ASSET-PACKS.md): BG tiles with a replacement. The
// lookup is by (VRAM address / 8, palette, + 8 for sprites), filled each
// frame for the tiles the meshes show; 0: none, else the atlas entry + 1.
uniform int uPack;
uniform usampler2D uPackLut;
#endif

vec4 tileTexel(uint tile, vec2 uv)
{
#ifndef SHADOW_PASS
    // Derivatives here, where the control flow is still uniform.
    vec2 duvx = dFdx(uv), duvy = dFdy(uv);
#endif
    if ((tile & (1u << 26)) != 0u) {   // S3D_PACKED: a whole picture (a pose), uv 0-8 across it
        int i = int(tile & 0x3FFFFu);
        ivec2 rc = ivec2((i % 1024) * 2, i / 1024);
        uvec4 r0 = texelFetch(uPackRects, rc, 0);
        uvec4 r1 = texelFetch(uPackRects, rc + ivec2(1, 0), 0);
        vec2 rect = vec2(float(r0.w), float(r1.x));
        float asize = float(textureSize(uPackAtlas, 0).x);
        vec2 t = clamp(uv / 8.0 * rect, vec2(0.5), rect - 0.5);
        vec3 at = vec3((vec2(float(r0.y), float(r0.z)) + t) / asize, float(r0.x));
#ifdef SHADOW_PASS
        return textureLod(uPackAtlas, at, 0.0);
#else
        vec2 s = rect / 8.0 / asize;
        return textureGrad(uPackAtlas, at, duvx * s, duvy * s);
#endif
    }
#ifndef SHADOW_PASS
    if (uPack != 0 && (tile & (1u << 27)) == 0u) {
        int row = int((tile >> 15u) & 7u) + ((tile & (1u << 19)) != 0u ? 8 : 0);
        uint e = texelFetch(uPackLut, ivec2(int((tile & 0x7FFFu) >> 3u), row), 0).r;
        if (e != 0u) {
            if ((tile & (1u << 30)) != 0u)   // (its own effects stay part of it)
                return vec4(0.0);
            int i = int(e) - 1;
            ivec2 rc = ivec2((i % 1024) * 2, i / 1024);
            uvec4 r0 = texelFetch(uPackRects, rc, 0);
            uvec4 r1 = texelFetch(uPackRects, rc + ivec2(1, 0), 0);
            vec2 rect = vec2(float(r0.w), float(r1.x));
            float asize = float(textureSize(uPackAtlas, 0).x);
            vec2 t = clamp(uv / 8.0 * rect, vec2(0.5), rect - 0.5);
            vec2 s = rect / 8.0 / asize;
            vec4 rep = textureGrad(uPackAtlas, vec3((vec2(float(r0.y), float(r0.z)) + t) / asize,
                                                    float(r0.x)), duvx * s, duvy * s);
            if (rep.a < 0.5 && (tile & (1u << 23)) != 0u)   // the back floor: the backdrop
                return vec4(texelFetch(uCgram, ivec2(0, 0), 0).rgb, 1.0);
            return rep;
        }
    }
#endif
    ivec2 p = clamp(ivec2(floor(uv)), ivec2(0), ivec2(7));
    int c = colorIndex(tile, p);
    bool opaque = (tile & (1u << 23)) != 0u;   // the back floor: color 0 is the backdrop
    if (c == 0 && !opaque)
        return vec4(0.0);
    if ((tile & (3u << 29)) != 0u && (c > 12) == ((tile & (1u << 29)) != 0u))
        return vec4(0.0);   // S3D_BODY, S3D_EFFECT: the other of the two shows it
#ifdef SHADOW_PASS
    return vec4(1.0);
#else
    if ((tile & (1u << 27)) != 0u) {
        int k = int(tile & 0x3FFFFu) / 48;
        return vec4(texelFetch(uCgram, ivec2((k & 15) * 16 + c, 1 + k / 16), 0).rgb, 1.0);
    }
    bool obj = (tile & (1u << 19)) != 0u;
    int pal = int((tile >> 15u) & 7u);
    int idx = c == 0 ? 0 : (obj ? 128 : 0) + pal * ((tile & (1u << 18)) != 0u ? 4 : 16) + c;
    return vec4(texelFetch(uCgram, ivec2(idx, 0), 0).rgb, 1.0);
#endif
}

#ifdef MODEL
uniform sampler2D uModelTex;
uniform vec4 uModelColor;        // the part's color
uniform ivec2 uModelMode;        // texture on, cut-out
in vec3 vNrm;
in vec4 vCol;

vec4 modelTexel()
{
    vec4 c = uModelColor * vCol;
    if (uModelMode.x != 0)
        c *= texture(uModelTex, vUV);
    return vec4(c.rgb, uModelMode.y != 0 ? c.a : 1.0);
}
#endif

#ifdef SHADOW_PASS
void main()
{
#ifdef MODEL
    if (modelTexel().a < 0.5)
        discard;
    return;
#endif
#ifdef WORLD_MAP
    uint ni = (vTile >> 20u) & 7u;
    bool flat_ = (vTile & (1u << 19)) != 0u && (vTile & (1u << 25)) != 0u;
    if (ni == 7u || flat_)
        discard;
#elif !defined(MODEL)
    if (((vTile >> 20u) & 7u) == 7u && (vTile & (1u << 19)) != 0u)   // an effect
        discard;
#endif
    if (tileTexel(vTile, vUV).a < 0.5)
        discard;
}
#else
#ifdef WORLD_MAP
// The world map's: normals per tile corner (rgb), wrapping.
uniform sampler2D uWorldNrm;
// The overlay layer (BG tilemap words, its tiles at uOverlayChr, 2 bpp):
// scroll (px), size (px); uCloud: height, opacity, shadow amount (0: none).
uniform usampler2D uOverlayMap;
uniform int uOverlayChr;
uniform vec4 uOverlay;
uniform vec4 uCloud;
uniform vec2 uCloudClear;        // where it thins out (over the player)
uniform float uTime;             // seconds
uniform int uPassKind;           // 0: surfaces, 1: the overlay plane, 2: a room's, all of it,
                                 // 3: the same, only its tiles in front

vec4 overlayTexel(vec2 p)
{
    vec2 q = mod(p + uOverlay.xy, uOverlay.zw);
    ivec2 t = ivec2(floor(q / 8.0));
    uint e = texelFetch(uOverlayMap, t, 0).r;
    uint tile = ((uint(uOverlayChr) + (e & 0x3FFu) * 8u) & 0x7FFFu) | ((e >> 10u) & 7u) << 15u |
                (1u << 18u);
    if (uPassKind == 3 && (e & 0x2000u) == 0u)
        return vec4(0.0);
    vec2 uv = q - vec2(t) * 8.0;
    if ((e & 0x4000u) != 0u)
        uv.x = 8.0 - uv.x;
    if ((e & 0x8000u) != 0u)
        uv.y = 8.0 - uv.y;
    return tileTexel(tile, uv);
}
#endif

uniform sampler2DShadow uShadowMap;
uniform sampler2D uLightMap;     // point lights, in the console's screen space
uniform vec3 uLightDir;          // towards the key light
uniform vec3 uKey;
uniform vec3 uAmbient;
uniform vec3 uEye;
uniform vec3 uCam;               // the game's camera: map px at the screen's top-left; the floor it is on
uniform vec4 uFog;               // rgb, amount
uniform vec4 uDepth;             // focus distance, depth range, brightness, shadow amount
uniform sampler2D uMath;         // what the console's color math adds to a fight's picture (0.5: nothing)
uniform float uMathAmt, uFight;
uniform sampler2D uRooms;        // how much of each tile's room shows (s3d_rooms)
uniform vec4 uAround;            // the void's color, whether there are rooms
#if !defined(MODEL)
in vec2 vRound;                  // a sprite's: across it, up it
flat in int vCell;               // its tile in uEdges, 1.. (0: none)
uniform usampler2D uEdges;       // figures' outer edges (s3d_edges)
#endif
uniform vec4 uMisc;              // point lights, haze start, haze end, shadow texel
layout(location = 0) out vec4 oLit;
layout(location = 1) out vec4 oMat;

const vec3 NORMALS[6] = vec3[6](vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0), vec3(1.0, 0.0, 0.0),
                                vec3(-1.0, 0.0, 0.0), vec3(0.0, 0.0, -1.0),
                                vec3(0.0, 0.5, 0.866));

uniform vec4 uSky;               // clouds' shadow, time (s), caustics, lava's glow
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

// Water, on half console pixels: a swell that tilts it, the net of light
// the ripples cast on what is under it, the sun's glint and the sky on it.
float caustic(vec2 q, float time)
{
    vec2 p = mod(q * 6.2831853 / 72.0, 6.2831853) - 250.0, i = p;
    float c = 1.0;
    for (int k = 0; k < 4; k++) {
        float t = time * (1.0 - 3.5 / float(k + 1));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x * 0.005 / sin(i.x + t), p.y * 0.005 / cos(i.y + t)));
    }
    c = 1.17 - pow(c / 4.0, 1.4);
    return clamp(pow(abs(c), 8.0), 0.0, 1.0);
}
vec3 waterLit(vec3 col, vec3 lit, float shade, vec3 L)
{
    float t = uSky.y;
    vec2 p = floor(vWorld.xz * 2.0) * 0.5;
    vec2 a = vec2(0.11, 0.05), b = vec2(-0.04, 0.13), c = vec2(0.21, -0.17), d = vec2(-0.33, -0.12);
    vec2 g = a * cos(dot(p, a) + t * 1.1) + b * cos(dot(p, b) - t * 0.9) +
             0.5 * c * cos(dot(p, c) + t * 1.7) + 0.35 * d * cos(dot(p, d) + t * 2.3);
    vec3 n = normalize(vec3(-g.x * 1.4, 1.0, -g.y * 1.4));
    vec3 V = normalize(uEye - vWorld);
    float net = caustic(p + g * 14.0, t * 0.45);
    lit *= 1.0 + 0.5 * (g.x + g.y);
    lit += (col * 0.9 + vec3(0.02, 0.05, 0.06)) * net * shade * uSky.z;
    vec3 R = reflect(-V, n);
    lit += vec3(1.0, 0.95, 0.8) * pow(max(dot(R, L), 0.0), 60.0) * 0.45 * shade * uSky.z;
    float fres = 0.03 + 0.5 * pow(1.0 - max(dot(n, V), 0.0), 4.0);
    return mix(lit, vec3(0.5, 0.66, 0.85) * (0.6 + 0.4 * shade), fres * uSky.z);
}

// The lamps, torches and fires near: where, their color, how far they
// reach. What stands between one and p is found going along the way over
// the map as seen from above (uTop: how high it is); the people and things
// that are sprites (uStand: their feet) count as posts.
uniform int uLamps, uStands;
uniform vec3 uLampPos[12], uLampCol[12], uLampEtc[12], uStand[16];
uniform highp sampler2D uTop;
uniform vec3 uRoom;              // how much darker the rest is, the dark art's power, amount
uniform vec3 uVoid;              // what is no place at all, in the art
uniform vec3 uTint;              // the place's
uniform float uWarm;             // cold stone takes a fire's color, this much
vec3 lampsAt(vec3 p, vec3 n, bool obj)
{
    vec3 sum = vec3(0.0);
    for (int k = 0; k < 12; k++) {
        if (k >= uLamps)
            break;
        vec3 to = uLampPos[k] - p;
        float d = max(length(to), 1.0), r = uLampEtc[k].x;
        if (d >= r)
            continue;
        float face = obj ? clamp(0.62 * dot(n, to / d) + 0.42, 0.0, 1.0) : clamp(0.75 * dot(n, to / d) + 0.25, 0.0, 1.0);
        float near = d / r, fall = (1.0 - near * near) * (1.0 - near * near) / (1.0 + 2.5 * near);
        if (face * fall < 0.004)
            continue;
        float open = 1.0;
        for (int j = 1; j <= 18; j++) {
            float t = float(j) / 19.0, way = t * d;
            if (way < 2.5 || d - way < 8.0)
                continue;
            vec3 q = p + n * 1.5 + to * t;
            float h = (1.0 - texture(uTop, q.xz / 1024.0).r) * 272.0 - 16.0;
            open = min(open, 1.0 - smoothstep(0.5, 4.5, h - q.y));
        }
        if (!obj)
            for (int j = 0; j < 16; j++) {
                if (j >= uStands)
                    break;
                vec2 c = uStand[j].xz - p.xz, w = to.xz;
                float t = clamp(dot(c, w) / max(dot(w, w), 1.0), 0.0, 1.0), y = p.y + to.y * t - uStand[j].y;
                if (y > 30.0 || t > 0.93)
                    continue;
                float wide = 5.5 * (1.0 - 0.3 * smoothstep(16.0, 28.0, y)), soft = 1.0 + 3.0 * t;
                open = min(open, 1.0 - 0.8 * (1.0 - smoothstep(wide - soft, wide + soft, length(c - w * t))) *
                                           (1.0 - smoothstep(22.0, 30.0, y)));
            }
        sum += uLampCol[k] * face * fall * open;
    }
    float most = max(sum.r, max(sum.g, sum.b));   // close by, no brighter than the art can take
    return sum / (1.0 + 0.55 * most);
}

float shadowAt(vec3 n, vec3 L)
{
    vec3 s = vShadow.xyz / vShadow.w * 0.5 + 0.5;
    if (any(lessThan(s.xy, vec2(0.0))) || any(greaterThan(s.xy, vec2(1.0))))
        return 1.0;
    float bias = 0.0015 + 0.003 * (1.0 - max(dot(n, L), 0.0));
    float t = uMisc.w, v = 0.0;
    for (int k = 0; k < 16; k++) {   // a soft edge a map pixel or two wide
        vec2 o = vec2(float(k & 3) - 1.5, float(k >> 2) - 1.5) * 2.2 * t;
        v += texture(uShadowMap, vec3(s.xy + o, s.z - bias));
    }
    return v * 0.0625;
}

#if !defined(WORLD_MAP) && !defined(MODEL)
// Effects with depth (scene3d_fx.c), all in the console's few flat colors
// and on pixels its size. a = 0: nothing there.
vec3 gateColor(float v)
{
    return v < 0.22 ? vec3(0.03, 0.03, 0.24) : v < 0.42 ? vec3(0.07, 0.16, 0.52) :
           v < 0.6 ? vec3(0.13, 0.36, 0.78) : v < 0.76 ? vec3(0.36, 0.68, 0.95) :
           v < 0.9 ? vec3(0.66, 0.9, 1.0) : vec3(0.98);
}
vec4 fxSurface(uint kind, uint what)
{
    float t = floor(uSky.y * 20.0) / 20.0;
    if (kind == 0u)   // a cube's face
        return vec4(vec3(float(what & 31u), float((what >> 5u) & 31u), float((what >> 10u) & 31u)) / 31.0, 1.0);
    if (kind == 1u || kind == 2u) {   // a gate: a ball, its inside turning
        float size = kind == 1u ? 18.0 : 62.0;
        vec2 p = (floor(vUV / 8.0 * size) + 0.5) / size * 2.0 - 1.0;
        float r2 = dot(p, p);
        if (r2 > 1.0)
            return vec4(0.0);
        vec3 n = vec3(p.x, -p.y, sqrt(1.0 - r2));
        if (kind == 1u) {   // dark, with a star in it that beats
            float beat = 0.5 + 0.5 * sin(uSky.y * 6.0), core = 1.0 - sqrt(r2);
            float rim = 0.5 + 0.5 * sin(atan(p.y, p.x) * 3.0 + uSky.y * 3.0 - sqrt(r2) * 7.0);
            float star = max(core * core * (0.95 + 0.35 * beat),
                             (0.09 + 0.05 * beat) / (0.06 + 14.0 * abs(p.x * p.y) + 0.4 * r2) * 0.32);
            return vec4(gateColor(max(star, 0.12 + 0.24 * rim * sqrt(r2) + 0.25 * max(n.y * n.z, 0.0))), 1.0);
        }
        // its axis leans towards us; stripes wind from pole to pole
        vec3 ax = normalize(vec3(0.28, 0.34, 0.9)), e1 = normalize(cross(vec3(0.0, 1.0, 0.0), ax)), e2 = cross(ax, e1);
        float lat = acos(clamp(dot(n, ax), -1.0, 1.0)), lon = atan(dot(n, e2), dot(n, e1));
        float wave = 0.5 + 0.5 * sin(lon * 4.0 + lat * 3.4 - uSky.y * 3.2 + 0.5 * sin(lat * 5.0 - uSky.y));
        float v = wave * wave * (0.62 + 0.3 * n.z) + 0.12 * max(n.y, 0.0) + 0.3 * smoothstep(0.35, 0.0, lat);
        return vec4(gateColor(v), 1.0);
    }
    // a fire: heat in a volume, the hottest of it along the way in
    vec2 dims = vec2(float(what & 31u), float((what >> 5u) & 63u));
    vec2 q = (floor(vUV / 8.0 * dims) + 0.5) / dims;
    float x = q.x * 2.0 - 1.0, y = 1.0 - q.y, seed = float(what >> 11u) * 7.3, heat = 0.0;
    for (int k = 0; k < 9; k++) {
        float z = float(k) / 4.0 - 1.0;
        float sway = noise2(vec2(y * 2.6 - t * 2.6 + seed, z * 1.4 + 3.0)) - 0.5;
        float lick = noise2(vec2((x + sway * y) * 3.2 + seed, y * 3.4 - t * 4.2 + z * 2.0));
        float wide = 0.82 * smoothstep(-0.12, 0.16, y) * pow(1.0 - y, 0.62);
        heat = max(heat, 1.0 - length(vec2(x + sway * 1.1 * y, z * 0.9)) / max(wide, 0.02) - y * 0.12 +
                             (lick - 0.55) * (0.5 + 1.3 * y));
    }
    if (heat < 0.06)
        return vec4(0.0);
    return vec4(heat < 0.2 ? vec3(0.62, 0.1, 0.04) : heat < 0.38 ? vec3(0.9, 0.24, 0.05) :
                heat < 0.58 ? vec3(1.0, 0.5, 0.1) : heat < 0.8 ? vec3(1.0, 0.8, 0.28) : vec3(1.0, 0.96, 0.74), 1.0);
}
#endif

void main()
{
    float open = 1.0;   // the rooms the game doesn't show just now: not there
    if (uAround.w > 0.7) {
        open = texture(uRooms, vec2(vWorld.x, vWorld.z - vWorld.y - 0.05) / 1024.0).r;
        if (open < 0.02)
            discard;
    }
#if !defined(WORLD_MAP) && !defined(MODEL)
    if (((vTile >> 20u) & 7u) == 7u && (vTile & (1u << 19)) != 0u) {
        vec4 c = fxSurface((vTile >> 15u) & 7u, vTile & 0x7FFFu);
        if (c.a < 0.5)
            discard;
        float far_ = length(vWorld - uEye);
        oLit = vec4(c.rgb * uDepth.z, clamp(0.5 + (far_ - uDepth.x) / uDepth.y, 0.0, 1.0));
        oMat = vec4(0.0, 1.0, 4.0 / 8.0, 0.0);
        return;
    }
#endif
#ifdef WORLD_MAP
    if (uPassKind >= 2) {   // a room's: where the console has it over the floor
        // (the mesh again: a point h above the floor is drawn h px further up)
        vec4 c = overlayTexel(vec2(vWorld.x, vWorld.z - vWorld.y));
        if (((vTile >> 20u) & 7u) == 7u && (vTile & (1u << 19)) != 0u)   // an effect
            discard;
        if (c.a < 0.5 || tileTexel(vTile, vUV).a < 0.5)
            discard;
        oLit = vec4(c.rgb * uDepth.z * uCloud.z, uCloud.y);
        oMat = vec4(0.0);
        return;
    }
    if (uPassKind == 1) {   // the overlay plane: blended over (alpha: its opacity)
        // Its clouds with a body: the layer says where they are, the sight
        // line goes down through them.
        vec3 dir = normalize(vWorld - uEye), sum = vec3(0.0), tint = vec3(0.0);
        dir /= max(-dir.y, 0.2);
        float left = 1.0, some = 0.0;
        for (int k = 0; k < 14; k++) {
            float down = (float(k) + 0.5) / 14.0, up = 1.0 - down;   // 1: the top
            vec3 p = vWorld + dir * down * 15.0;
            float cov = 0.0;
            for (int j = 0; j < 5; j++) {
                vec2 o = j == 4 ? vec2(0.0) : vec2(float(j & 1), float(j >> 1)) * 11.0 - 5.5;
                vec4 c = overlayTexel(p.xz + o);
                cov += c.a * 0.2;
                tint += c.rgb * c.a;
                some += c.a;
            }
            vec2 q = p.xz + vec2(3.0, 1.0) * uTime;
            float n = 0.6 * noise2(q / 9.0 + 0.8 * up) + 0.4 * noise2(q / 3.6 - 1.7 * up);
            float dome = 0.25 + 0.75 * abs(2.0 * up - 0.7);   // widest low down
            float dens = smoothstep(dome * 0.62, dome * 0.62 + 0.3, cov + 0.55 * (n - 0.5));
            float a = 1.0 - exp(-dens * 0.55);
            sum += left * a * vec3(mix(0.62, 1.06, up) * (0.9 + 0.2 * n));
            left *= 1.0 - a;
        }
        if (left > 0.985 || some < 0.5)
            discard;
        vec4 c = vec4(tint / some * sum / (1.0 - left), 1.0);
        float d = length(vWorld - uEye);
        vec3 l = mix(c.rgb, uFog.rgb, uFog.a * 0.5 * smoothstep(uMisc.y, uMisc.z, d));
        float a = uCloud.y * mix(0.25, 1.0, smoothstep(24.0, 72.0, distance(vWorld.xz, uCloudClear)));
        a *= 1.0 - left;
        oLit = vec4(l * uDepth.z, a);
        oMat = vec4(0.0, 0.0, 2.0 / 8.0, a);
        return;
    }
    if (((vTile >> 20u) & 7u) == 7u && (vTile & (1u << 19)) != 0u) {   // an entrance mark
        vec2 d = abs(vUV - 4.0);
        float r = d.x + d.y, pulse = 0.5 + 0.5 * sin(uTime * 2.5);
        if (r > 2.5 + 0.5 * pulse || r < 1.0 + 0.5 * pulse)
            discard;
        oLit = vec4(vec3(1.0, 0.86, 0.5) * (0.85 + 0.3 * pulse) * uDepth.z, 0.5);
        oMat = vec4(0.0, 0.0, 2.0 / 8.0, 0.0);
        return;
    }
#endif
#ifdef MODEL
    vec4 tex = modelTexel();
    if (tex.a < 0.5)
        discard;
    vec3 col = tex.rgb;
    bool obj = false;
    vec3 n = normalize(vNrm);
    if (dot(n, uEye - vWorld) < 0.0)   // a face seen from behind: lit as its other side
        n = -n;
    // the nearest of the fixed normals, for the ambient occlusion
    int ni = n.y > 0.7 ? 0 : abs(n.x) > abs(n.z) ? (n.x > 0.0 ? 2 : 3) : (n.z > 0.0 ? 1 : 4);
#else
    vec4 tex = tileTexel(vTile, vUV);
    if (tex.a < 0.5)
        discard;
    vec3 col = tex.rgb;
    bool obj = (vTile & (1u << 19)) != 0u;
    // Sprites are lit pixel by pixel, each all over as in its middle: their
    // steps stay as hard as they were drawn.
    vec2 du = dFdx(vUV), dv = dFdy(vUV), to = floor(vUV) + 0.5 - vUV;
    float det = du.x * dv.y - du.y * dv.x;
    vec2 go = abs(det) > 1e-8 ? vec2(to.x * dv.y - to.y * dv.x, to.y * du.x - to.x * du.y) / det : vec2(0.0);
    vec2 across = vRound + dFdx(vRound) * go.x + dFdy(vRound) * go.y;
    vec3 mid = vWorld + dFdx(vWorld) * go.x + dFdy(vWorld) * go.y;
    uint edge = 0u;
    if (obj && vCell > 0) {
        int k = vCell - 1;
        edge = texelFetch(uEdges, ivec2(k % 64, k / 64) * 8 + clamp(ivec2(floor(vUV)), ivec2(0), ivec2(7)), 0).r;
        // Full colors and contrast: the art's own steps, further apart.
        float m = dot(col, vec3(0.3, 0.55, 0.15));
        float s = mix(m, m * m * (3.0 - 2.0 * m), 0.5) * 1.06;
        col = clamp(mix(vec3(s), col * (s / max(m, 0.004)), 1.22), 0.0, 1.0);
        // The line round it is the darkest of it, in a trace of its color.
        float top = max(col.r, max(col.g, col.b));
        if (edge == 1u)
            col = mix(vec3(1.0), col / max(top, 0.02), 0.7) * min(top, 0.045);
        else if (edge == 2u)
            col *= 0.6;
    }

    int ni = int((vTile >> 20u) & 7u);
    vec3 n = ni == 7 ? vec3(0.0, 1.0, 0.0) : NORMALS[min(ni, 5)];
#ifndef WORLD_MAP
    if (ni == 6) {   // a model's curved face: its slope, towards the eye
        if (vRound.y > 2.5) {   // a landscape's: smooth, as its corners say
            vec2 s = vec2(vRound.x, vRound.y - 4.0);
            n = normalize(vec3(s.x, sqrt(max(1.0 - dot(s, s), 0.0)), s.y));
        } else {
            n = normalize(cross(dFdx(vWorld), dFdy(vWorld)));
            if (dot(n, uEye - vWorld) < 0.0)
                n = -n;
        }
        ni = n.y > 0.7 ? 0 : abs(n.x) > abs(n.z) ? (n.x > 0.0 ? 2 : 3) : (n.z > 0.0 ? 1 : 4);
    }
#endif
#endif
#ifdef WORLD_MAP
    if (obj && (vTile & (1u << 25)) != 0u) {   // flat over the picture, as the UI
        oLit = vec4(col * uDepth.z, 0.5);
        oMat = vec4(1.0, 0.0, 5.0 / 8.0, 0.0);
        return;
    }
    if (ni == 6)
        n = normalize(texture(uWorldNrm, (vWorld.xz / 8.0 + 0.5) / vec2(textureSize(uWorldNrm, 0)))
                          .rgb * 2.0 - 1.0);
    else if (ni == 7)
        n = vec3(0.0, 1.0, 0.0);
#endif
#if !defined(MODEL)
    if (obj && ni == 5 && vRound != vec2(0.0)) {
        // Round as what it shows: across it and up it, with the relief its
        // own shading draws (lighter is taken to face up and out).
        vec2 px = floor(vUV) + 0.5;
        vec2 e = vec2(dFdx(vUV.x) < 0.0 ? -1.0 : 1.0, 0.0);
        vec4 l_ = tileTexel(vTile, clamp(px - e, 0.5, 7.5)), r_ = tileTexel(vTile, clamp(px + e, 0.5, 7.5));
        float bump = l_.a > 0.5 && r_.a > 0.5 ? clamp(dot(l_.rgb - r_.rgb, vec3(0.4)), -0.35, 0.35) : 0.0;
        n = normalize(vec3(0.85 * across.x - 0.6 * bump, 0.12 + 0.55 * across.y * across.y,
                           sqrt(max(1.0 - 0.72 * across.x * across.x, 0.1))));
    }
#endif
    if (uRoom.y < 0.999)   // dark art, light enough to see
    {
        vec3 texel = tex.rgb;
        float m = dot(col, vec3(0.3, 0.55, 0.15));   // (what is meant to be black stays so)
        col *= mix(1.0, pow(max(m, 0.02), (uRoom.y - 1.0) * (obj ? 0.5 : 1.0)), smoothstep(0.012, 0.05, m) * smoothstep(0.015, 0.05, distance(texel, uVoid)));
    }
#ifdef MODEL
    vec3 at_ = vWorld;
    uint edge = 0u;
#else
    vec3 at_ = obj ? mid : vWorld;
#endif
    vec3 L = normalize(uLightDir);
    float vis = (vTile & (1u << 31)) != 0u ? 1.0 : shadowAt(n, L);
    float shade = 1.0 - uDepth.w * (1.0 - vis);
    if (uSky.x > 0.0)
        shade *= 1.0 - uSky.x * cloudAt(at_, L, uSky.y);
#ifdef WORLD_MAP
    if (uCloud.z > 0.0) {   // the clouds' shadows, soft: four taps where the sun ray meets them
        vec2 q = vWorld.xz + L.xz / max(L.y, 0.2) * (uCloud.x - vWorld.y);
        float c = overlayTexel(q + vec2(-4.0, -3.0)).a + overlayTexel(q + vec2(4.0, -3.0)).a +
                  overlayTexel(q + vec2(-3.0, 4.0)).a + overlayTexel(q + vec2(3.0, 4.0)).a;
        shade *= 1.0 - uCloud.z * 0.25 * c;
    }
    float amb = ni == 0 || ni >= 6 ? 1.0 : 0.85;   // the ground keeps its colors where lit
#elif defined(MODEL)
    float amb = mix(0.85, 1.0, clamp(n.y, 0.0, 1.0));
#else
    float amb = ni == 0 || ni == 7 ? 1.0 : 0.85;
#endif
    // Relative to the sunlit floor, which keeps its colors.
    vec3 flat_ = uAmbient + uKey * max(L.y, 0.05);
    vec3 light = uAmbient * amb + uKey * max(dot(n, L), 0.0) * shade;
    vec3 rel = light / flat_;
    if (obj)
        // Sprites have shading of their own: the sun turns it, never burns it.
        rel = min(mix(vec3(shade), (uAmbient * 1.06 + uKey * max(dot(n, L), 0.0) * 1.35 * shade) / flat_, 0.8), vec3(1.0));
    vec3 lit = col * rel * uTint * (1.0 - uRoom.x * (obj ? 0.85 : 1.0));
    if (uLamps > 0) {
        vec3 stone = mix(col, vec3(dot(col, vec3(0.3, 0.55, 0.15))) * 1.1, obj ? 0.0 : uWarm);
        lit += (stone + 0.045) * lampsAt(at_, n, obj) * 1.3 * uRoom.z;   // (dark ground too)
        if (!obj)   // the flame itself
            for (int k = 0; k < 12; k++) {
                if (k >= uLamps)
                    break;
                vec2 q = vec2(vWorld.x - uLampPos[k].x, vWorld.z - vWorld.y - uLampPos[k].z + uLampPos[k].y + 6.0);
                float m = max(col.r, max(col.g, col.b));
                lit = max(lit, col * 1.12 * uRoom.z * smoothstep(0.55, 0.85, m) * (1.0 - smoothstep(8.0, 14.0, length(q))) *
                                   max(uLampCol[k].r, max(uLampCol[k].g, uLampCol[k].b)));
            }
    }
#ifdef WORLD_MAP
    if (ni == 7) {   // water: glints that twinkle, on the console's pixels
        vec2 p = floor(vWorld.xz);
        vec2 cell = floor(p / 3.0);
        float h = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453);
        float tw = pow(max(sin(uTime * 1.7 + h * 40.0), 0.0), 24.0) * step(0.93, fract(h * 7.31));
        lit += vec3(0.22, 0.26, 0.3) * tw * shade * 0.8;
    }
#endif
#ifndef MODEL
    if (ni == 7)
        lit = waterLit(col, lit, shade, L);
#endif
    // Lava lights itself, in slow pulses that wander over it.
    float hot = obj ? 0.0 : smoothstep(0.55, 0.7, col.r) * (1.0 - smoothstep(0.4, 0.46, col.g / max(col.r, 0.01))) *
                            (1.0 - smoothstep(0.05, 0.09, col.b));
    if (hot > 0.0)
        lit = mix(lit, col * (1.02 + 0.2 * noise2(floor(vWorld.xz) / 14.0 + vec2(0.3, 0.2) * uSky.y) +
                              0.1 * sin(uSky.y * 1.3)), hot * uSky.w);
    // The sun through the windows, where it falls.
    if (uWins > 0) {
        float b = beamAt(at_);
        lit += (col * 0.95 + 0.03) * vec3(1.0, 0.84, 0.55) * b *
               (obj ? 0.7 * clamp(0.6 * dot(n, -normalize(uBeam)) + 0.4, 0.0, 1.0) : max(dot(n, -normalize(uBeam)), 0.0) + 0.1);
    }

    // Point lights where the console drew this pixel (screen row = z - height).
    vec2 sp = vec2(vWorld.x - uCam.x, vWorld.z - vWorld.y - uCam.y) / vec2(256.0, 224.0);
    vec3 pl = texture(uLightMap, sp).rgb;
    // (nothing known past the console's screen: fade out there)
    vec2 past = max(max(-sp, sp - 1.0), 0.0);
    pl *= 1.0 - smoothstep(0.0, 0.15, max(past.x, past.y));
    lit += col * pl * uMisc.x;

    // A fight's spotlights, flashes and spells the console has as color math:
    // on the ground as it shows them; who stands there is lit by them.
    float more = 0.0;
    if (uMathAmt > 0.0) {
        vec3 m = (texture(uMath, clamp(sp, vec2(0.004), vec2(0.996))).rgb * 2.0 - 1.004) * uMathAmt;
        m *= step(vec3(0.012), abs(m));
        if (obj)
            lit += col * m * (m.r + m.g + m.b > 0.0 ? 1.1 * clamp(0.5 + 0.7 * n.y, 0.0, 1.0) : 0.6);
        else
            lit = max(lit + m, vec3(0.0));
        more = max(m.r, max(m.g, m.b));
    }
    if ((vTile & (1u << 28)) != 0u)   // it gives light itself (S3D_SHINE)
        lit = obj && uFight > 0.0 ? pow(col, vec3(0.72)) : col;   // (a spell's dim parts too)

    // The art stays the art: light makes a pixel no brighter than white
    // paint would be there, eased, and all of its color the same, so the
    // picture's own steps and hues never wash out.
    float full = max(col.r, max(col.g, col.b)), top = max(lit.r, max(lit.g, lit.b));
    float lim = obj ? max(full, min(0.2 + 0.92 * full, 0.86)) : max(full * 1.08, min(0.42 + 0.95 * full, 0.92));
    float knee = max(0.65 * lim, full);
    if (!obj)
        lim = max(lim, min(full + more, 1.0));
    if (top > knee)
        lit *= (knee + (lim - knee) * (1.0 - exp((knee - top) / (lim - knee)))) / top;

    if (edge == 1u)   // no light turns the line round a sprite
        lit = col * uTint;

    float dist = length(vWorld - uEye);
    lit = mix(lit, uFog.rgb, uFog.a * smoothstep(uMisc.y, uMisc.z, dist));
    bool nothing = uAround.w > 0.0 && !obj && distance(tex.rgb, uVoid) < 0.004;   // the void: no light, no shade
    lit = nothing ? uAround.rgb : mix(uAround.rgb, lit, open);
    lit *= uDepth.z;   // the console's brightness (fades)

    // For the lens a thing is as far away as the ground it stands on, from its
    // foot to its top: the blur changes evenly over the scene, never in patches.
    dist = length(vec3(vWorld.x, uCam.z, vWorld.z) - uEye);
    float depth = clamp(0.5 + (dist - uDepth.x) / uDepth.y, 0.0, 1.0);
    bool raised = (vTile & (1u << 24)) != 0u;
    float cls = obj ? 4.0 : raised ? 3.0 : 2.0;
    oLit = vec4(lit, depth);
    // a: the normal for the ambient occlusion (ssao.frag), index + 1 over 8;
    // 0 for sprites, which get none.
#ifdef WORLD_MAP
    // The ground's normal as the nearest of ssao.frag's (up unless steep);
    // water gets none (it would darken under every shore).
    int ao = ni;
    if (ni == 6)
        ao = n.y > 0.7 ? 0 : abs(n.x) > abs(n.z) ? (n.x > 0.0 ? 2 : 3) : (n.z > 0.0 ? 1 : 4);
    oMat = vec4(0.0, obj ? (vTile & (1u << 28)) != 0u ? 0.7 : 1.0 : 0.0, cls / 8.0, obj || ni == 7 ? 0.0 : float(min(ao, 5) + 1) / 8.0);
#else
    oMat = vec4(0.0, obj ? (vTile & (1u << 28)) != 0u ? 0.7 : 1.0 : 0.0, cls / 8.0, obj || ni == 7 || nothing ? 0.0 : float(min(ni, 5) + 1) / 8.0);
#endif
}
#endif
