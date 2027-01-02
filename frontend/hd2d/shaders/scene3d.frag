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
    if ((tile & (1u << 18)) == 0u || (tile & (1u << 19)) != 0u) {   // 4 bpp: planes 2 and 3 eight words on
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
uniform usampler2D uPackRects;   // per entry: (page, x, y, w), (h, src w, src h, its surface's page or 0)
uniform highp sampler2DArray uPackAtlas;
#ifndef SHADOW_PASS
// Asset packs (docs/ASSET-PACKS.md): BG tiles with a replacement. The
// lookup is by (VRAM address / 8, palette, + 8 for sprites), filled each
// frame for the tiles the meshes show; 0: none, else the atlas entry + 1.
uniform int uPack;
uniform usampler2D uPackLut;
#endif

#ifdef SHADOW_PASS
uniform float uTallest;          // nothing of the map higher than that casts a shadow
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
        if (r1.w != 0u) {   // pixel art with a surface: every pixel sharp, and as wide as the next
            vec2 w = max((abs(duvx) + abs(duvy)) * rect / 8.0, vec2(1e-4));
            if (max(w.x, w.y) < 2.0) {   // (the quad lies on whole target pixels: s3d_snap_sprites)
                t = floor(t) + 0.5;
                return textureLod(uPackAtlas, vec3((vec2(float(r0.y), float(r0.z)) + t) / asize, at.z), 0.0);
            }
        }
        return textureGrad(uPackAtlas, at, duvx * s, duvy * s);
#endif
    }
#ifndef SHADOW_PASS
    if (uPack != 0 && (tile & (1u << 27)) == 0u) {
        int row = int((tile >> 15u) & 7u) + ((tile & (1u << 19)) != 0u ? 8 : 0);
        uint e = texelFetch(uPackLut, ivec2(int((tile & 0x7FFFu) >> 3u), row), 0).r;
        if (e != 0u) {
            if ((tile & (3u << 29)) == (1u << 30) && (tile & (1u << 19)) != 0u)   // (its own effects stay part of it)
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
    if ((tile & (1u << 19)) != 0u && (tile & (3u << 29)) != 0u && (tile & (3u << 29)) != (3u << 29) && (c > 12) == ((tile & (1u << 29)) != 0u))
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
    bool two = (tile & (1u << 18)) != 0u;   // (with obj: S3D_OF_MAP, a figure in the map's colors)
    int idx = c == 0 ? 0 : (obj && !two ? 128 : 0) + pal * (two && !obj ? 4 : 16) + c;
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

#ifndef MODEL
// A sprig before a tree's crown (scene3d_leaves.h): some leaves, each
// pointed, cut out of a quad that shows what the crown shows there. vRound:
// where on it, -1 to 1 (up it coded, past a wood's edge the lower); what of
// it: 0 nothing, else how far along its leaf, in its middle more than 1.
in vec2 vRound;                  // a sprite's: across it, up it
flat in int vCell;               // its tile in uEdges, 1.. (0: none)
bool isSprig() { return ((vTile >> 20u) & 7u) == 6u && (vTile & (1u << 19)) == 0u && vRound.y < -6.0; }
float sprig(vec2 p, float seed)
{
    const float S = 5.5;                       // (in pixels about as large as the art's)
    p = (floor(p * S) + 0.5) / S;
    float best = 0.0;
    for (int k = 0; k < 6; k++) {
        float a = 6.2832 * (float(k) / 5.0 + seed) + 0.7 * sin(9.0 * seed + float(k) * 2.3), ca = cos(a), sa = sin(a);
        vec2 q = k == 5 ? p : p - 0.50 * vec2(ca, sa);
        q = vec2(ca * q.x + sa * q.y, ca * q.y - sa * q.x);
        float t = q.x / 0.52, w = 0.30 * (1.0 - t * t) * (1.15 - 0.45 * t);
        if (abs(t) < 1.0 && abs(q.y) < w)
            best = max(best, 0.15 + 0.35 * (t + 1.0) + 0.10 * float(k & 1));
    }
    return best;
}
#endif

#ifdef SHADOW_PASS
void main()
{
#ifndef MODEL
    if (isSprig() && sprig(vec2(vRound.x, vRound.y + (vRound.y < -15.0 ? 20.0 : 10.0)), float(vCell) * 0.618) == 0.0)
        discard;
#endif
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
    if ((((vTile >> 20u) & 7u) == 7u || (vTile & (1u << 28)) != 0u) && (vTile & (1u << 19)) != 0u)   // an effect, or what gives light
        discard;
    if ((vTile & (1u << 19)) == 0u && vWorld.y > uTallest)   // (what is painted behind a place keeps no low sun from it)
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
#ifdef WORLD_MAP
uniform vec4 uOnce;              // the screen's corner on the map; a picture that doesn't repeat: across 1, down 2; added 1
#endif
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

#ifndef MODEL
bool landWater()   // a landscape's water (scene3d_terrain.h)
{
    return (vTile & (1u << 19)) == 0u && ((vTile >> 20u) & 7u) == 7u && vRound.x > 1.5;
}
// The dots and dashes of light drawn on its tiles: out, it has light of its
// own. What is bright with dark near it both above and below, or both sides.
vec3 calmTexel(uint tile, vec2 uv, vec3 col)
{
    const vec3 W = vec3(0.3, 0.55, 0.15);
    vec3 best = col;
    for (int way = 0; way < 2; way++) {
        vec3 side[2];
        for (int k = 0; k < 2; k++) {
            side[k] = col;
            for (int j = 1; j <= 2; j++) {
                vec2 d = (way == 0 ? vec2(0.0, 1.0) : vec2(1.0, 0.0)) * float(k == 0 ? -j : j), q = uv + d;
                if (min(q.x, q.y) < 0.0 || max(q.x, q.y) > 8.0)
                    q = uv - d;
                vec4 c = tileTexel(tile, clamp(q, 0.5, 7.5));
                if (c.a > 0.5 && dot(c.rgb, W) < dot(side[k], W))
                    side[k] = c.rgb;
            }
        }
        vec3 calm = dot(side[0], W) > dot(side[1], W) ? side[0] : side[1];
        if (dot(calm, W) < dot(best, W))
            best = calm;
    }
    return dot(col - best, W) > 0.10 ? best : col;
}
#endif

// The back layer's tiles by place, where the console adds it to the front one
// (falls, glass): x: 0 it doesn't, 2 half and half, 3 added, 4 taken away;
// y: its characters.
uniform usampler2D uBackMap;
uniform ivec2 uMix;
uniform bvec2 uVeil;             // the third layer is mixed with the front one; with the back one
vec4 behind()
{
    if (uMix.x == 0 || (vTile & (1u << 19)) != 0u || (vTile & (1u << 29)) == 0u)
        return vec4(0.0);
    vec2 q = vec2(vWorld.x, vWorld.z - vWorld.y);
    ivec2 t = ivec2(floor(q / 8.0));
    if (t.x < 0 || t.y < 0 || t.x > 127 || t.y > 127)
        return vec4(0.0);
    uint e = texelFetch(uBackMap, t, 0).r;
    vec2 uv = q - vec2(t) * 8.0;
    if ((e & 0x4000u) != 0u)
        uv.x = 8.0 - uv.x;
    if ((e & 0x8000u) != 0u)
        uv.y = 8.0 - uv.y;
    uint tile = ((uint(uMix.y) + (e & 0x3FFu) * 16u) & 0x7FFFu) | ((e >> 10u) & 7u) << 15u;
    vec4 c = tileTexel(tile, uv);
#ifndef MODEL
    if (landWater() && c.a > 0.5)
        c.rgb = calmTexel(tile, uv, c.rgb);
#endif
    return c;
}

uniform sampler2DShadow uShadowMap;
uniform sampler2D uLightMap;     // point lights, in the console's screen space
uniform vec3 uLightDir;          // towards the key light
uniform vec4 uCast;              // towards what casts the shadows; 1: that is a room's windows, behind what faces the eye
uniform vec3 uKey;
uniform vec3 uAmbient;
uniform vec3 uEye;
uniform vec3 uCam;               // the game's camera: map px at the screen's top-left; the floor it is on
uniform vec4 uFog;               // rgb, amount
uniform vec4 uDepth;             // focus distance, depth range, brightness, shadow amount
uniform sampler2D uMath;         // what the console's color math adds to a fight's picture (0.5: nothing)
uniform vec4 uKeep;              // all of the place at once: what is left of each color, whether
uniform float uMathAmt, uFight, uMathFoot, uSwapped;   // uSwapped: 1: enemies take it as the place does, 2: they are a part of it
uniform sampler2D uRooms;        // how much of each tile's room shows (s3d_rooms)
#if !defined(WORLD_MAP) && !defined(MODEL)
uniform sampler2D uSeams;        // how much brighter each tile gets at its left, right, top, bottom (s3d_seams)
uniform float uEven;
#endif
uniform vec4 uFire;              // the world map: where fire breaks out of it, and how strong it is
uniform float uStage;            // 1: the place is a picture seen from the front
uniform vec4 uArea;              // the place on its map, px: left, top, right (0: all of it), bottom
uniform float uSolo;             // its front layer isn't repeated there
uniform vec2 uSides;             // where it goes on mirrored, left and right (-1: nowhere)
uniform vec4 uAround;            // the void's color, whether there are rooms
#if !defined(MODEL)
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
uniform vec2 uOver;              // how far what flies has come, under them
float cloudAt(vec3 p, vec3 L, float time)
{
    vec2 q = p.xz - L.xz / max(L.y, 0.2) * p.y + vec2(9.0, 3.5) * time + uOver;
    float n = 0.55 * noise2(q / 170.0) + 0.3 * noise2(q / 75.0 + 17.0) + 0.15 * noise2(q / 32.0 + 5.0);
    return smoothstep(0.5, 0.66, n);
}
// Bright windows (s3d_windows): each x0, x1, h0, h1 on a wall at z. The sun
// comes in through them along uBeam: how much of it passes through p.
uniform int uWins;
// Who stands about, for the lights' shadows: their feet, half their width and
// their height; their outlines lie under the map seen from above (uTop).
uniform highp sampler2D uTop;
uniform int uStands;
uniform vec3 uStand[16];
uniform vec3 uStandSize[16];
// And what they stand on: feet and half their width; its hue, and how dark it is (0-1).
uniform int uFeet;
uniform int uFootWho[16];      // who it is, as uEdges says it (0: not known)
uniform vec4 uFoot[16];
uniform vec4 uUnder[16];
float outline(int k, vec2 q, float r)   // q: across, up, px; r: how blurred, px
{
    vec2 size = uStandSize[k].xy, cell = vec2(64.0, 128.0);
    if (abs(q.x) > size.x + r || q.y < -r || q.y > size.y + r)
        return 0.0;
    float sum = 0.0, n = 0.0;
    for (int j = 0; j < 25; j++) {
        vec2 o = vec2(float(j % 5) - 2.0, float(j / 5) - 2.0) * 0.5;
        float w = exp(-1.6 * dot(o, o));
        vec2 a = vec2((q.x + o.x * r) / size.x * 0.5 + 0.5, max(q.y + o.y * r, 0.3) / size.y);
        n += w;
        if (all(greaterThan(a, vec2(0.0))) && all(lessThan(a, vec2(1.0))))
            sum += texelFetch(uTop, ivec2(64 * k, 1024) + ivec2(a * cell), 0).r < 0.99 ? w : 0.0;
    }
    return sum / n;
}
// How much of a light of that size (px across), `to` from p, gets past them:
// each throws its own outline, turned to the light, sharp at its feet and
// softer the further it falls.
float pastThem(vec3 p, vec3 to, float wide, bool obj)
{
    float open = 1.0;
    for (int k = 0; k < 16; k++) {
        if (k >= uStands)
            break;
        vec2 c = uStand[k].xz - p.xz, D = c - to.xz, size = uStandSize[k].xy;   // D: from the light to it
        float far_ = length(D);
        if (far_ < 5.0 || (obj && abs(c.y) < 4.0 && abs(c.x) < size.x + 3.0))   // (in the fire; itself)
            continue;
        D /= far_;
        float d = dot(to.xz, D);
        if (d > -0.5)
            continue;
        float t = dot(c, D) / d;
        if (t < 0.0 || t > 0.97)
            continue;
        vec3 hit = to * t;
        float up = p.y + hit.y - uStand[k].y, side = dot(hit.xz - c, vec2(D.y, -D.x));
        float r = 0.45 + wide * t, turn = smoothstep(-0.3, 0.3, D.y);   // (seen from behind: the other way round)
        if (abs(side) > size.x + r || up > size.y + r || up < -r - 1.0)
            continue;
        float v = (turn > 0.0 ? turn * outline(k, vec2(side, up), r) : 0.0) + (turn < 1.0 ? (1.0 - turn) * outline(k, vec2(-side, up), r) : 0.0);
        open = min(open, 1.0 - 0.88 * v);
    }
    return open;
}
// A light of the place's own, from high above (hd2d_sunlight.h): each where it
// meets the floor and how wide; how strong, its beat, 1: through a grate, 1: a lamp's.
#if !defined(WORLD_MAP) && !defined(MODEL)
uniform vec3 uHalves;            // (only so near that side: map px, 0: all of it; from which row down; where the side is)
uniform vec4 uOnce;              // the front layer in here (px) is there once
uniform vec2 uMirror;            // on, twice the side's x: this is its picture past the side
uniform vec2 uJoin;              // the rows past which those go on (top, foot; 0: none)
uniform vec2 uAgain;             // (and so its picture past the top, or below 0 past the foot)
#endif
uniform int uShafts;
uniform vec4 uShaft[4], uShaftAmt[4];
uniform vec3 uShaftDir, uShaftCol;
float shaftAt(vec3 p, float time)
{
    float sum = 0.0;
    for (int k = 0; k < 4; k++) {
        if (k >= uShafts)
            break;
        if (uShaftAmt[k].w > 1.5) {   // a thin sheet of light from a small machine, to and fro
            vec2 to = p.xz - uShaft[k].xz, way = vec2(cos(uShaftAmt[k].y), sin(uShaftAmt[k].y));
            float down = uShaft[k].y + uShaft[k].w - p.y, lean = uShaftAmt[k].z;
            if (down < 2.0)
                continue;
            float off = abs(dot(to, way) - lean * down) / sqrt(1.0 + lean * lean), wide = abs(dot(to, vec2(-way.y, way.x))) / ((uShaftAmt[k].w - 2.0) * down);
            sum += (1.0 * exp(-off * off * 2.4) + 0.20 * exp(-off * off * 0.03)) * smoothstep(1.03, 0.98, wide) * uShaftAmt[k].x;
            continue;
        }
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
uniform vec4 uWin[8];
uniform float uWinZ[8];
uniform vec3 uBeam, uBeamCol;
uniform vec4 uStone;             // floors of hewn stone, masonry below the edges (uFlow), a dungeon: 0-1
uniform float uRagged;           // a cave's edges are cut out
uniform vec4 uRock;              // how much is bare rock, in a cave, under the sky, its water is as warm as wood
uniform vec4 uSand;              // its color, whether it runs
uniform int uSinks;
uniform vec3 uSink[6];           // where to: x, y, reach
uniform vec2 uDeep;              // its lowest ground, its highest
uniform vec3 uMoss;              // what shines on a cave's walls
uniform vec3 uMasonry, uHaze;
uniform float uPanels;           // how much the lamps, buttons and screens in the art shine
uniform vec2 uMetal;             // how much is metal, how far it has rusted
uniform vec2 uMapSize;
uniform int uWorn;               // places the years have been hard on: x, y, reach; 1 water, 2 broken, 3 blood, a seed
uniform vec3 uWear[8], uWearHow[8];
uniform vec4 uMark[6], uMarkHow[6];   // what a spell left: where, how wide; what (1 wet, 2 frost, 3 dark, 4 burnt), how much, which, 0
uniform int uMarks;
uniform vec4 uPuddle;            // how wet the ground is, rain now, a wood at night (its dark earth stays so), how much it is night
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
// The net of light on the bed, deep px down: where the line of sight, bent
// at the surface and swayed by its ripples (g), comes to it. The way down and
// up again takes its light, red first, and its sharpness.
vec3 bedLight(vec3 col, float shade, vec2 g, float deep)
{
    vec3 V = normalize(uEye - vWorld);
    vec3 down = refract(-V, normalize(vec3(-g.x * 0.5, 1.0, -g.y * 0.5)), 0.75);
    vec2 bed = (vWorld.xz + down.xz / max(-down.y, 0.3) * deep) * 0.8;
    float soft = 0.35 + 0.06 * deep, net = 0.0;
    for (int k = 0; k < 4; k++)
        net += caustic(bed + (vec2(float(k & 1), float(k >> 1)) - 0.5) * 2.0 * soft, uSky.y * 0.36);
    net = smoothstep(0.02, 0.75, net * 0.25);
    return (col * 1.7 + vec3(0.05, 0.085, 0.08)) * exp(-vec3(0.085, 0.022, 0.030) * deep) * net * shade * uSky.z;
}
// deep: how far down its bed is (px).
vec3 waterLit(vec3 col, vec3 lit, float shade, vec3 L, float deep)
{
    float t = uSky.y;
    vec2 p = floor(vWorld.xz * 2.0) * 0.5;
    vec2 a = vec2(0.11, 0.05), b = vec2(-0.04, 0.13), c = vec2(0.21, -0.17), d = vec2(-0.33, -0.12);
    vec2 g = a * cos(dot(p, a) + t * 1.1) + b * cos(dot(p, b) - t * 0.9) +
             0.5 * c * cos(dot(p, c) + t * 1.7) + 0.35 * d * cos(dot(p, d) + t * 2.3);
    vec3 n = normalize(vec3(-g.x * 1.4, 1.0, -g.y * 1.4));
    vec3 V = normalize(uEye - vWorld);
    lit *= 1.0 + 0.22 * (g.x + g.y);
    lit += bedLight(col, shade, g, deep);
    vec3 R = reflect(-V, n);
    lit += vec3(1.0, 0.95, 0.8) * pow(max(dot(R, L), 0.0), 60.0) * 0.45 * shade * uSky.z;
    float fres = 0.05 + 0.6 * pow(1.0 - max(dot(n, V), 0.0), 4.0);
    return mix(lit, vec3(0.5, 0.66, 0.85) * (0.6 + 0.4 * shade), fres * uSky.z);
}

#ifndef MODEL
#ifndef MODEL
#ifdef WORLD_MAP
const int SHEETS = 9;
#else
const int SHEETS = 0;            // (there the art itself shows, here and there)
uniform float uLava;             // the art of the fourth palette is molten
#endif
vec2 hash22(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.xx + q.yz) * q.zy);
}
// A sea of lava at p (px): slow swells, hot where they part, sheets of cold
// rock that form, drift, crack and go under; near (0-1) its shore it is crust.
vec3 lavaSea(vec2 p, float near_, float t)
{
    vec2 drift = vec2(0.9, 0.35) * t;
    vec2 q = (p + drift) / 10.0;   // (small waves)
    vec2 w = vec2(noise2(q + 0.05 * t), noise2(q * 1.1 + 17.0 - 0.06 * t)) - 0.5;
    vec2 w2 = vec2(noise2(q * 2.3 + 2.6 * w + 5.0 + 0.09 * t), noise2(q * 2.3 + 2.6 * w + 41.0 - 0.08 * t)) - 0.5;
    vec2 r = q + 1.5 * w + 0.55 * w2;
    float swell = 0.5 + 0.5 * sin(3.1 * r.x + 5.2 * r.y + 3.5 * noise2(r * 1.3) - 0.5 * t);
    float heat = 0.34 + 0.10 * (1.0 - near_) + 0.46 * swell * swell + 0.30 * noise2(r * 2.4 - 0.1 * t);
    // The skin wrinkles where it is pushed together: thin dark folds.
    float fold = abs(sin(7.0 * r.x - 4.0 * r.y + 5.0 * w2.x));
    heat *= 0.80 + 0.20 * smoothstep(0.0, 0.35, fold);
    vec3 c = mix(vec3(0.50, 0.06, 0.01), vec3(0.92, 0.25, 0.02), smoothstep(0.12, 0.50, heat));
    c = mix(c, vec3(1.0, 0.47, 0.07), smoothstep(0.50, 0.90, heat));
    // The sheets: each has a place, and its own time to come and go.
    vec2 s = (p + 0.8 * drift) / 25.0 + 0.24 * (vec2(noise2(p / 15.0), noise2(p / 15.0 + 19.0)) - 0.5) + 0.05 * w, cell = floor(s);
    float rock = 0.0, rim = 0.0;
    for (int k = 0; k < SHEETS; k++) {
        vec2 at = cell + vec2(float(k % 3), float(k / 3)) - 1.0, h = hash22(at), h2 = hash22(at + 57.0);
        float age = t / (26.0 + 22.0 * h2.x) + h2.y, turn = floor(age), u = age - turn;
        vec2 g = hash22(at + 131.0 * mod(turn, 64.0));
        if (g.x > 0.08)            // (not every time)
            continue;
        vec2 d = s - at - 0.25 - 0.5 * g;
        float turn_ = 6.28 * h.x, wide = 0.20 + 0.32 * g.y;
        d = mat2(cos(turn_), -sin(turn_), sin(turn_), cos(turn_)) * d * vec2(1.0, 1.35 + 0.5 * h.y);
        float grown = smoothstep(0.0, 0.42, u) * (1.0 - smoothstep(0.72, 1.0, u));   // it spreads; it goes under from its edge in
        float in_ = wide * grown - length(d) - 0.10 * (abs(d.x + d.y) + abs(d.x - d.y));
        float here = smoothstep(0.0, 0.05, in_) * smoothstep(0.0, 0.22, grown);
        float crack = abs(noise2(s * 5.0 + 9.0 * h) - 0.5);
        here *= mix(1.0, smoothstep(0.0, 0.09, crack), smoothstep(0.55, 0.85, u));   // it breaks up before it sinks
        here *= 1.0 - 0.6 * smoothstep(0.80, 1.0, u);
        rock = max(rock, here);
        rim = max(rim, smoothstep(-0.07, 0.0, in_) * (1.0 - smoothstep(0.0, 0.06, in_)) * grown);
    }
    float edge = near_ + 0.10 * (noise2(p / 13.0 + 3.0) - 0.5) + 0.06 * w2.y, mid_ = 1.0 - smoothstep(0.15, 0.85, near_);
    float shore_ = smoothstep(0.84, 0.98, edge);   // (only where it meets the land)
    float vein = smoothstep(0.05, 0.0, abs(noise2(p / 8.0 + 0.5 * w2) - 0.5)) * (0.55 + 0.45 * sin(0.7 * t + p.x * 0.05));
    vec3 cold = vec3(0.085, 0.060, 0.058) * (0.65 + 0.9 * noise2(p / 3.0) * noise2(p / 11.0 + 8.0) + 0.35 * swell);
    c = mix(c, c * vec3(1.06, 1.22, 1.35), mid_);              // hottest far out
    c *= 1.0 - 0.50 * smoothstep(0.72, 0.92, edge);            // it cools towards the land
    c = mix(c, vec3(1.0, 0.50, 0.10), 0.35 * rim * (1.0 - shore_));
    c = mix(c, cold, 0.94 * rock);
    return mix(c, cold + vec3(0.50, 0.10, 0.01) * vein * (1.0 - smoothstep(0.96, 1.06, edge)), shore_);
}
#endif
// What the water here does (scene3d_water.h), by place in the picture: the way
// it runs and how fast, how near a fall's foot is, and the shore.
uniform sampler2D uFlow;
vec4 waterAt()
{
    vec4 w = texture(uFlow, vec2(vWorld.x, vWorld.z - vWorld.y) / 1024.0);
    w.xy = (w.xy * 255.0 - 128.0) / 127.0;
    return w;
}
// Streaks along dir, in water that is carried along it: noise drawn out that
// way, in two copies that start over in turn, so nothing stretches for good
// where the current bends.
float streaks(vec2 p, vec2 dir, float reach, float fine, float run)
{
    float sum = 0.0;
    for (int k = 0; k < 2; k++) {
        float f = fract(run + 0.5 * float(k)), a = 0.0;
        vec2 q = p - dir * (f - 0.5) * reach * 4.0 + float(k) * 37.0;
        for (int i = -2; i <= 2; i++)
            a += noise2((q + dir * float(i) * reach * 0.42) * fine);
        sum += a * 0.2 * (1.0 - abs(2.0 * f - 1.0));
    }
    return clamp((sum - 0.5) * 1.9 + 0.5, 0.0, 1.0);
}
// Running water, on a stream's surface (fall 0) or down a face (1): the
// current's threads tilt it, so sun and sky break up along them; where it is
// fast its crests are white.
vec3 flowLit(vec3 col, float shade, vec3 L, vec2 dir, float speed, float fall, float foot)
{
    float t = uSky.y, sun = 0.45 + 0.55 * shade;
    vec2 p = floor(vec2(vWorld.x, vWorld.z - vWorld.y) * 2.0) * 0.5;   // (runs on over an edge)
    vec2 side = vec2(-dir.y, dir.x);
    float reach = mix(7.0, 15.0, fall), run = t * mix(0.9, 1.7, fall);
    float a = 0.5, b = 0.5, fine = 0.5;
    if (fall < 1.0) {
        a = streaks(p, dir, reach, 0.42, run);
        b = streaks(p + side, dir, reach, 0.42, run);
        fine = streaks(p + 71.0, dir, reach * 0.6, 0.95, run * 1.3);
    }
    if (fall > 0.0) {   // (straight down: threads as long as they like)
        float y = p.y - t * 95.0, y2 = p.y - t * 130.0;
        a = mix(a, smoothstep(0.2, 0.8, 0.65 * noise2(vec2(p.x * 0.55, y * 0.04)) + 0.35 * noise2(vec2(p.x * 1.3 + 31.0, y2 * 0.09))), fall);
        b = mix(b, smoothstep(0.2, 0.8, 0.65 * noise2(vec2(p.x * 0.55 + 0.55, y * 0.04)) + 0.35 * noise2(vec2(p.x * 1.3 + 32.3, y2 * 0.09))), fall);
        fine = mix(fine, noise2(vec2(p.x * 1.9 + 77.0, y2 * 0.13)), fall);
        col *= 1.0 - 0.16 * fall;
    }
    float slope = (b - a) * 2.2 + (fine - 0.5) * 0.5;
    vec3 up = normalize(vec3(0.0, 1.0 - 0.75 * fall, fall));   // (bends over the edge)
    vec3 n = normalize(up + vec3(side.x, 0.0, side.y * (1.0 - fall)) * slope);
    vec3 V = normalize(uEye - vWorld);
    vec3 lit = col * mix(0.80 + 0.36 * a + 0.12 * (fine - 0.5), 0.68 + 0.34 * a + 0.22 * (fine - 0.5), fall) * mix(0.62, 1.0, shade);
    float glint = pow(max(dot(reflect(-V, n), L), 0.0), 24.0);
    lit += vec3(1.0, 0.95, 0.82) * glint * mix(0.3, 0.12, fall) * shade * uSky.z;
    lit = mix(lit, vec3(0.5, 0.66, 0.85) * sun, (0.05 + 0.4 * pow(1.0 - max(dot(n, V), 0.0), 3.0)) * uSky.z);
    float crest = smoothstep(0.66, 0.9, 0.6 * a + 0.4 * fine) * speed;
    float broken = smoothstep(0.6, 1.1, 0.5 * a + 0.5 * fine + 0.75 * foot * foot) * foot;
    return mix(lit, vec3(0.80, 0.88, 0.93) * sun, clamp(max(crest * mix(0.42, 0.34, fall), 0.8 * broken), 0.0, 1.0));
}
// White water on a surface: churned near the foot of a fall (0-1, 1 there),
// at a shore (0-1) lines that lap at it. Smooth: what flies off it is
// s3d_fx_drops'.
vec3 foamLit(vec3 lit, float shade, float foot, float shore)
{
    float t = uSky.y;
    vec2 p = vWorld.xz, bend = vec2(noise2(p / 9.0 + 0.35 * t), noise2(p / 9.0 + 40.0 - 0.3 * t)) * 7.0;
    float n = noise2(p / 6.0 + vec2(0.2, -0.5) * t), white = 0.0;
    if (foot > 0.0) {
        float body = smoothstep(0.42, 0.95, foot + 0.4 * (n - 0.5));
        float flecks = 0.6 * noise2((p + bend) / 4.2 - vec2(0.0, 0.9) * t) + 0.4 * noise2((p - bend) / 2.1 - vec2(0.0, 1.4) * t);
        white = max(body, 0.6 * smoothstep(0.0, 0.22, flecks - 1.02 + 0.75 * smoothstep(0.1, 0.8, foot)));   // it breaks up on its way out
    }
    if (shore > 0.0) {
        float d = (1.0 - shore) * 32.0 - 4.0 + 6.0 * (n - 0.5);
        float lap = 2.2 + 1.6 * sin(t * 0.9 + 6.0 * noise2(p / 40.0));      // the edge itself
        float in_ = mod(t * 3.2 + 9.0 * noise2(p / 34.0 + 7.0), 17.0);      // a wave on its way in
        float w = 1.0 - smoothstep(0.4, 2.0, abs(d - lap));
        w = max(w, (1.0 - smoothstep(0.2, 1.8, abs(d - (17.0 - in_)))) * smoothstep(0.0, 6.0, in_) * 0.7);
        w = max(w, 0.45 * (1.0 - smoothstep(lap - 0.8, lap + 0.8, d)));
        white = max(white, 0.7 * w * smoothstep(0.25, 0.7, noise2((p + 0.5 * bend) / 4.5)));
    }
    return mix(lit, vec3(0.80, 0.88, 0.92) * (0.45 + 0.55 * shade), 0.8 * white);
}
#endif

#if !defined(WORLD_MAP) && !defined(MODEL)
// A sewer's water, as the original has it: a dark sheet, half clear, in which
// the wall goes on down and is lost; along the wall a line of lights that
// trade places, three steps of a 24 frame round; white drops where a pipe
// spills. Here it moves, too, from what falls and swims in it.
uniform ivec3 uStir;             // how many rings, wakes, pipes
uniform vec4 uRing[20], uWake[5];
uniform vec4 uSpill[10];
vec3 sewerWater(vec2 q, inout vec3 n, out float bright)
{
    float t = uSky.y;
    vec2 p = floor(q * 2.0) * 0.5 + 0.25;
    vec2 g = 0.05 * vec2(noise2(p / 15.0 + vec2(0.16, 0.07) * t) - noise2(p / 15.0 + 7.0 - vec2(0.10, 0.15) * t),
                         noise2(p / 13.0 + 21.0 + vec2(-0.13, 0.11) * t) - noise2(p / 13.0 + 33.0 + vec2(0.08, -0.14) * t));
    float crest = 0.0;
    for (int k = 0; k < uStir.x; k++) {   // rings about a drop: three, each weaker
        vec2 d = (p - uRing[k].xy) * vec2(1.0, 1.15);
        float r = length(d), age = uRing[k].z, at = 2.0 + 13.0 * age, far_ = r - at;
        if (abs(far_ + 4.0) > 12.0)
            continue;
        float w = uRing[k].w * (1.0 - age / 2.6) * (1.0 - age / 2.6) * smoothstep(3.0, 0.5, far_) * smoothstep(-13.0, -3.0, far_);
        float s = cos(far_ * 1.45);
        g += d / max(r, 0.5) * 0.42 * w * s;
        crest += w * smoothstep(0.55, 1.0, s);
    }
    for (int k = 0; k < uStir.y; k++) {   // who swims: the water about it, and a wake behind when it goes
        vec2 d = p - uWake[k].xy, way = vec2(cos(uWake[k].z), sin(uWake[k].z));
        if (dot(d, d) > 2500.0)
            continue;
        float up = fract(uWake[k].w), go = floor(uWake[k].w) / 50.0;
        // A small circle about each lid, then a wider one about both, then an oval.
        float two = length(vec2(abs(d.x) - 5.5, d.y * 1.2)) - 2.5 - 4.0 * up, one = length(d * vec2(1.0, 1.15)) - 9.5;
        float oval = (length(d / vec2(14.0, 6.0)) - 1.0) * 8.0;
        float off = mix(mix(two, one, smoothstep(0.30, 0.62, up)), oval, smoothstep(0.68, 0.98, up));
        vec2 o = d / max(length(d), 0.5);
        float w = smoothstep(0.0, 0.12, up) * smoothstep(13.0, 1.0, off) * smoothstep(-1.5, 0.3, off), s = cos(off * 1.25 - 2.6 * t);
        g += o * 0.17 * w * s;
        crest += 0.34 * w * smoothstep(0.60, 1.0, s) + 0.55 * smoothstep(0.0, 0.12, up) * (1.0 - smoothstep(0.2, 1.1, abs(off)));
        float back = -dot(d, way) - 5.0, side = abs(dot(d, vec2(-way.y, way.x)));
        float arm = side - 6.0 - 0.36 * back, v = go * smoothstep(0.0, 5.0, back) * smoothstep(38.0, 6.0, back);
        float a_ = v * (0.55 + 0.45 * cos(back * 0.8 + 1.5 * side + 2.6 * t)) * exp(-arm * arm * 0.16), in_ = v * smoothstep(0.0, -3.0, arm) * (0.5 + 0.5 * cos(back * 0.95 + 2.6 * t));
        g += vec2(-way.y, way.x) * sign(dot(d, vec2(-way.y, way.x))) * 0.30 * a_ - way * 0.14 * in_;
        crest += 0.42 * a_ + 0.16 * in_;
    }
    float foam = 0.0;
    for (int k = 0; k < uStir.z; k++) {   // under a pipe: churned, and rings without end
        vec2 d = (p - uSpill[k].xy) * vec2(1.0, 1.5);
        float r = length(d);
        if (r > 34.0)
            continue;
        float s = cos(r * 1.1 - 7.0 * t + 2.0 * noise2(p / 4.0)), w = smoothstep(30.0, 4.0, r);
        g += d / max(r, 0.5) * 0.20 * w * s;
        crest += 0.30 * w * w * smoothstep(0.6, 1.0, s);
        // (it churns where it lands, and is carried out from there in threads that break up)
        vec2 o = d / max(r, 0.5);
        float way_ = atan(d.y, d.x), run = streaks(p, normalize(o + vec2(0.0, 0.6)), 5.0, 0.55, t * 0.8);
        float boil = noise2(p / 1.5 + vec2(0.0, -5.0) * t) * 0.6 + 0.4 * noise2(p / 2.6 + 9.0 + vec2(2.5, -3.0) * t);
        foam = max(foam, smoothstep(0.42, 0.80, boil * smoothstep(11.0, 2.0, r) + 0.35 * smoothstep(4.5, 0.5, r)));
        float out_ = fract(r / 13.0 - 0.55 * t + 0.25 * sin(3.0 * way_)), carried = smoothstep(28.0, 8.0, r) * smoothstep(2.0, 7.0, r);
        foam = max(foam, 0.50 * carried * smoothstep(0.58, 0.85, run) * (0.5 + 0.5 * out_));
        g += o * 0.16 * (run - 0.5) * carried;
    }
    n = normalize(vec3(-g.x * 1.6, 1.0, -g.y * 1.6));
    vec4 here = texture(uFlow, p / 1024.0), bent = texture(uFlow, (p + 9.0 * g) / 1024.0);
    float deep = (1.0 - here.g) * 32.0;      // px below the line
    float wall = mix(here.r, bent.r, step(0.99, bent.a) * smoothstep(0.5, 3.0, deep));
    vec3 col = vec3(0.170, 0.116, 0.120) * (1.0 + 1.8 * (g.x + g.y));
    col += vec3(0.66, 0.84, 0.82) * max(wall - 0.065, 0.0) * step(0.004, here.g) * (1.0 - smoothstep(4.0, 24.0, deep));
    // Scum that gathers by the banks, and parts where something moves it.
    float scum = smoothstep(0.50, 0.66, 0.55 * noise2(p / 26.0 + 0.02 * t + 3.0 * g) + 0.30 * noise2(p / 7.0 - 0.03 * t + 4.0 * g) + 0.15 * noise2(p / 2.2) + 0.16 * smoothstep(0.55, 1.0, here.b) - 0.25 * min(crest, 1.0));
    col = mix(col, vec3(0.105, 0.128, 0.048) * (0.45 + 1.0 * noise2(p / 1.7 + 3.0)), 0.70 * scum);
    // A little of what is over it: pale, in long soft patches, more of it far off.
    vec3 V = normalize(uEye - vWorld);
    float sheen = smoothstep(0.42, 0.80, noise2(vec2(p.x / 34.0 + 2.0 * g.x, p.y / 11.0 + 5.0 * g.y) + vec2(0.03, 0.02) * t));
    col += vec3(0.046, 0.062, 0.065) * (0.25 + 0.75 * sheen) * (0.35 + 1.5 * pow(1.0 - max(dot(n, V), 0.0), 2.0));
    // The line: all but straight; the water slops along the wall, to one side and back.
    float at_ = p.x + 3.0 * noise2(vec2(p.x / 9.0, 0.12 * t));
    float slop = 5.5 * sin(0.85 * t + 1.3 * noise2(vec2(at_ / 70.0, 3.0)) * 6.28) + 1.6 * sin(1.9 * t + at_ / 37.0);   // (px along it)
    float lap = 0.75 + 0.22 * sin((at_ + slop) * 0.16) + 0.16 * sin(0.85 * t + 1.6);
    float by_wall = step(0.004, here.g) * step(deep, 7.0);
    float glint = smoothstep(0.30, 0.66, 0.65 * noise2(vec2((at_ + slop) / 9.0, 5.0)) + 0.35 * noise2(vec2((at_ + 1.5 * slop) / 3.1, 9.0)));
    float lip = by_wall * (1.0 - smoothstep(0.35, 1.05, abs(deep - 0.3 - lap))) * (0.22 + 0.78 * glint);
    float second = by_wall * (1.0 - smoothstep(0.3, 0.9, abs(deep - 3.0 - 0.5 * lap))) * 0.7 * smoothstep(0.52, 0.78, noise2(vec2((at_ - 0.8 * slop) / 8.0, 7.0)));
    col = mix(col, vec3(0.40, 0.46, 0.44), 0.52 * lip + 0.20 * second);
    bright = clamp(crest, 0.0, 1.0) * 0.55;
    col += vec3(0.150, 0.165, 0.160) * clamp(crest, 0.0, 1.2);
    col = mix(col, vec3(0.62, 0.68, 0.66), 0.85 * foam);
    return col;
}

// A landscape's surface at its real size. Its picture is right where the
// ground is level or upright, as the original saw it; on a slope away from
// that or to the side it would be drawn out. There the map's own plain
// ground or rock is laid on it instead (scene3d_terrain.h), rock
// where it is steep, on the console's pixels, with a ragged edge. (On a side
// face they are wider: it is seen from along it.)
uniform usampler2D uPlain;
vec4 plainAt(int which, vec2 p)
{
    ivec2 t = ivec2(floor(mod(p, 128.0) / 8.0));
    uint e = texelFetch(uPlain, ivec2(t.x & 15, (which - 1) * 16 + (t.y & 15)), 0).r;
    vec2 uv = mod(p, 8.0);
    if ((e & 0x40000000u) != 0u)
        uv.x = 8.0 - uv.x;
    if ((e & 0x80000000u) != 0u)
        uv.y = 8.0 - uv.y;
    return tileTexel(e & 0x7FFFFu, uv);
}
// Rock in lumps, each from somewhere else of its piece: laid out evenly, a
// small piece shows as a woven pattern. They meet in a ragged line, on whole
// pixels.
vec2 lumps(vec2 p)
{
    vec2 q = floor(p), r = q + 7.0 * vec2(noise2(q / 5.0), noise2(q / 5.0 + 31.0)) + 2.5 * hash2(q), i = floor(r / vec2(22.0, 30.0)), at = i;
    float near = 1e9;
    for (int k = 0; k < 9; k++) {
        vec2 o = i + vec2(k % 3 - 1, k / 3 - 1);
        vec2 d = (o + 0.15 + 0.7 * vec2(hash2(o), hash2(o + 57.0))) * vec2(22.0, 30.0) - r;
        if (dot(d, d) < near) {
            near = dot(d, d);
            at = o;
        }
    }
    return p + floor(128.0 * vec2(hash2(at + 13.0), hash2(at + 91.0)));
}
vec4 landAt(vec3 n)
{
    float w = max(n.y + n.z, 0.05), hx = -n.x / w, hy = -n.z / w;   // its rise across the picture and down it
    float a = 1.0 + 2.0 * hx * hx, b = hx * (1.0 + 2.0 * hy), c = hy * hy + (1.0 + hy) * (1.0 + hy);
    float drawn = sqrt(0.5 * (a + c) + sqrt(0.25 * (a - c) * (a - c) + b * b));   // times as long
    vec3 p = floor(vWorld);
    float ragged = 0.6 * noise2((p.xz + vec2(p.y, -p.y)) / 6.0) + 0.4 * hash2(p.xz + p.y * 7.0);
    if (drawn < 1.45 + 0.4 * ragged)
        return vec4(0.0);
    int own = vCell & 31, rock = vCell >> 5;
    bool steep = n.y < 0.56 + 0.16 * ragged;
    if (steep && rock != 0)
        own = rock;
    if (own == 0)
        return vec4(0.0);
    vec2 on = !steep ? vWorld.xz : abs(n.x) > abs(n.z) ? vec2(vWorld.z * 0.6, -vWorld.y) : vec2(vWorld.x, -vWorld.y);
    return plainAt(own, own == rock ? lumps(on) : on);
}
#endif

// The lamps, torches and fires near: where, their color, how far they
// reach. What stands between one and p is found going along the way over
// the map as seen from above (uTop: how high it is); people: pastThem. A
// flame is no point: a shadow is sharp by what throws it, then ever softer.
uniform int uLamps;
uniform float uDepths;           // it hangs over a shaft: dark down there, and mist
uniform float uSewer;            // a sewer: its water, its dirt (sewerWater)
uniform vec3 uLampPos[12], uLampCol[12], uLampEtc[12];
uniform vec3 uLampDir[12];       // the way one shines (0: all ways)
uniform vec4 uWood;              // a dark wood round the place: its leaves' color; how much of it
uniform vec3 uRoom;              // how much darker the rest is, the dark art's power, amount
uniform vec3 uVoid;              // what is no place at all, in the art
uniform vec3 uTint;              // the place's
uniform vec4 uWindow;            // a stage: the window that lights it and the floor below it, map px; x 0: none
uniform float uSun;              // how bright it is
uniform vec4 uYard;              // the ground before something tall at night: its middle, its far edge, how much; time
uniform float uWarm;             // cold stone takes a fire's color, this much
#if !defined(WORLD_MAP) && !defined(MODEL)
// The storeys below, far down: roofs of their own height each, the gaps between.
float storey(vec2 m)
{
    if (uRock.y > 0.5)   // a cave's: shelves and knobs of rock
        return 168.0 - 120.0 * smoothstep(0.30, 0.78, 0.68 * noise2(m / 52.0 + 9.0) + 0.32 * noise2(m / 15.0 + 2.0));
    vec2 c = floor(m / vec2(46.0, 38.0)), f = m - c * vec2(46.0, 38.0);
    float h = hash2(c + 5.0), yard = step(0.34, h);
    float low = mix(190.0, 74.0 + 70.0 * fract(h * 7.3), yard);
    // (battlements along its south edge)
    return low - 5.0 * yard * step(33.0, f.y) * step(4.0, mod(f.x, 8.0));
}
// What is seen past a room's edge: the sight line goes on down from p, to the
// masonry the room stands on or into the mist between. a: how much there is.
// (a room that is shut just now stands on nothing)
float standsAt(vec2 m)
{
    return texture(uFlow, m / 1024.0).r * (uAround.w > 0.7 ? step(0.5, texture(uRooms, m / 1024.0).r) : 1.0);
}
vec4 belowAt(vec3 p, bool shut)
{
    vec3 d = normalize(p - uEye);
    if (shut)   // (its steps too: what is seen through them at the floor)
        p += d * max(p.y, 0.0) / max(-d.y, 0.1);
    vec2 by = texture(uFlow, vec2(p.x, p.z - p.y) / 1024.0).gb;
    bool in_rock = by.x < 0.5 && !shut;
    if (in_rock && (uRock.y < 0.5 || p.y > uDeep.x - 0.5))   // (the art's own black)
        return vec4(0.0);
    vec3 dark = uMasonry * 0.10 + uHaze * 0.10, c = dark;
    float far_ = 96.0, step_ = 1.5, t = 0.0, hit = -1.0;
    for (int k = 0; k < 40; k++) {
        t += step_;
        step_ *= 1.055;
        vec3 q = p + d * t;
        if (p.y - q.y > far_)
            break;
        bool solid = standsAt(vec2(q.x, q.z - p.y)) > 0.5;
        if (solid && (!in_rock || k > 9)) {
            hit = t;
            break;
        }
    }
    float mist = 0.55 * noise2((p.xz + d.xz * 150.0) / 46.0 + vec2(0.10, 0.03) * uSky.y) + 0.45 * noise2((p.xz + d.xz * 110.0) / 19.0 - vec2(0.07, 0.05) * uSky.y);
    vec3 stone = mix(uMasonry, vec3(dot(uMasonry, vec3(0.3, 0.55, 0.15))), 0.25);
    if (hit < 0.0 && uStone.z < 0.5) {   // no wall near: on down to the roofs below
        float u = 62.0 / max(-d.y, 0.2), was = u;
        vec3 q = p;
        for (int k = 0; k < 44; k++) {
            q = p + d * u;
            if (p.y - q.y > storey(vec2(q.x, q.z - p.y)))
                break;
            was = u;
            u += 4.0;
        }
        for (int k = 0; k < 4; k++) {
            float mid = 0.5 * (was + u);
            q = p + d * mid;
            if (p.y - q.y > storey(vec2(q.x, q.z - p.y)))
                u = mid;
            else
                was = mid;
        }
        q = p + d * u;
        float deep = p.y - q.y;
        vec2 m = vec2(q.x, q.z - p.y);
        bool top = deep - storey(m) < 1.6 + 1.2 * step(0.0, 1.0);
        vec2 w = floor(top ? m : vec2(m.x, deep));
        float v = top ? 0.95 + 0.35 * (hash2(floor(m / vec2(7.0, 5.0))) - 0.5) : 0.46 * mix(0.6, 1.0, min(min(mod(w.x + 8.0 * mod(floor(w.y / 7.0), 2.0), 16.0), 1.0), min(mod(w.y, 7.0), 1.0)));
        if (uRock.y > 0.5) {
            vec2 e_ = vec2(3.0, 0.0);
            vec2 sl = vec2(storey(m + e_) - storey(m - e_), storey(m + e_.yx) - storey(m - e_.yx)) / 6.0;
            v = (0.55 + 0.75 * clamp(0.5 - 0.35 * sl.x - 0.45 * sl.y, 0.0, 1.0)) * (0.80 + 0.40 * hash2(floor(m / 2.0)));
        }
        vec3 s = stone * 1.5 * v * (0.55 + 0.6 * uKey) * uTint;
        c = mix(s * 0.75, dark + uHaze * 0.25, smoothstep(58.0, 178.0, deep));
    }
    c = mix(c, uHaze * 0.62 + 0.02, 0.62 * smoothstep(0.36, 0.82, mist));
    if (hit > 0.0) {
        for (int k = 0; k < 4 && !in_rock; k++) {   // (closer)
            step_ *= 0.5;
            vec3 q = p + d * (hit - step_);
            if (standsAt(vec2(q.x, q.z - p.y)) > 0.5)
                hit -= step_;
        }
        vec3 q = p + d * hit;
        vec2 m = vec2(q.x, q.z - p.y), e = vec2(1.5, 0.0);
        float ex = standsAt(m - e) - standsAt(m + e);
        float ez = standsAt(m - e.yx) - standsAt(m + e.yx);
        bool side = abs(ex) > abs(ez) * 1.3;
        float deep = p.y - q.y, along = side ? q.z : q.x;
        vec3 n = side ? vec3(sign(ex), 0.0, 0.0) : vec3(0.0, 0.0, 1.0);
        vec2 w = floor(vec2(along, deep));
        // Hewn blocks; a course that stands out at the top; piers, and arches between them.
        float row = floor(w.y / 9.0), wide = 17.0 + 4.0 * hash2(vec2(row, 3.0));
        float x = w.x + 9.0 * mod(row, 2.0) + 5.0 * hash2(vec2(row, 8.0)), own = hash2(vec2(floor(x / wide), row) + 0.5);
        float joint = min(min(mod(x, wide), 1.0), min(mod(w.y, 9.0), 1.0));
        float edge = max(1.0 - step(1.0, mod(x - 1.0, wide)), 1.0 - step(1.0, mod(w.y - 1.0, 9.0)));
        float v = (0.72 + 0.42 * own) * (0.86 + 0.28 * hash2(w + 3.7)) * mix(0.42, 1.0, joint) * (1.0 + 0.22 * edge);
        float bay = mod(along + 31.0, 84.0) - 42.0, arch = 25.0 - bay * bay / 30.0;
        float in_ = step(abs(bay), 27.0) * step(0.0, deep - 52.0 + arch), rim = step(abs(bay), 31.0) * step(0.0, deep - 47.0 + arch) * (1.0 - in_);
        if (deep < 6.0)
            v = (deep < 1.0 ? 1.35 : deep > 5.0 ? 0.40 : 1.12) * (0.92 + 0.16 * hash2(floor(w / vec2(23.0, 99.0))));
        v *= mix(1.0, 0.24, in_) * (1.0 + 0.30 * rim);
        if (uRock.y > 0.5) {   // grown, not built: ledges, clefts
            float lay = deep + 9.0 * noise2(vec2(along / 27.0, deep / 40.0)), cleft = noise2(vec2(along / 7.0, deep / 34.0) + 4.0);
            v = (0.50 + 0.75 * fract(lay / 13.0)) * mix(0.35, 1.1, smoothstep(0.28, 0.50, cleft)) * (0.84 + 0.32 * hash2(w + 3.7));
            if (in_rock) {   // (a steep place nothing was drawn on)
                vec2 m_ = vec2(p.x, p.z - p.y);
                v = (0.35 + 0.95 * fract((m_.y + 9.0 * noise2(m_ / 21.0)) / 12.0)) * (0.45 + 1.0 * noise2(m_ / vec2(6.0, 11.0))) * (0.84 + 0.32 * hash2(floor(m_)));
            }
        }
        v *= 0.84 + 0.32 * noise2(vec2(along / 13.0, deep / 31.0));   // (damp runs down it)
        vec3 s = stone * 2.1 * v * (0.62 + 0.38 * max(dot(n, normalize(vec3(0.45, 0.2, 0.9))), 0.0));
        s = mix(s, s * vec3(0.72, 1.08, 0.66), 0.7 * smoothstep(0.52, 0.72, noise2(vec2(along, deep) / 11.0)) * smoothstep(4.0, 16.0, deep) * (0.35 + 0.65 * uStone.z));
        vec3 lamps = vec3(0.0);
        for (int k = 0; k < 12; k++) {
            if (k >= uLamps)
                break;
            vec3 to = uLampPos[k] - q;
            float r = length(to), f = max(1.0 - r / (1.25 * uLampEtc[k].x), 0.0);
            lamps += uLampCol[k] * f * f * (0.25 + 0.75 * max(dot(n, to / r), 0.0));
        }
        float gone = exp(-deep / 46.0);
        c = mix(c, s * (0.62 * (1.0 - uRoom.x) * uTint + 1.1 * lamps * uRoom.z), gone);
    }
    vec2 in2 = min(vec2(p.x, p.z - p.y), uMapSize - vec2(p.x, p.z - p.y));
    float top_ = p.z - p.y - (uArea.z > 0.0 ? uArea.y : 0.0);   // (it ends in the dark there, not in a line)
    return vec4(c, max(smoothstep(0.02, 0.5, by.y), in_rock ? 1.0 : 0.72) * smoothstep(0.0, 46.0, min(in2.x, in2.y)) * (in_rock || hit > 0.0 ? 1.0 : smoothstep(2.0, 130.0, top_)));
}
// Of a room's floor, and not of the dark rock about it?
bool indoors()
{
    vec3 m = max(max(tileTexel(vTile, vec2(1.5, 1.5)).rgb, tileTexel(vTile, vec2(5.5, 2.5)).rgb), max(tileTexel(vTile, vec2(2.5, 5.5)).rgb, tileTexel(vTile, vec2(6.5, 6.5)).rgb));
    return dot(max(m, tileTexel(vTile, floor(vUV) + 0.5).rgb), vec3(0.3, 0.55, 0.15)) > 0.085;
}
// Running sand: everywhere a little, towards the nearest place it sinks at,
// quicker the nearer. Grains and small waves go along with it, in two copies
// that start over in turn. n, col: turned; the result: how much light comes
// up between the grains.
float grains(vec2 q)
{
    return 0.45 * noise2(q / 2.2) + 0.35 * noise2(q / 5.5 + 7.0) + 0.20 * noise2(q / 14.0 + 3.0);
}
float sandAt(vec3 p, float is, inout vec3 n, inout vec3 col)
{
    vec2 m = vec2(p.x, p.z - p.y), run = vec2(1.6, 0.9) * (0.5 + noise2(m / 60.0)), slope = vec2(0.0);
    float t = uSky.y, pit = 0.0, waves = 0.0, most = 0.0;
    for (int k = 0; k < uSinks && k < 6; k++) {
        vec2 d = m - uSink[k].xy;
        d.y *= 1.12;
        float R = uSink[k].z, r_ = max(length(d), 0.5), by = exp(-max(r_ - 0.5 * R, 0.0) / (1.1 * R));
        vec2 o = d / r_;
        run += by * 15.0 * (-o + 0.55 * vec2(-o.y, o.x)) * smoothstep(0.0, 5.0, r_) * (1.0 + 0.8 * R / (r_ + 0.5 * R));
        float in_ = smoothstep(1.25 * R, 0.0, r_);
        slope += o * 0.95 * in_ * smoothstep(0.0, 0.22 * R, r_);   // a funnel, its sides towards the middle
        pit = max(pit, in_);
        // ridges that slide in, turning a little
        float ph = 5.2 * log(r_ / R + 0.22) * 2.6 + atan(d.y, d.x) * 2.0 + 2.4 * noise2(m / 13.0 + 5.0) + 2.1 * t;
        slope += o * 0.34 * by * cos(ph) * smoothstep(3.0, 12.0, r_);
        waves += by * sin(ph);
        most = max(most, by);
    }
    float far_ = 1.0 - most, ph = 0.42 * m.y + 0.10 * m.x + 5.0 * noise2(m / 31.0) - 0.55 * t;   // (and out there low dunes creep)
    slope.y += 0.17 * far_ * cos(ph);
    waves += 0.7 * far_ * sin(ph);
    float h = 0.0;
    vec2 g = vec2(0.0);
    for (int k = 0; k < 2; k++) {
        float f = fract(0.42 * t + 0.5 * float(k)), w = 1.0 - abs(2.0 * f - 1.0);
        vec2 q = floor((m - run * (f - 0.5) / 0.42) * 2.0) / 2.0 + 37.0 * float(k);
        float here = grains(q);
        h += w * here;
        g += w * vec2(grains(q + vec2(1.0, 0.0)) - here, grains(q + vec2(0.0, 1.0)) - here);
    }
    n = normalize(mix(n, vec3(-slope.x * -1.0 - 1.5 * g.x, 1.0, slope.y - 1.5 * g.y) * vec3(-1.0, 1.0, -1.0), is));
    vec3 sand = uSand.rgb * mix(1.0, 0.56, smoothstep(0.15, 0.95, pit)) * (0.74 + 0.46 * h + 0.07 * waves);
    sand = mix(sand, sand * vec3(1.10, 0.98, 0.80), noise2(m / 45.0 + 11.0));
    col = mix(col, mix(sand, col, 0.22 * (1.0 - pit)), is);
    return is * smoothstep(0.72, 1.0, pit) * (0.35 + 0.9 * smoothstep(0.50, 0.72, h));
}
// Bare rock: what breaks up its repeated picture. Lumps and hollows over many
// tiles, seams of other stone, layers up its faces, damp places (the result).
float rough(vec3 p, inout vec3 n, inout vec3 col, out vec3 shines)
{
    float up = smoothstep(0.45, 0.75, n.y), amt = uRock.x;
    amt *= 1.0 - (uRock.z > 0.5 ? 1.0 : 0.55) * smoothstep(0.0, 0.05, col.g - max(col.r, col.b));   // (not the grass on it)
    vec3 c = floor(p) + 0.5;
    vec2 u = mix(vec2(c.x + 0.7 * c.z, 1.5 * c.y + 0.25 * c.x), c.xz, step(0.6, n.y));
    float big = noise2(u / 71.0 + 5.0), mid = noise2(u / 23.0 + 1.0), fine = noise2(u / 7.0);
    vec2 e = vec2(2.5, 0.0);
    vec2 g = 5.0 * vec2(noise2((u + e) / 23.0 + 1.0) - noise2((u - e) / 23.0 + 1.0), noise2((u + e.yx) / 23.0 + 1.0) - noise2((u - e.yx) / 23.0 + 1.0)) +
             1.5 * vec2(noise2((u + e) / 7.0) - noise2((u - e) / 7.0), noise2((u + e.yx) / 7.0) - noise2((u - e.yx) / 7.0));
    n = normalize(n - 0.75 * amt * mix(vec3(g.x, g.y, 0.0), vec3(g.x, 0.0, g.y), up));
    col *= 1.0 + amt * (0.62 * (big - 0.5) + 0.50 * (mid - 0.5) + 0.16 * (fine - 0.5));
    col *= mix(vec3(1.0), mix(vec3(1.12, 0.98, 0.84), vec3(0.84, 0.98, 1.14), smoothstep(0.35, 0.65, noise2(u / 97.0 + 50.0))), 0.75 * amt);
    float lay = c.y + 7.0 * noise2(vec2(c.x + c.z, 9.0) / 31.0) + 2.0 * fine, which = floor(lay / 11.0);
    col *= 1.0 - amt * (1.0 - up) * (0.16 * (hash2(vec2(which, 7.0)) - 0.3) + 0.24 * step(fract(lay / 11.0), 0.10));
    float crack = abs(0.65 * noise2(u / 19.0 + 40.0) + 0.35 * noise2(u / 5.0 + 3.0) - 0.5);
    col *= 1.0 - 0.45 * amt * smoothstep(0.52, 0.66, noise2(u / 83.0 + 60.0)) * step(crack, 0.011);
    float damp = uRock.y * smoothstep(0.52, 0.68, noise2(u / 47.0 + 30.0));
    col *= 1.0 - 0.22 * damp;
    // A seam with bits in it that catch the light as one goes by.
    float seam = uRock.y * step(abs(noise2(u / 61.0 + 77.0) - 0.5), 0.022) * smoothstep(0.5, 0.6, noise2(u / 120.0 + 12.0));
    float bit_ = hash2(u + 0.5), turn = sin(40.0 * bit_ + 0.10 * (uEye.x + uEye.z) + 0.8 * uSky.y);
    col += seam * amt * step(0.90, bit_) * vec3(0.50, 0.62, 0.66) * (0.25 + 0.75 * max(turn, 0.0));
    // Down in the depths the brown stone gives way to black glass.
    float obs = uRock.y * smoothstep(45.0, 110.0, uDeep.y - uDeep.x) * (1.0 - smoothstep(0.10, 0.34, (c.y + 22.0 * (big - 0.5) - uDeep.x) / max(uDeep.y - uDeep.x, 1.0)));
    col = mix(col, vec3(dot(col, vec3(0.3, 0.55, 0.15))) * vec3(0.66, 0.68, 0.88), 0.72 * obs * amt);
    damp = max(damp, 0.8 * obs);
    // Moss that glows, in cushions at the foot of the walls and up them.
    float where_ = smoothstep(0.62, 0.72, 0.72 * noise2(u / 33.0 + 91.0) + 0.28 * noise2(u / 6.0 + 15.0)) * mix(1.0, 0.25, up);
    float dot_ = step(0.74, hash2(u + 9.0)) * (0.35 + 0.65 * hash2(u + 2.0));
    shines = uRock.y * where_ * uMoss * (0.10 + 0.55 * dot_) * (0.82 + 0.18 * sin(0.8 * uSky.y + p.x / 19.0));
    col = mix(col, col * 0.6 + 0.10 * uMoss, 0.6 * uRock.y * where_);
    return 0.25 + 0.75 * damp;
}
// Whether the stone is gone at map pixel f: whole shards where a floor is
// broken, and the odd corner of a flag elsewhere.
bool gone(vec2 f)
{
    vec2 flag = floor(f / 16.0), in_ = f - 16.0 * flag;
    float own = hash2(flag + 51.0);
    if (own > 0.935) {   // a piece out of its edge, none like the other
        vec2 c = in_ - 16.0 * vec2(fract(own * 53.0), step(0.5, fract(own * 91.0)));
        float way = atan(c.y, c.x);
        if (length(c) < 2.2 + 2.6 * fract(own * 197.0) + 1.3 * sin(way * 2.0 + own * 900.0) + 0.9 * sin(way * 5.0 + own * 300.0))
            return true;
    }
    for (int k = 0; k < uWorn; k++) {
        if (uWearHow[k].x != 2.0)
            continue;
        vec2 to = f - uWear[k].xy;
        float d = length(to * vec2(1.0, 1.35)) / uWear[k].z;
        if (d > 1.5)
            continue;
        vec2 w = f + 7.0 * vec2(noise2(f / 7.0 + 3.0), noise2(f / 7.0 + 31.0)) - 3.5;
        if (hash2(floor(w / vec2(9.0, 7.0)) + 13.0 * uWearHow[k].y) > 0.25 + 0.62 * d)
            return true;
    }
    return false;
}
// Water that has got in: how deep it stands at map point m, 0-1 (the shore 0).
float flood(vec2 m)
{
    float deep = 0.0;
    for (int k = 0; k < uWorn; k++)
        if (uWearHow[k].x == 1.0)
            deep = max(deep, 1.0 - length((m - uWear[k].xy) * vec2(1.0, 1.5)) / uWear[k].z - 0.55 * (noise2(m / 29.0 + 8.0) - 0.5) - 0.22 * (noise2(m / 9.0) - 0.5));
    return clamp(deep * 2.2, 0.0, 1.0);
}
// Plaster and stone off a wall: 0 whole, 1 off it, 2 its lit lower lip, 3 the shade under its upper.
int spalled(vec2 f)
{
    #define OFF(q) (0.62 * noise2((q) / 13.0 + 70.0) + 0.38 * noise2((q) / 4.5 + 9.0) + 0.30 * noise2((q) / 61.0 + 4.0) > 0.955)
    if (OFF(f))
        return !OFF(f - vec2(0.0, 1.0)) ? 3 : 1;
    return OFF(f - vec2(0.0, 1.0)) ? 2 : 0;
    #undef OFF
}
// Metal at p: plates, no two quite the same gray, brushed one way or the
// other, scratched; oil trodden about on a floor, rust run down a wall from
// its bolts and seams. The result: how polished it is there.
float plated(vec3 p, bool floor_, bool south, inout vec3 n, inout vec3 col)
{
    float top = max(col.r, max(col.g, col.b)), low = min(col.r, min(col.g, col.b));
    float gray = (1.0 - smoothstep(0.30, 0.62, (top - low) / max(top, 0.02))) * smoothstep(0.02, 0.07, top) * (1.0 - smoothstep(0.72, 0.9, top)) * uMetal.x;   // (not its lamps and signs)
    vec2 f = floor_ ? vec2(p.x, p.z - p.y) : vec2(south ? p.x : p.z + 300.0, 512.0 - p.y), q = floor(f) + 0.5, plate = floor(q / 16.0);
    float own = hash2(plate + 3.7), way = step(0.5, hash2(plate + 11.0));
    float brush = noise2(way > 0.5 ? q * vec2(0.09, 1.0) + 40.0 * own : q * vec2(1.0, 0.09) + 40.0 * own) - 0.5;
    col *= 1.0 + gray * (0.13 * (own - 0.5) + 0.16 * brush);
    vec2 d = q - 23.0 * vec2(noise2(plate * 0.7 + 2.0), 0.0);   // a few scratches, bright along one side
    float s = d.x * (hash2(floor(q / 64.0)) * 2.4 - 1.2) + d.y, cut = step(abs(mod(s, 61.0) - 30.0), 0.7) * step(0.60, noise2(q / 21.0 + 31.0));
    col += gray * cut * 0.035;
    float shine = (0.55 + 0.5 * own + 0.5 * brush) * gray;
    if (floor_) {
        float oil = smoothstep(0.62, 0.74, 0.7 * noise2(q / 33.0 + 8.0) + 0.3 * noise2(q / 9.0 + 2.0));
        col *= 1.0 - 0.45 * oil * uMetal.x * smoothstep(0.0, 0.1, uMetal.y);
        n = normalize(n + vec3(0.05 * brush, 0.0, 0.05 * brush));
        shine += 0.5 * oil * uMetal.x;
    }
    if (uMetal.y > 0.0) {
        float red = 0.0;
        if (floor_)
            red = smoothstep(0.60, 0.78, 0.6 * noise2(q / 27.0 + 50.0) + 0.4 * noise2(q / 5.0 + 13.0)) * 0.7;
        else
            for (int k = 0; k < 2; k++) {
                float w = k == 0 ? 7.0 : 11.0, c = floor(f.x / w), h = hash2(vec2(c, 5.0 + float(k)));
                float from = 16.0 * floor(f.y / 32.0 + h) * 2.0 - 32.0 * h + 9.0 * hash2(vec2(c, floor(f.y / 32.0 + h))), run = f.y - from, len = 8.0 + 26.0 * hash2(vec2(c, 9.0 + floor(f.y / 32.0 + h)));
                float side = abs(q.x - (c + 0.5) * w + 1.5 * (noise2(vec2(c, q.y / 9.0)) - 0.5));
                red = max(red, step(0.62, hash2(vec2(c + 0.5, floor(f.y / 32.0 + h)))) * step(0.0, run) * (1.0 - smoothstep(0.1, 1.0, run / len)) * (1.0 - smoothstep(0.5, 1.9, side)));
            }
        red *= uMetal.y * smoothstep(0.0, 0.35, gray);
        col = mix(col, (0.35 + 0.8 * dot(col, vec3(0.33))) * vec3(0.52, 0.24, 0.10) * (0.8 + 0.4 * hash2(q)), 0.75 * red);
        shine *= 1.0 - red;
    }
    return shine;
}
// A floor of hewn stone at p: its relief off its own picture, flags that don't
// quite lie level, wear. n: turned; the result: how polished it is there.
float hewn(vec3 p, inout vec3 n, inout vec3 col)
{
    vec2 px = floor(vUV) + 0.5;
    float fx = dFdx(vUV.x) * dFdx(vWorld.x) + dFdy(vUV.x) * dFdy(vWorld.x) < 0.0 ? -1.0 : 1.0;
    float fz = dFdx(vUV.y) * dFdx(vWorld.z) + dFdy(vUV.y) * dFdy(vWorld.z) < 0.0 ? -1.0 : 1.0;
    vec4 l_ = tileTexel(vTile, clamp(px - vec2(fx, 0.0), 0.5, 7.5)), r_ = tileTexel(vTile, clamp(px + vec2(fx, 0.0), 0.5, 7.5));
    vec4 u_ = tileTexel(vTile, clamp(px - vec2(0.0, fz), 0.5, 7.5)), d_ = tileTexel(vTile, clamp(px + vec2(0.0, fz), 0.5, 7.5));
    vec2 bump = vec2(0.0);
    if (min(l_.a, r_.a) > 0.5)
        bump.x = clamp(dot(r_.rgb - l_.rgb, vec3(0.6, 1.0, 0.4)), -0.5, 0.5);
    if (min(u_.a, d_.a) > 0.5)
        bump.y = clamp(dot(d_.rgb - u_.rgb, vec3(0.6, 1.0, 0.4)), -0.5, 0.5);
    vec2 at = vec2(p.x, p.z - p.y), flag = floor(at / 16.0);
    vec2 lean = vec2(hash2(flag + 0.3), hash2(flag + 7.9)) - 0.5;
    n = normalize(vec3((-0.85 * bump + 0.20 * lean * (uStone.y > 0.5 ? smoothstep(0.90, 0.96, dot(normalize(col + 0.004), normalize(uMasonry + 0.004))) : 1.0)) * uStone.x, 1.0).xzy);
    float bare = uStone.y > 0.5 ? smoothstep(0.90, 0.96, dot(normalize(col + 0.004), normalize(uMasonry + 0.004))) : 1.0;
    float own = hash2(flag + 21.0), soil = 0.6 * noise2(at / 41.0 + 2.0) + 0.4 * noise2(at / 13.0 + 5.0);
    col *= 1.0 + uStone.x * (0.06 + 0.24 * (own - 0.5) * bare + 0.42 * (soil - 0.5));
    col = mix(col, col * vec3(1.10, 1.0, 0.84), bare * uStone.x * smoothstep(0.55, 0.8, noise2(at / 57.0 + 17.0)) * 0.8);
    // Cracks, in a few places, on the picture's own pixels.
    vec2 f = floor(at) + 0.5;
    float crack = abs(0.65 * noise2(f / 15.0 + 40.0) + 0.35 * noise2(f / 5.0 + 3.0) - 0.5);
    float where_ = smoothstep(0.60, 0.72, noise2(f / 70.0 + 60.0)) * step(0.85, uStone.x) * bare;   // (stone, not a carpet)
    bool there = indoors();   // (not the rock about a room)
    where_ *= there ? 1.0 : 0.0;
    col *= 1.0 - 0.55 * where_ * step(crack, 0.014);
    float shine = 1.0;
    if (uStone.x > 0.85 && bare > 0.5 && there) {
        if (gone(f)) {   // what lies under it: earth and grit, in the shade of the edge it has sunk below
            float grit = hash2(floor(f / 2.0) + 5.0), up = gone(f - vec2(0.0, 1.0)) ? gone(f - vec2(0.0, 2.0)) ? 1.0 : 0.62 : 0.34;
            float side = gone(f - vec2(1.0, 0.0)) ? 1.0 : 0.6;
            vec3 under = mix(uMasonry, vec3(0.30, 0.25, 0.19), 0.45) * (0.42 + 0.34 * grit);
            col = (grit > 0.86 ? uMasonry * 0.95 : under) * up * side;   // (and bits of it)
            n = normalize(vec3(0.5 * (grit - 0.5), 1.0, 0.0));
            shine = 0.0;
        } else if (gone(f - vec2(0.0, 1.0)) || gone(f - vec2(1.0, 0.0)))
            col = min(col * 1.35 + 0.02, vec3(1.0));   // its lip catches the light
    }
    for (int k = 0; k < uWorn; k++) {   // dried blood: where it lay, drops about it, and the way it went
        if (uWearHow[k].x != 3.0 || !there)
            continue;
        float seed = uWearHow[k].y, way = 6.2832 * seed;
        vec2 to = f - uWear[k].xy, dir = vec2(cos(way), sin(way));
        float R = uWear[k].z, d = length(to * vec2(1.0, 1.25));
        if (d > 5.0 * R)
            continue;
        float wob = 0.75 * (noise2(f / 6.0 + 90.0 * seed) - 0.5) + 0.35 * (noise2(f / 2.5 + 7.0) - 0.5);
        float pool_ = 1.0 - smoothstep(0.78, 0.86, d / R + wob);
        float l = dot(to, dir), q = abs(dot(to, vec2(-dir.y, dir.x)) + 5.0 * (noise2(vec2(l / 17.0, 3.0)) - 0.5));
        float drag = step(0.0, l) * (1.0 - smoothstep(2.0 * R, 3.6 * R, l)) * (1.0 - smoothstep(2.5, 6.5, q)) * step(0.36, noise2(vec2(q * 0.9, l / 15.0) + 40.0)) * 0.65;
        vec2 c = floor(f / 6.0), o_ = 6.0 * (c + 0.25 + 0.5 * vec2(hash2(c + 90.0 * seed), hash2(c + 3.0)));
        float drop = step(length(f - o_), 0.7 + 1.5 * hash2(c + 11.0)) * step(0.45 + 0.20 * d / R, hash2(c + 29.0 * seed)) * 0.85;
        float is = max(pool_, max(drag, drop));
        float rim = pool_ * smoothstep(0.50, 0.80, d / R + wob);
        col = mix(col, (col * 0.50 + 0.07) * mix(vec3(0.42, 0.060, 0.045), vec3(0.24, 0.035, 0.030), rim), 0.86 * is);
    }
    if (shine < 0.5)
        return 0.0;
    return smoothstep(0.30, 0.62, 0.5 * own + 0.5 * (1.0 - soil)) * smoothstep(0.02, 0.10, dot(col, vec3(0.3, 0.55, 0.15)));
}
#endif
// A figure whose picture came with a surface (docs/ASSET-PACKS.md): each light
// falls on it by its slopes, how rough it is and whether it is metal.
uniform float uFigures;     // 0: lit as any other sprite
bool fig_ = false;
vec3 figN = vec3(0.0, 0.0, 1.0), figV = vec3(0.0, 0.0, 1.0);
float figRough = 1.0, figMetal = 0.0, figF0 = 0.04, figGloss = 0.0;   // (gloss: shell, scales, slime, glass)
uniform vec4 uCraft;        // whether there is one; the fire it flies over: its color (0: none)
uniform float uLowSun;      // 1: it shines from behind the picture
uniform float uAwake;       // how bright a machine's lamps are
float craftShade = 0.0;
float figDark = 0.0;        // in the shadow of another part of it
uint figKind = 0u;
uniform vec4 uStrike;       // lightning: from where, how bright
vec3 figGlow = vec3(0.0);   // what metal shows of the lamps, in their colors
vec3 figLamps = vec3(0.0);  // from the lamps: what it takes up, its shine, and what a flat one would
// x: what it takes up, y: its shine (GGX), z: what it would, flat and facing the eye
vec3 figureLight(vec3 l)
{
    float raw = dot(figN, l), nl = clamp(raw, 0.0, 1.0);
    vec3 h = normalize(l + figV);
    float nh = clamp(dot(figN, h), 0.0, 1.0), nv = max(dot(figN, figV), 0.05), vh = clamp(dot(figV, h), 0.0, 1.0);
    float r = max(figRough, 0.14), a2 = r * r * r * r, q = nh * nh * (a2 - 1.0) + 1.0, k = (r + 1.0) * (r + 1.0) / 8.0;
    float shine = a2 / (3.14159 * q * q) / (4.0 * (nl * (1.0 - k) + k) * (nv * (1.0 - k) + k)) * nl;
    shine *= figF0 + (1.0 - figF0) * pow(1.0 - vh, 5.0);
    return vec3((1.0 - 0.55 * figMetal) * clamp(0.8 * raw + 0.2, 0.0, 1.0), min(shine, 3.0), clamp(0.8 * dot(figV, l) + 0.2, 0.15, 1.0));
}
#if !defined(WORLD_MAP)
// Light that comes back from what it fell on: each fire's from the ground
// under it and the wall behind, in the stone's color, and the moon's from
// where its beam ends. Wide and soft, into corners the light itself never
// sees; so without shadows.
vec3 thrownBack(vec3 p, vec3 n)
{
    vec3 sum = vec3(0.0);
    for (int k = 0; k < 12; k++) {
        if (k >= uLamps)
            break;
        vec3 to = vec3(uLampPos[k].x, max(uLampPos[k].y - 26.0, 0.0), uLampPos[k].z + 5.0) - p;
        float d = length(to) + 0.01, f = max(1.0 - d / (1.9 * uLampEtc[k].x), 0.0);
        float up = clamp(0.45 - 0.55 * to.y / d, 0.12, 1.0);   // (the ground throws it upwards)
        sum += uLampCol[k] * vec3(0.96, 0.78, 0.52) * f * f * up * (0.5 + 0.5 * dot(n, to / d)) * 0.62;
    }
    if (uShafts > 0 && uShaftAmt[0].w < 1.5) {
        vec3 to = uShaft[0].xyz + vec3(0.0, 1.0, 0.0) - p;
        float d = length(to) + 0.01, f = max(1.0 - d / 135.0, 0.0);
        sum += uShaftCol * vec3(0.86, 0.95, 0.90) * uShaftAmt[0].x * f * f * clamp(0.45 - 0.55 * to.y / d, 0.15, 1.0) * (0.5 + 0.5 * dot(n, to / d)) * 1.05;
    }
    return sum / (1.0 + 0.5 * max(sum.r, max(sum.g, sum.b)));
}
#endif
vec3 paint_ = vec3(0.0);   // light that colors what it falls on (a time gate's)
vec3 lampsAt(vec3 p, vec3 n, bool obj)
{
    vec3 sum = vec3(0.0);
    paint_ = vec3(0.0);
    figLamps = figGlow = vec3(0.0);
    for (int k = 0; k < 12; k++) {
        if (k >= uLamps)
            break;
        vec3 to = uLampPos[k] - p;
        float d = max(length(to), 1.0), r = uLampEtc[k].x;
        if (d >= r)
            continue;
        float beam_ = 1.0;
        if (dot(uLampDir[k], uLampDir[k]) > 0.25)
            beam_ = smoothstep(0.84, 0.95, dot(-to / d, uLampDir[k]));
        if (beam_ <= 0.0)
            continue;
        float face = obj ? clamp(0.62 * dot(n, to / d) + 0.42, 0.0, 1.0) : clamp(0.75 * dot(n, to / d) + 0.25, 0.0, 1.0);
        float near = d / r, fall = (1.0 - near * near) * (1.0 - near * near) / (1.0 + 2.5 * near);
        if (face * fall < 0.004)
            continue;
        float open = 1.0;
        for (int j = 1; j <= 28; j++) {
            float t = float(j) / 29.0, way = t * d;
            if (way < 2.5 || d - way < 8.0)
                continue;
            vec3 q = p + n * 1.5 + to * t;
            float h = (1.0 - texture(uTop, q.xz / vec2(1024.0, 1152.0)).r) * 272.0 - 16.0;
            open = min(open, 1.0 - smoothstep(0.4, 1.6 + 7.0 * t, h - q.y));
        }
        if (open > 0.02)
            open = min(open, pastThem(p, to, 5.0, obj));
        float turn = beam_;
        if (uLampEtc[k].z > 0.0)   // its stripes go round, and their light with them
            turn *= 0.86 + 0.14 * sin(4.0 * atan(to.z, to.x) + uLampEtc[k].y);
        sum += uLampCol[k] * face * fall * open * turn;
        if (fig_) {
            vec3 f_ = figureLight(to / d);
            if (figMetal > 0.5) {   // (a fire behind it shows on its rounded sides too)
                float nh_ = max(dot(figN, normalize(normalize(to / d + 0.9 * figV) + 0.35 * figV)), 0.0);
                nh_ *= nh_, nh_ *= nh_;
                figGlow += uLampCol[k] * (0.85 * nh_ * nh_ + 0.5 * f_.y) * fall * max(open, 0.5) * turn;   // (past what stands between, some of it)
            }
            figLamps += f_ * dot(uLampCol[k], vec3(0.3, 0.59, 0.11)) * fall * open * turn;
        }
        paint_ += uLampEtc[k].z * uLampCol[k] * face * fall * open * turn;
    }
    float most = max(sum.r, max(sum.g, sum.b));   // close by, no brighter than the art can take
    figLamps /= 1.0 + 0.55 * most, figGlow /= 1.0 + 0.55 * most;
    return sum / (1.0 + 0.55 * most);
}

#if !defined(WORLD_MAP) && !defined(MODEL)
// The light that comes up from a molten floor: of all that lies below p, how
// much of it is lava that p can see. What stands between throws its shadow
// upwards; a floor that faces up gets nothing. (uFlow's blue: where it is.)
float lavaFrom(vec3 p, vec3 n, bool obj)
{
    float sum = 0.0;
    vec3 o = p + n * 1.5;
    o.y = max(o.y, 1.0);
    if (obj)
        n = vec3(0.0, -0.32, 0.95);
    for (int k = 0; k < 36; k++) {
        float az = (float(k / 3) + 0.5 * float(k % 3) / 1.5) * 0.5235988, el = k % 3 == 0 ? 0.24 : k % 3 == 1 ? 0.60 : 1.02;
        vec3 d = vec3(cos(az) * cos(el), -sin(el), sin(az) * cos(el));
        float face = dot(n, d);
        face = obj ? max(0.75 * face + 0.25, 0.0) : face;
        if (face <= 0.0)
            continue;
        float way = o.y / sin(el), open = 1.0;
        vec3 hit = o + d * way;
        open = texture(uFlow, hit.xz / 1024.0).b;
        for (int j = 1; j <= 6 && open > 0.02; j++) {
            float t = float(j) / 7.0;
            vec3 q = o + d * way * t;
            float h = (1.0 - texture(uTop, q.xz / vec2(1024.0, 1152.0)).r) * 272.0 - 16.0;
            open = min(open, 1.0 - smoothstep(0.3, 2.5 + 6.0 * t, h - q.y));
        }
        sum += open * face * cos(el) / (1.0 + way * way / 22000.0);
    }
    return sum / 9.0;
}
#endif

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
// A flame in the map's picture: out, as what is about it (a fire with depth
// burns there, drops.frag). Which tiles have one: scene3d_flames.h.
uniform float uFlames;
uint flameAt(ivec2 p)
{
    ivec2 t = p >> 3, q = p & 7;
    int top = textureSize(uPlain, 0).y - 5120;   // (S3D_FLAME_WORDS / 16)
    uint e = texelFetch(uPlain, ivec2(t.x & 15, top + t.y * 8 + (t.x >> 4)), 0).r;
    int k = int(((vTile >> 30u) & 1u) != 0u ? (e >> 10u) & 1023u : e & 1023u);
    if (k == 0 && (vTile & (1u << 29u)) == 0u)   // (rooms built the plain way don't say which layer)
        k = int((e >> 10u) & 1023u);
    return k == 0 ? 0u : texelFetch(uPlain, ivec2((q.x + q.y * 8) & 15, top + 1024 + k * 4 + (q.y >> 1)), 0).r;
}
vec3 flameless(vec3 c)
{
    vec2 at = vec2(vWorld.x, vWorld.z - vWorld.y);
    // (the very pixel, by the tile's own: what stands is a little off its place)
    vec2 ax = dFdx(at), ay = dFdy(at), ux = dFdx(vUV), uy = dFdy(vUV), way = ux * ax + uy * ay;
    vec2 in_ = clamp(vec2(way.x < 0.0 ? 8.0 - vUV.x : vUV.x, way.y < 0.0 ? 8.0 - vUV.y : vUV.y), 0.0, 7.99);
    at = 8.0 * floor((at - in_) / 8.0 + 0.5) + in_;
    if (uFlames < 0.5 || any(lessThan(at, vec2(1.0))) || any(greaterThan(at, vec2(1022.0))))
        return c;
    uint own = flameAt(ivec2(floor(at)));
    if (own == 0u)
        return c;
    if ((own & (3u << 24)) == (3u << 24))
        discard;
    vec2 g = at - 0.5, f = fract(g);
    vec3 sum = vec3(0.0);
    float n = 0.0, cover = 0.0;
    for (int k = 0; k < 4; k++) {
        ivec2 o = ivec2(k & 1, k >> 1);
        uint v = flameAt(ivec2(floor(g)) + o);
        float w = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y);
        cover += (v & (1u << 24)) != 0u ? w : 0.0;
        w *= (v & (1u << 26)) != 0u ? 1.0 : 0.0;
        sum += w * vec3(v & 255u, (v >> 8u) & 255u, (v >> 16u) & 255u) / 255.0;
        n += w;
    }
    if (n < 0.01)
        return c;
    return mix(c, sum / n, (own & (1u << 24)) != 0u ? 1.0 : smoothstep(0.0, 0.5, cover));
}
#endif

uniform uvec4 uSkyArt;           // the colors below.frag draws the sky of instead: a bit for each of the 8 x 16
uniform int uSkyGap;             // the address of the empty tile over it (-1: none)

void main()
{
    if (uSkyArt != uvec4(0u) && (vTile & (1u << 19)) == 0u && ((vTile >> 20u) & 7u) != 5u) {
        uint q = ((vTile >> 15u) & 7u) * 16u + uint(colorIndex(vTile, clamp(ivec2(vUV), ivec2(0), ivec2(7))));
        if (int(vTile & 0x7FFFu) == uSkyGap || (uSkyArt[q >> 5u] >> (q & 31u) & 1u) != 0u)
            discard;
    }
#if !defined(WORLD_MAP) && !defined(MODEL)
    // (a sky that stands before what the console shows is that of another place, further down its map)
    if ((vTile & ((1u << 19) | (1u << 31u))) == (1u << 31u) && ((vTile >> 20u) & 7u) == 1u && vWorld.z > uCam.y + 256.0)
        discard;
#endif
    bool outside = false;   // the wood around the place
    float leaf_at = 0.0;
#ifndef MODEL
    if (isSprig()) {
        leaf_at = sprig(vec2(vRound.x, vRound.y + (vRound.y < -15.0 ? 20.0 : 10.0)), float(vCell) * 0.618);
        if (leaf_at == 0.0)
            discard;
    }
#endif
#if !defined(WORLD_MAP) && !defined(MODEL)
    float row = vWorld.z - vWorld.y;
    if (uAgain.x < 0.0 ? row > uAgain.y + 0.01 : (row - uAgain.x - uAgain.y) * uAgain.x > 0.0)
        discard;
#endif
#if !defined(MODEL)
    outside = ((vTile >> 20u) & 7u) >= 6u && (vTile & (1u << 19)) == 0u && (vRound.y > 6.0 || vRound.y < -15.0);
#endif
#if !defined(WORLD_MAP) && !defined(MODEL)
    if (uAgain.x == 0.0 && !outside && ((uJoin.x > 0.0 && row < uJoin.x) || (uJoin.y > 0.0 && row > uJoin.y)))
        discard;
#endif
#if !defined(WORLD_MAP) && !defined(MODEL)
    if ((uMirror.x > 0.5 || uAgain.x != 0.0) && uOnce.z > 0.0 && vWorld.y > 0.03) {   // (one thing of its kind: not in the picture too)
        vec2 o = vec2(vWorld.x, vWorld.z - vWorld.y);
        if (all(greaterThan(o, uOnce.xy)) && all(lessThan(o, uOnce.zw)))
            discard;
    }
    if (uHalves.x > 0.0 && (abs(vWorld.x - uHalves.z) > uHalves.x || row < uHalves.y))
        discard;
#endif
    float open = 1.0, here_ = 1.0, shut = 0.0;   // the rooms the game doesn't show just now: not there
    if (uAround.w > 0.7 && !outside) {
        float at = vWorld.z - vWorld.y - 0.05;
#if !defined(WORLD_MAP) && !defined(MODEL)
        if (uJoin.x > 0.0)   // (it is soft at its edges: not where the ground goes on)
            at = max(at, uJoin.x + 12.0);
        if (uJoin.y > 0.0)
            at = min(at, uJoin.y - 12.0);
#endif
        open = here_ = texture(uRooms, vec2(vWorld.x, at) / 1024.0).r;
        if (((vTile >> 20u) & 7u) == 0u && (vTile & (1u << 19)) == 0u && vWorld.y < -0.5)   // (the void under it)
            open = 1.0;
#if !defined(WORLD_MAP) && !defined(MODEL)
        else if (((vTile >> 20u) & 7u) == 0u && (vTile & (1u << 19)) == 0u && vWorld.y < 20.0 && uStone.y > 0.0)   // (its floor: what is below is seen there)
            shut = 1.0 - open, open = 1.0;
#endif
        if (open < 0.02)
            discard;
    }
    // (molten ground goes on below the view: what stands in the next one doesn't)
    if (uArea.z < 0.0 && ((vTile >> 20u) & 7u) != 5u && !outside && vWorld.y > 1.0 && vWorld.z - vWorld.y > uArea.w + 0.1)
        discard;
    // Another place may lie right beside this one on its map: not there.
    if (uArea.z > 0.0 && ((vTile >> 20u) & 7u) != 5u) {
        vec2 q = vec2(vWorld.x, vWorld.z - vWorld.y);
        vec2 far = max(uArea.xy - q, q - uArea.zw);
        if (outside)
            far = vec2(0.0);
        if (uSolo > 0.0 && vWorld.y > 0.03 && (vWorld.x < uSides.x || vWorld.x > uSides.y))
            discard;
        if ((uSides.x >= 0.0 && q.x < uSides.x) || (uSides.y >= 0.0 && q.x > uSides.y))
            discard;
        far.x = uSides.x >= 0.0 && q.x < uSides.x + 16.0 ? 0.0 : uSides.y >= 0.0 && q.x > uSides.y - 16.0 ? 0.0 : far.x;
#if !defined(WORLD_MAP) && !defined(MODEL)
        if ((uJoin.x > 0.0 && q.y < uArea.y + 40.0) || (uJoin.y > 0.0 && q.y > uArea.w - 40.0))
            far.y = 0.0;
#endif
        open *= smoothstep(uArea.y > 0.0 && q.y < uArea.y ? 1.5 : 12.0, 0.0, max(far.x, far.y));
        if (uStage > 0.0)   // a stage: dark comes in from its sides
            open *= smoothstep(0.0, -36.0, far.x);
        if (open < 0.02)
            discard;
    }
#ifdef WORLD_MAP
    if (uPassKind >= 2) {   // a room's: where the console has it over the floor
        // (the mesh again: a point h above the floor is drawn h px further up)
        if (here_ < 0.5)   // (bare, where a room is hidden: nor is its light)
            discard;
        vec2 at = vec2(vWorld.x, vWorld.z - vWorld.y);
        if (uCloud.w > 0.5) {   // strings of little lamps: each soft, and its light on what is behind it
            vec4 own = tileTexel(vTile, vUV);
            vec2 gx = dFdx(at), gy = dFdy(at);
            float seen = min(length(gx) / max(length(dFdx(vWorld)), 1e-4), length(gy) / max(length(dFdy(vWorld)), 1e-4));
            if (((vTile >> 20u) & 7u) == 7u || own.a < 0.5 || behind().a > 0.5 ||
                !((vTile & (1u << 30)) != 0u ? uVeil.y : uVeil.x))
                discard;
            vec3 core = vec3(0.0), halo = vec3(0.0);
            for (int j = -4; j <= 4; j++)
                for (int i = -4; i <= 4; i++) {
                    vec2 q = floor(at) + vec2(float(i), float(j)) + 0.5;
                    vec4 l = overlayTexel(q);
                    vec2 d = at - q;
                    float r = dot(d, d);
                    core += l.rgb * l.a * exp(-r * 1.6);
                    halo += l.rgb * l.a * exp(-r * 0.2) * smoothstep(16.0, 9.0, r);
                }
            halo = 1.0 - exp(-halo * 0.55);
            core = min(core, vec3(1.0)) * 0.3;
            // (a face seen edge-on would draw them out into stripes)
            vec3 sum = (core + halo * (0.05 + 0.6 * own.rgb)) * smoothstep(0.2, 0.6, seen);
            oLit = vec4(sum * uDepth.z * uCloud.z, 0.0);
            oMat = vec4(0.0);
            return;
        }
        vec4 c = overlayTexel(at);
        if (((vTile >> 20u) & 7u) == 7u && (vTile & (1u << 19)) != 0u)   // an effect
            discard;
        if (uAround.w > 0.0 && distance(tileTexel(vTile, vUV).rgb, uVoid) < 0.014)   // (not over the void)
            discard;
        if (c.a < 0.5 || tileTexel(vTile, vUV).a < 0.5 || behind().a > 0.5 ||
            ((vTile & (1u << 19)) == 0u && !((vTile & (1u << 30)) != 0u ? uVeil.y : uVeil.x)))
            discard;
        if (((vTile >> 20u) & 7u) == 7u) {   // (water has a light of its own by now)
            if (vRound.x > 1.5 && (vTile & (1u << 19)) == 0u)
                discard;   // (a landscape's sparkles are waterLit's and the drops' now)
            c.rgb *= 0.5;
        }
        float there = 1.0;   // one picture, as large as the console's screen: not a second one beside it
        vec2 on = at - uOnce.xy;
        if (((vTile >> 20u) & 7u) == 6u && (vRound.y > 6.0 || vRound.y < -15.0) && on.y > 222.0)   // (ground past the map's foot: nobody drew that layer for it)
            discard;
        if (mod(uOnce.z, 2.0) > 0.5)
            there *= smoothstep(-2.0, 14.0, on.x) * smoothstep(258.0, 242.0, on.x);
        if (uOnce.z > 1.5)
            there *= smoothstep(-2.0, 10.0, on.y) * smoothstep(226.0, 206.0, on.y);
        if (there < 0.02)
            discard;
        oLit = vec4(c.rgb * uDepth.z * uCloud.z * mix(1.0, there, uOnce.w), uCloud.y * there);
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
    bool obj = false, painted = false;
    vec3 n = normalize(vNrm);
    if (dot(n, uEye - vWorld) < 0.0)   // a face seen from behind: lit as its other side
        n = -n;
    // the nearest of the fixed normals, for the ambient occlusion
    int ni = n.y > 0.7 ? 0 : abs(n.x) > abs(n.z) ? (n.x > 0.0 ? 2 : 3) : (n.z > 0.0 ? 1 : 4);
#else
    vec4 tex = tileTexel(vTile, vUV);
#ifndef WORLD_MAP
    if ((vTile & (1u << 19)) == 0u)
        tex.rgb = flameless(tex.rgb);
#endif
    if (tex.a < 0.5)
        discard;
    vec3 col = tex.rgb;
    bool obj = (vTile & (1u << 19)) != 0u;
    int set_ = int((vTile >> 15u) & 7u), swapped = int(uSwapped + 0.5);
    bool painted = obj && (swapped & 1) != 0 && set_ > 4;   // an enemy the light falls on as on the place
    bool piece = obj && swapped > 1 && (swapped == 3 ? set_ > 4 : set_ > 0 && set_ < 4);   // of one who is else the place's own picture
    if (landWater())
        col = calmTexel(vTile, vUV, col);
#ifndef WORLD_MAP
    if (uEven > 0.0 && !obj) {
        vec2 q = (floor(vec2(vWorld.x, vWorld.z - vWorld.y)) + 0.5) / 8.0, in_ = fract(q);
        vec4 e = (texelFetch(uSeams, clamp(ivec2(q), ivec2(0), ivec2(127)), 0) * 255.0 - 128.0) / 64.0;
        col = min(col * exp2(uEven * (mix(e.x, e.y, in_.x) + mix(e.z, e.w, in_.y))), 1.0);
    }
#endif
    vec4 back = behind();
    if (back.a > 0.5)
        col = uMix.x == 2 ? 0.5 * (col + back.rgb) : uMix.x == 3 ? min(col + back.rgb, 1.0) : max(col - back.rgb, 0.0);
#ifndef WORLD_MAP
    else if (uMix.x == 3 && !obj && vRound.x > 2.1 && ((vTile >> 20u) & 7u) == 7u && (vTile & (1u << 30)) == 0u)
        col = min(col + vec3(0.42, 0.47, 0.50) * smoothstep(0.1, 0.75, vRound.x - 2.0), 1.0);   // the water the third layer has there
#endif
    // Sprites are lit pixel by pixel, each all over as in its middle: their
    // steps stay as hard as they were drawn.
    vec2 du = dFdx(vUV), dv = dFdy(vUV), to = floor(vUV) + 0.5 - vUV;
    bool packed_ = (vTile & (1u << 26)) != 0u;
    vec4 surf = vec4(0.0);
    if (packed_) {   // (a whole picture: its own pixels, not the console's)
        int i = int(vTile & 0x3FFFFu);
        ivec2 rc = ivec2((i % 1024) * 2, i / 1024);
        uvec4 r0 = texelFetch(uPackRects, rc, 0), r1 = texelFetch(uPackRects, rc + ivec2(1, 0), 0);
        vec2 rect = vec2(float(r0.w), float(r1.x)), px = clamp(floor(vUV / 8.0 * rect), vec2(0.0), rect - 1.0);
        to = (px + 0.5) * 8.0 / rect - vUV;
#ifndef WORLD_MAP
        if (r1.w != 0u && uFigures > 0.0)
            surf = texelFetch(uPackAtlas, ivec3(ivec2(r0.yz) + ivec2(px), int(r1.w)), 0);
#endif
    }
    float det = du.x * dv.y - du.y * dv.x;
    vec2 go = abs(det) > 1e-8 ? vec2(to.x * dv.y - to.y * dv.x, to.y * du.x - to.x * du.y) / det : vec2(0.0);
    vec2 across = vRound + dFdx(vRound) * go.x + dFdy(vRound) * go.y;
    vec3 mid = vWorld + dFdx(vWorld) * go.x + dFdy(vWorld) * go.y;
    uint edge = 0u;
    // Whoever stands somewhere is in its light: who this is, by the nearest feet.
    vec4 stood = vec4(1.0, 1.0, 1.0, 0.0);
    float above_ = 99.0;   // (px over its feet)
    if (obj && !painted && uFeet > 0) {
        float best = 30.0;
        // (all of it the same, however wide it is: its picture says who it is)
        int who_ = vCell > 0 ? int(texelFetch(uEdges, ivec2((vCell - 1) % 64, (vCell - 1) / 64) * 8 + clamp(ivec2(floor(vUV)), ivec2(0), ivec2(7)), 0).r >> 2u) : 0;
        for (int k = 0; k < 16; k++) {
            if (k >= uFeet)
                break;
            vec2 d = abs(mid.xz - uFoot[k].xz);
            bool its = who_ > 0 && uFootWho[k] == who_;
            if (its || (d.x < uFoot[k].w + 2.0 && d.x * 0.3 + d.y < best)) {
                best = d.x * 0.3 + d.y;
                stood = uUnder[k];
                above_ = max((packed_ ? mid.y : vWorld.y) - uFoot[k].y, 0.0);
                if (its)
                    break;
            }
        }
    }
#if !defined(WORLD_MAP)
    if (!obj && uCraft.x > 0.5 && uFigures > 0.0) {
        uvec4 own = texelFetch(uEdges, clamp(ivec2(floor(vec2(mid.x, mid.z - mid.y))), ivec2(0), ivec2(511)) + ivec2(0, 512), 0);   // (s3d_craft: under the sprites')
        if (own.a > 0u) {
            surf = vec4(vec2(own.yz), 77.0, own.a == 3u ? 230.0 : 200.0) / 255.0;
            figDark = float(own.x);
        } else if (uCraft.x < 0.9) {   // the floor it is parked on: in its shade
            float n_ = 0.0;
            for (int k = 1; k <= 8; k++)
                n_ += texelFetch(uEdges, clamp(ivec2(floor(vec2(mid.x, mid.z - mid.y))) - ivec2(k, k / 2 + 2), ivec2(0), ivec2(511)) + ivec2(0, 512), 0).a > 0u ? 0.125 : 0.0;
            craftShade = 0.62 * n_;
        }
    }
#endif
    if (obj && vCell > 0) {
        int k = vCell - 1;
        uvec4 own = texelFetch(uEdges, ivec2(k % 64, k / 64) * 8 + clamp(ivec2(floor(vUV)), ivec2(0), ivec2(7)), 0);
        edge = own.r & 3u;
        if (piece)
            edge = 0u;
        else if (own.a > 0u && uFigures > 0.0) {
            figGloss = own.a == 4u ? 1.0 : 0.0;
            figKind = own.a;
            surf = vec4(vec2(own.yz), own.a == 2u ? 77.0 : own.a == 4u ? 92.0 : 230.0, own.a == 2u ? 200.0 : own.a == 3u || own.a > 4u ? 230.0 : 1.0) / 255.0;
            if (dFdx(vUV.x) < 0.0)   // (it is told as it stands on the screen)
                surf.x = (256.0 - float(own.y)) / 255.0;
        }
        // Full colors and contrast: the art's own steps, further apart.
        float m = dot(col, vec3(0.3, 0.55, 0.15));
        float s = mix(m, m * m * (3.0 - 2.0 * m), 0.5) * 1.06;
        col = clamp(mix(vec3(s), col * (s / max(m, 0.004)), 1.20 - 0.20 * stood.w), 0.0, 1.0);
        // The line round it is the darkest of it, in a trace of its color.
        float top = max(col.r, max(col.g, col.b));
        if (edge == 1u)
            col = mix(vec3(1.0), col / max(top, 0.02), 0.7) * min(top, 0.045);
        else if (edge == 2u)
            col *= 0.6;
    }

    int ni = int((vTile >> 20u) & 7u);
#ifndef WORLD_MAP
    // The same pictures again and again, in a row: each is a little lighter,
    // darker, warmer or colder from place to place, in no pattern.
    if (!obj && ni != 7 && uStage < 0.5 && (vTile & (3u << 27)) == 0u && vRound.x < 2.0) {
        vec2 q = floor(vec2(vWorld.x + 0.37 * vWorld.z, vWorld.z - 0.9 * vWorld.y)) + 0.5;
        float a = noise2(q / 41.0 + 3.0) + 0.5 * noise2(q / 15.0 + 40.0) - 0.75, b = noise2(q / 63.0 + 90.0) - 0.5;
        col *= (1.0 + 0.17 * a + (ni < 5 ? vRound.x : 0.0)) * (1.0 + 0.09 * b * vec3(1.0, 0.1, -1.0));
    }
#endif
    vec3 n = ni == 7 ? vec3(0.0, 1.0, 0.0) : NORMALS[min(ni, 5)];
#ifndef WORLD_MAP
    vec3 glint = vec3(0.0);
    if (ni == 6) {   // a model's curved face: its slope, towards the eye
        if (obj && vRound.y > 20.0) {   // a chain's link: iron, lit all round it, dark under it and where the next one holds it
            bool blade_ = vRound.y > 40.0;
            vec2 s = vec2(vRound.x, vRound.y - (blade_ ? 50.0 : 30.0));
            vec3 face = cross(dFdx(vWorld), dFdy(vWorld));
            if (dot(face, uEye - vWorld) < 0.0)
                face = -face;
            n = normalize(vec3(s.x, sqrt(max(1.0 - dot(s, s), 0.0)) * (face.y < 0.0 && !blade_ ? -1.0 : 1.0) + (blade_ ? 0.30 : 0.0), s.y));
            vec3 K = normalize(uLightDir), V = normalize(uEye - vWorld);
            float open_ = blade_ ? 1.0 : 1.0 - smoothstep(0.25, 1.0, (fract(vUV.y) - 0.08) / 0.84), on_ = max(dot(n, K), 0.0);
            col = vec3(0.50, 0.53, 0.60) * (blade_ ? 0.30 + 1.05 * dot(col, vec3(0.33)) : 1.0) * (0.10 + 0.14 * clamp(0.5 + 0.5 * n.y, 0.0, 1.0) + 0.55 * on_ * on_) * mix(0.25, 1.0, open_);
            glint = (0.30 + 0.70 * uKey) * uTint * (0.34 * pow(max(dot(n, normalize(K + V)), 0.0), 34.0) + 0.05 * pow(1.0 - max(dot(n, V), 0.0), 3.0)) * open_;
        } else if (vRound.y > 2.5) {   // a landscape's: smooth, as its corners say
            vec2 s = vec2(vRound.x, vRound.y - (vRound.y > 11.0 ? 14.0 : vRound.y > 6.0 ? 8.0 : 4.0));
            n = normalize(vec3(s.x, sqrt(max(1.0 - dot(s, s), 0.0)), s.y));
            vec4 own = !obj && vCell > 0 ? landAt(n) : vec4(0.0);
            if (own.a > 0.5)
                tex = own, col = own.rgb;
            if (vRound.y > 6.0 && uWood.w > 0.0) {   // (a few lit rims of its leaves are no tree)
                vec2 q = floor(vUV) + 8.0 * vec2(float(vTile & 15u), float((vTile >> 4u) & 31u));   // (pixels like the art's, in clumps)
                float leaf_ = 0.30 + 0.55 * step(0.45, hash2(q)) * hash2(q + 31.0) + 0.75 * smoothstep(0.35, 0.7, noise2(q / 2.6 + 5.0)) + 0.5 * (noise2(vWorld.xy / 11.0) - 0.5);
                vec3 own_ = uWood.rgb * leaf_ * (0.45 + 0.85 * max(n.y, 0.0));
                tex.rgb = col = mix(col, max(own_, col * 0.30), uWood.w);
            }
        } else {
            n = normalize(cross(dFdx(vWorld), dFdy(vWorld)));
            if (dot(n, uEye - vWorld) < 0.0)
                n = -n;
            if (vRound.y > 11.0)
                col *= 0.42;
            if (leaf_at > 0.0) {     // (light comes through leaves: no hard sides; dark where they spring from, light tips)
                n = normalize(n + vec3(0.0, 0.9, 0.35));
                col *= 0.62 + 0.62 * leaf_at;
            }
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
#ifndef MODEL
    if (surf.a > 0.0) {
        fig_ = true;
        vec3 s = surf.xyz * 255.0;
        vec2 q = (s.xy - 128.0) / 127.0;
        float across_ = dFdx(vUV.x) < 0.0 ? -1.0 : 1.0;
        figV = normalize(vec3(0.0, max(uEye.y - mid.y, 0.0), max(uEye.z - mid.z, 1.0)));   // it faces the eye, wherever it is
        figN = normalize(vec3(q.x * across_, 0.0, 0.0) + q.y * vec3(0.0, figV.z, -figV.y) + sqrt(max(1.0 - dot(q, q), 0.01)) * figV);
        figRough = surf.b;
        figMetal = surf.a * 255.0 < 201.0 ? clamp((surf.a * 255.0 - 1.0) / 199.0, 0.0, 1.0) : 0.0;
        figF0 = mix(0.04 + 0.22 * figGloss, dot(col, vec3(0.3, 0.59, 0.11)), figMetal);
        if (obj)
            n = normalize(vec3(0.0, 0.30, 0.95));   // the place's light takes it as one thing
    }
#endif
    if (uRoom.y < 0.999)   // dark art, light enough to see
    {
        vec3 texel = tex.rgb;
        float m = dot(col, vec3(0.3, 0.55, 0.15));   // (what is meant to be black stays so)
        if (uFight > 0.0) {   // a spell's red sky: one pure color looks no darker than it is strong
            float most = max(col.r, max(col.g, col.b)), low = min(col.r, min(col.g, col.b));
            m = mix(m, most, 0.62 - 0.62 * smoothstep(0.06, 0.30, (col.r + col.g + col.b - most - low) / max(most, 0.001)));
        }
        // (a pure red is as strong as it looks: a carpet doubled would glare)
        float strong = max(col.r, max(col.g, col.b)), next = col.r + col.g + col.b - strong - min(col.r, min(col.g, col.b));
        float seen_ = obj ? m : mix(m, max(m, strong), 0.85 * smoothstep(0.45, 0.80, 1.0 - next / max(strong, 0.001)));
        float by = mix(1.0, pow(max(seen_, obj ? 0.085 : mix(0.085, 0.20, uPuddle.z)), (uRoom.y - 1.0) * (obj ? 0.5 : 1.0)), smoothstep(0.012, 0.07, m) * smoothstep(0.015, 0.05, distance(texel, uVoid)));
        // (a trace of blue or red in the dark is no bright blue or red in the light)
        float pale = obj ? 0.0 : mix(0.62, 0.06, smoothstep(0.3, 0.65, (col.r - max(col.g, col.b)) / max(m, 0.004))) * smoothstep(1.0, 2.4, by) * (1.0 - smoothstep(0.05, 0.26, m));
        col = mix(col, vec3(m) * vec3(1.02, 1.0, 1.06), pale) * by;
    }
#ifdef MODEL
    vec3 at_ = vWorld;
    uint edge = 0u;
#else
    vec3 at_ = obj ? mid : vWorld;
#endif
    vec3 L = normalize(uLightDir);
    float vis = (vTile & (1u << 31)) != 0u ? 1.0 : uCast.w < 0.5 ? shadowAt(n, L) : n.y > 0.6 ? shadowAt(n, uCast.xyz) : 1.0;
#if !defined(WORLD_MAP) && !defined(MODEL)
    float polish = -1.0;
    if (uStone.x > 0.0 && !obj && ni == 0 && (vTile & (1u << 24)) == 0u && (uStone.y < 0.5 || indoors()))
        polish = hewn(vWorld, n, col);
    else if (uStone.x > 0.85 && uStone.y > 0.5 && !obj && ni >= 1 && ni <= 4 && vWorld.y > 1.0 &&
             (((vTile >> 20u) & 7u) != 6u || vRound.y < 2.5 || vRound.y > 6.0)) {
        float m_ = dot(col, vec3(0.3, 0.55, 0.15));
        if (m_ > 0.03 && m_ < 0.55 && dot(normalize(col), normalize(uMasonry + 0.004)) > 0.93) {
            vec2 f = floor(vec2(ni == 1 || ni == 4 ? vWorld.x : vWorld.z + 300.0, 512.0 - vWorld.y)) + 0.5;
            int off = spalled(f);
            if (off == 1 || off == 3)
                col = uMasonry * (0.34 + 0.30 * hash2(floor(f / 2.0))) * (off == 3 ? 0.45 : 1.0);
            else if (off == 2)
                col = min(col * 1.4 + 0.02, vec3(1.0));
        }
    }
    bool sewer_ = false;
    float sheet_ = uSewer > 0.5 && !obj ? texelFetch(uFlow, clamp(ivec2(floor(vec2(vWorld.x, vWorld.z - vWorld.y))), ivec2(0), ivec2(1023)), 0).a : 0.0;
    if (sheet_ > 0.3 && sheet_ < 0.5) {   // running down out of a pipe
        float x_ = floor(vWorld.x * 2.0) * 0.5, y_ = vWorld.z - 2.0 * vWorld.y;
        float run_ = 0.6 * noise2(vec2(x_ * 1.1, y_ * 0.22 - 7.0 * uSky.y)) + 0.4 * noise2(vec2(x_ * 2.1 + 9.0, y_ * 0.5 - 12.0 * uSky.y));
        col = mix(col, vec3(0.58, 0.66, 0.65), 0.25 + 0.65 * smoothstep(0.35, 0.70, run_));
        sewer_ = true;
    }
    if (sheet_ > 0.9 && n.y > 0.8 && vWorld.y < 3.0 && (vTile & (1u << 24)) == 0u) {
        vec2 q = vec2(vWorld.x, vWorld.z - vWorld.y);
        if (sheet_ > 0.9) {
            float crest;
            col = sewerWater(q, n, crest);
            polish = 1.4 + crest;
            sewer_ = true;
        }
    }
    if (uSewer > 0.5 && !obj && ni != 5 && !sewer_) {   // the filth of years: dirt, runs down the walls, slime in the wet corners
        vec2 q_ = n.y > 0.6 ? vWorld.xz : vec2(abs(n.z) > 0.5 ? vWorld.x : vWorld.z, vWorld.y * 1.3 + 400.0);
        q_ = floor(q_ * 2.0) * 0.5;
        float fine_ = noise2(q_ / 2.3), mid_ = noise2(q_ / 9.0 + 17.0);
        float dirt_ = smoothstep(0.38, 0.72, 0.52 * noise2(q_ / 33.0 + 4.0) + 0.33 * mid_ + 0.15 * fine_);
        col *= mix(vec3(1.0), vec3(0.42, 0.38, 0.31), dirt_);
        // No two stones or plates alike: each its own shade, here and there one sunk or gone.
        vec2 c_ = floor(q_ / vec2(8.0, 8.0)), h_ = hash22(c_ + 11.0);
        col *= (0.72 + 0.56 * h_.x) * mix(vec3(1.0), vec3(1.10, 0.96, 0.80), h_.y);
        col *= 1.0 - 0.62 * step(0.955, h_.y) * smoothstep(0.30, 0.55, 1.0 - max(abs(fract(q_.x / 8.0) - 0.5), abs(fract(q_.y / 8.0) - 0.5)));
        // Stains, one to a patch or none: rust, oil, lime that dried in rings, something brown.
        for (int k = 0; k < 2; k++) {
            vec2 w_ = q_ / 37.0 + 0.5 * float(k), b_ = floor(w_), s_ = hash22(b_ + 71.0 * float(k));
            if (s_.x < 0.45)
                continue;
            vec2 o_ = (fract(w_) - 0.3 - 0.4 * hash22(b_ + 5.0)) * vec2(1.0, 1.0 + s_.y);
            float r_ = length(o_) + 0.16 * (noise2(q_ / 4.0 + 9.0 * s_) - 0.5) + 0.05 * (fine_ - 0.5), big_ = 0.13 + 0.16 * s_.y;
            float on_ = smoothstep(big_, big_ - 0.07, r_), rim_ = on_ * smoothstep(big_ - 0.10, big_ - 0.05, r_);
            vec3 hue_ = s_.x < 0.60 ? vec3(0.78, 0.40, 0.20) : s_.x < 0.75 ? vec3(0.26, 0.25, 0.30) : s_.x < 0.87 ? vec3(0.60, 0.42, 0.26) : vec3(0.92, 0.96, 0.86);
            col *= mix(vec3(1.0), hue_, 0.80 * on_);
            col += (s_.x >= 0.87 ? vec3(0.055, 0.060, 0.050) : -0.25 * col) * rim_;
        }
        if (n.y < 0.6) {
            float runs_ = smoothstep(0.52, 0.80, noise2(vec2(q_.x / 1.8, q_.y / 46.0))) * (0.4 + 0.6 * mid_);
            col = mix(col, col * vec3(0.34, 0.36, 0.22), runs_);
        }
        float wet_ = n.y > 0.6 ? texture(uFlow, clamp(q_, vec2(0.0), vec2(1023.0)) / 1024.0).a : smoothstep(14.0, 0.0, vWorld.y);
        float slime_ = smoothstep(0.50, 0.64, 0.50 * noise2(q_ / 21.0 + 60.0) + 0.32 * noise2(q_ / 6.0 + 8.0) + 0.18 * fine_ + 0.10 * wet_);
        col = mix(col, vec3(0.115, 0.150, 0.045) * (0.35 + 1.1 * fine_), 0.72 * slime_);
        if (n.y > 0.6)
            polish = max(polish, 0.0) + 0.9 * slime_ + 0.35 * dirt_;
    }
    if (uMetal.x > 0.0 && !obj && ni != 7 && ni != 5 && !sewer_) {
        bool floor_ = ni == 0 || (ni == 6 && n.y > 0.8);
        float shine = plated(vWorld, floor_, ni == 1 || ni == 4, n, col);
        if (floor_)
            polish = max(polish, 0.0) + shine;
    }
    vec3 shines = glint;
    float sandy = uSand.w > 0.0 && !obj && n.y > 0.6 ? texture(uFlow, clamp(vec2(vWorld.x, vWorld.z - vWorld.y), vec2(1.0), uMapSize - 1.0) / 1024.0).r : 0.0;
    sandy = uSand.w * smoothstep(0.95, 0.78, sandy) * smoothstep(0.50, 0.64, sandy);
    if (sandy > 0.5)
        shines = vec3(1.0, 0.56, 0.17) * 0.34 * (0.85 + 0.15 * sin(0.7 * uSky.y)) * sandAt(vWorld, sandy, n, col);
    else if (uRock.x > 0.0 && !obj && ni != 7 && ni != 5) {
        float damp = rough(vWorld, n, col, shines);
        if ((ni == 0 || (ni == 6 && n.y > 0.8)) && uRock.y > 0.5 && (vTile & (1u << 24)) == 0u)
            polish = damp;
    }
    float deep_ = 0.0;
    if (polish >= 0.0) {
        deep_ = flood(vec2(vWorld.x, vWorld.z - vWorld.y));
        col *= 1.0 - 0.35 * smoothstep(0.0, 0.02, deep_ + 0.0);   // (wet)
        if (deep_ > 0.0) {   // murky, and it moves
            float is = smoothstep(0.0, 0.16, deep_), t_ = uSky.y;
            vec2 q = vWorld.xz, g = 0.16 * vec2(noise2(q / 8.0 + vec2(0.45, 0.2) * t_) - noise2(q / 8.0 + 5.0 - vec2(0.3, 0.4) * t_), noise2(q / 7.0 + 9.0 + vec2(-0.35, 0.3) * t_) - noise2(q / 7.0 + 19.0 + vec2(0.25, -0.4) * t_));
            for (int k = 0; k < 2; k++) {   // drips from the vault
                vec2 c = q / 46.0 + float(k) * 0.5, cell = floor(c), f = fract(c) - 0.5;
                float own = hash2(cell + 31.0 * float(k)), age = fract(0.31 * t_ + own) * 3.2, d = length(f - 0.4 * (vec2(own, fract(7.0 * own)) - 0.5));
                if (age < 1.0 && own > 0.5)
                    g += f / max(d, 0.03) * 0.42 * (1.0 - age) * exp(-pow((d - 0.34 * age) * 30.0, 2.0));
            }
            for (int k = 0; k < uStands && k < 16; k++) {   // and about whoever stands in it
                vec2 d2 = q - uStand[k].xz;
                float d = length(d2 * vec2(1.0, 1.3));
                if (d < 34.0)
                    g += d2 / max(d, 1.0) * 0.14 * sin(d * 0.75 - 5.0 * t_) * (1.0 - d / 34.0);
            }
            n = normalize(mix(n, vec3(g.x, 1.0, g.y), is));
            col = mix(col, mix(max(col, 0.30 * uMasonry) * vec3(0.66, 0.88, 0.86) + 0.012, mix(vec3(0.045, 0.095, 0.095), 0.22 * uMoss, 0.7 * uRock.y), 0.62 * deep_), is);
            col += 0.05 * uMasonry * smoothstep(0.10, 0.03, deep_) * smoothstep(0.0, 0.03, deep_);   // the line it leaves at its edge
            polish = mix(polish, 2.4, is);
        }
    }
#endif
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
    if (uLowSun > 0.5 && (obj || n.y < 0.6))   // the sun is behind them: what the sky about gives, warm where it reaches round
        rel = mix(vec3(0.74, 0.74, 0.84), vec3(1.06, 0.98, 0.88), obj ? 0.45 + 0.55 * shade : 0.25 * shade);
    else if (uLowSun > 0.5)   // and on the ground gold, where it gets through
        rel = mix(vec3(0.60, 0.60, 0.76), mix(vec3(1.50, 1.28, 0.98), vec3(1.10, 1.15, 1.25), smoothstep(0.0, 0.12, col.b - col.r)), smoothstep(0.15, 0.85, vis));
#if !defined(WORLD_MAP) && !defined(MODEL)
    if (obj && above_ < 98.0) {
        // The place's dimness, the ground's color thrown back up at it, most
        // at its feet, and the shade where they meet.
        float low = exp(-above_ / 11.0);
        rel *= 1.0 - 0.40 * stood.w;
        rel *= mix(vec3(1.0), stood.rgb, 0.16 + 0.26 * low);
        rel *= 1.0 - 0.32 * exp(-above_ / 5.0);
        vec2 from = L.xz / max(length(L.xz), 0.01);   // (and the side away from the light is its own shade)
        rel *= mix(vec3(0.74, 0.77, 0.86), vec3(1.0), smoothstep(-0.55, 0.35, n.x * from.x + 0.35 * n.z));
    } else if (!obj && n.y > 0.6 && uFeet > 0) {   // and on the ground, under them
        float dark_ = 0.0;
        for (int k = 0; k < 16; k++) {
            if (k >= uFeet)
                break;
            vec3 d = vWorld - uFoot[k].xyz;
            if (abs(d.y) < 6.0) {
                vec2 q = d.xz / vec2(0.62 * uFoot[k].w + 2.0, 4.2 + 0.12 * max(uFoot[k].w - 30.0, 0.0));
                dark_ = max(dark_, exp(-1.1 * dot(q, q)));
            }
        }
        rel *= 1.0 - 0.42 * dark_;
    }
#endif
    vec3 lit = col * rel * uTint * (1.0 - uRoom.x * (obj ? 0.85 : 1.0));
#if !defined(WORLD_MAP) && !defined(MODEL)
    if (uWindow.x > 0.0) {   // what is near the window, and the floor it lights, have the most of it
        vec2 q = vec2(at_.x, at_.z - at_.y), w = (q - uWindow.xy) / vec2(78.0, 92.0), f = (q - uWindow.zw) / vec2(62.0, 44.0);
        float near_ = max(exp(-1.1 * dot(w, w)), 0.9 * exp(-1.2 * dot(f, f)));
        lit *= mix(vec3(0.68, 0.64, 0.72), vec3(1.08, 1.03, 0.94) * uSun * 1.08, clamp(near_ * 1.15 + (obj ? 0.45 : 0.0), 0.0, 1.0));
    }
    if (uYard.z > 0.0 && vWorld.z > uYard.y - 2.0) {   // moonlight between slow clouds, less of it to the sides and the front
        vec2 q = vWorld.xz * 0.011 + vec2(uYard.w * 0.05, uYard.w * 0.021);
        float veil_ = 0.5 + 0.25 * (sin(q.x * 1.7 + 1.3 * sin(q.y * 1.1)) + sin(q.y * 2.3 + 1.1 * sin(q.x * 0.9 + 2.0)));
        float off_ = length(vec2((vWorld.x - uYard.x) / 190.0, (vWorld.z - uYard.y) / 170.0));
        vec3 night = mix(vec3(0.40, 0.47, 0.60), vec3(0.64, 0.72, 0.86), smoothstep(0.2, 0.85, veil_)) * (1.0 - 0.38 * smoothstep(0.45, 1.25, off_));
        lit *= mix(vec3(1.0), obj ? mix(night, vec3(1.0), 0.62) : night, uYard.z);
    }
#endif
    if (uLamps > 0) {
        vec3 stone = mix(col, vec3(dot(col, vec3(0.3, 0.55, 0.15))) * 1.1, obj ? 0.0 : uWarm);
        lit += (stone + 0.045) * lampsAt(at_, n, obj) * (obj && uFeet > 0 ? 1.02 : 1.3) * uRoom.z;   // (dark ground too)
#if !defined(WORLD_MAP)
        if (uSewer > 0.5)
            lit += (stone + 0.02) * thrownBack(at_, obj ? vec3(0.0, 0.5, 0.8) : n) * uRoom.z;
#endif
        paint_ *= 3.0 / (1.0 + 2.2 * paint_.b);   // (far from it too, no more close by)
        float much = clamp(paint_.b, 0.0, 1.0);
        if (much > 0.0) {
            float art = dot(col, vec3(0.3, 0.55, 0.15));
            lit *= mix(vec3(1.0), vec3(0.34, 0.56, 1.0), (obj ? 0.42 : 0.9) * much);
            lit += (0.04 + art) * paint_ * (obj ? 0.45 : 1.15);
        }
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
    if (ni == 7) {   // water: glints that twinkle, each a soft point somewhere in its cell
        vec2 cell = floor(vWorld.xz / 9.0);
        float h = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453), h2 = fract(h * 91.7);
        vec2 q = vWorld.xz - 9.0 * cell - 2.5 - 4.0 * vec2(h2, fract(h * 37.3));
        float tw = pow(max(sin(uTime * 1.7 + h * 40.0), 0.0), 24.0) * step(0.55, fract(h * 7.31));
        tw *= 1.4 * exp(-dot(q * vec2(0.8, 1.3), q * vec2(0.8, 1.3)));
        lit += vec3(0.22, 0.26, 0.3) * tw * shade * 0.4 * (obj ? 1.0 : texture(uFlow, mod(vWorld.xz, vec2(1536.0, 1024.0)) / 2048.0).g);
    }
#endif
#ifndef MODEL
#ifdef WORLD_MAP
    if (ni == 7) {
        vec2 sea = obj ? vec2(0.0, 1.0) : texture(uFlow, mod(vWorld.xz, vec2(1536.0, 1024.0)) / 2048.0).rg;   // the shore, how lively
        sea.y *= obj ? 1.0 : (1.0 - smoothstep(0.50, 0.62, dot(col, vec3(0.3, 0.6, 0.1)))) * (1.0 - smoothstep(0.04, 0.12, col.r - col.b));   // (not ice, a bridge)
        vec3 wet = waterLit(col, lit, shade, L, 5.0);
        float murk = obj ? 0.0 : (1.0 - smoothstep(0.10, 0.20, dot(col, vec3(0.3, 0.6, 0.1)))) * (1.0 - smoothstep(0.06, 0.11, col.b - col.r));   // (a blue one is left as it is)
        if (murk > 0.0) {   // a deep sea under a dark sky: nothing is drawn there, so its swell is what one sees
            vec2 p_ = floor(vWorld.xz * 2.0) * 0.5;
            float t_ = uSky.y, bend = 9.0 * noise2(p_ / 46.0 + 0.04 * t_);
            float a_ = sin(p_.y * 0.19 + 0.05 * p_.x + bend - 0.55 * t_), b_ = sin(p_.y * 0.41 - 0.11 * p_.x + 1.7 * bend + 0.8 * t_);
            float swell_ = 0.5 + 0.5 * (0.7 * a_ + 0.3 * b_), broad = noise2(p_ / 120.0 - 0.03 * t_);
            float crest = smoothstep(0.80, 0.97, swell_) * smoothstep(0.38, 0.68, noise2(p_ / 19.0 + vec2(0.22, 0.05) * t_));
            vec3 sea_ = mix(vec3(0.030, 0.062, 0.110), vec3(0.115, 0.225, 0.310), swell_ * (0.45 + 0.75 * broad));
            wet = mix(wet, sea_ * (0.7 + 2.2 * dot(wet, vec3(0.3, 0.6, 0.1)) / 0.12 * 0.3) + vec3(0.34, 0.46, 0.54) * crest * (0.5 + 0.5 * shade), 0.92 * murk);
        }
        if (!obj)   // surf along the coast
            wet = foamLit(wet, shade, 0.0, sea.x);
        lit = mix(lit, wet, sea.y);
    }
#else
    vec4 w = vec4(0.5, 0.5, 0.0, 1.0);
    if (!obj && (vTile & (1u << 24)) == 0u && uSky.z > 0.0 && uSewer < 0.5)
        w = waterAt();
    float d = (1.0 - w.w) * 32.0 - 4.0;   // px to the bank, the art's own; less than 0: on land
    if (d > -0.5) {   // (whatever the tile is)
        // One water: standing, running, bending over an edge, falling, by how
        // steep it lies there; towards the bank it goes over into the plain art.
        float speed = length(w.xy), fall = vRound.x > 1.5 ? smoothstep(0.15, 0.85, vRound.x - 2.0) : 0.0;
        float run = max(smoothstep(0.1, 0.55, speed), smoothstep(0.0, 0.25, fall));
        float inside = smoothstep(-0.5, 0.6, d);
        float all_ = 0.0;
        vec3 plain = lit, wet = lit, dry_ = lit, own_ = col;
        float deep = 2.0 + 10.0 * smoothstep(0.0, 26.0, d);
        if (run < 1.0)
            wet = waterLit(col, lit, shade, L, deep);
        if (run > 0.0) {
            vec2 dir = normalize(mix(w.xy / max(speed, 0.01), vec2(0.0, 1.0), max(fall, speed < 0.05 ? 1.0 : 0.0)) + vec2(0.0, 1e-4));
            // (a fall's own colors, in broad threads: its tiles' never quite meet)
            float x = floor(vWorld.x * 2.0) * 0.5, thread = 0.65 * noise2(vec2(x * 0.13, vWorld.y * 0.006)) + 0.35 * noise2(vec2(x * 0.37 + 9.0, vWorld.y * 0.011));
            vec3 sheet = mix(vec3(0.34, 0.42, 0.44), vec3(0.86, 0.88, 0.90), smoothstep(0.46, 0.66, thread));
            sheet = mix(sheet, col, 0.15);
            float water = 1.0 - smoothstep(0.17, 0.25, col.r - col.b);
            all_ = smoothstep(0.3, 0.9, fall) * water;
            col = mix(col, sheet, all_);
            plain = mix(plain, col * rel * uTint, all_);
            vec3 flow = flowLit(col * uTint, shade, L, dir, max(speed, fall), fall, w.z * fall);
            if (fall < 1.0) {   // (its bed shows through less, and shakes)
                vec2 g = 0.35 * vec2(noise2(vWorld.xz / 5.0 - dir * uSky.y * 3.0), noise2(vWorld.xz / 5.0 + 9.0 - dir * uSky.y * 3.0)) - 0.17;
                flow += bedLight(col, shade, g, deep) * 0.75 * (1.0 - fall);
            }
            wet = mix(wet, flow, run);
        }
        // (shallow at the edge: it shows the less there)
        lit = mix(plain, wet, max(inside * (0.45 + 0.55 * smoothstep(0.0, 6.0, d)), all_));
        lit = mix(lit, foamLit(lit, shade, w.z, w.w), (1.0 - fall) * inside);
        // (wood lies over the water, each plank of it)
        float land = (1.0 - smoothstep(0.0, 0.3, fall)) * smoothstep(0.08, 0.14, tex.r - tex.b) * smoothstep(1.7, 2.2, tex.r / max(tex.b, 0.01)) * (1.0 - step(0.01, uRock.y + uRock.w));
        // (and the rock at a fall's side is none of it, however far its last tile reaches round)
        land = max(land, max(smoothstep(0.0, 0.3, fall), smoothstep(0.02, 0.15, w.z)) * (1.0 - smoothstep(6.0, 12.0, d)) * smoothstep(0.04, 0.09, tex.r - tex.b));
        lit = mix(lit, dry_, land);
        col = mix(col, own_, land);
    }
#endif
#endif
#ifdef WORLD_MAP
    float sea_ = 0.0;
    if (!obj && ni != 7) {
        vec4 by = texture(uFlow, mod(vWorld.xz, vec2(1536.0, 1024.0)) / 2048.0);
        sea_ = smoothstep(0.005, 0.03, by.a) * smoothstep(0.52, 0.72, n.y) * smoothstep(0.34, 0.44, col.r) *
               (1.0 - smoothstep(0.46, 0.60, col.g / max(col.r, 0.01))) * (1.0 - smoothstep(0.12, 0.22, col.b)) * step(0.01, uSky.w);
        if (sea_ > 0.0) {
            vec3 c = lavaSea(floor(mod(vWorld.xz, vec2(1536.0, 1024.0)) * 2.0) * 0.5, by.r, uSky.y);
            lit = mix(lit, c * (0.90 + 0.10 * shade), sea_);
        }
    }
    if (!obj) {
        vec2 near_ = texture(uFlow, mod(vWorld.xz, vec2(1536.0, 1024.0)) / 2048.0).ba;   // frozen land, fire
        // Flat snow and ice are a little polished: the sky in them, in patches, and the low sun.
        float ice = near_.x * smoothstep(0.93, 0.99, ni == 7 ? 1.0 : n.y) * smoothstep(0.50, 0.68, dot(col, vec3(0.3, 0.55, 0.15))) * uSky.z;
        if (ice > 0.0) {
            vec2 g = vec2(noise2(vWorld.xz / 9.0), noise2(vWorld.xz / 9.0 + 31.0)) - 0.5;
            vec3 V = normalize(uEye - vWorld), m = normalize(vec3(0.16 * g.x, 1.0, 0.16 * g.y));
            float polish = smoothstep(0.34, 0.66, 0.65 * noise2(vWorld.xz / 34.0 + 5.0) + 0.35 * noise2(vWorld.xz / vec2(11.0, 7.0)));
            vec3 R = reflect(-V, m);
            lit = mix(lit, vec3(0.50, 0.68, 0.90) * (0.72 + 0.28 * shade), ice * polish * (0.20 + 0.5 * pow(1.0 - max(dot(m, V), 0.0), 3.0)));
            lit += vec3(0.30, 0.29, 0.25) * ice * polish * shade * pow(max(dot(R, L), 0.0), 18.0);
        }
        // (not the lava: it has its own light, below)
        float rock = 1.0 - smoothstep(0.45, 0.60, col.r) * (1.0 - smoothstep(0.42, 0.55, col.g / max(col.r, 0.01)));
        lit += (col + 0.02) * vec3(0.60, 0.17, 0.03) * rock * near_.y * (0.75 + 0.18 * sin(uSky.y * 1.3) + 0.12 * sin(uSky.y * 3.1 + 1.0)) * uSky.w;
    }
#endif
#if !defined(WORLD_MAP) && !defined(MODEL)
    if (uLava > 0.0 && !(!obj && ((vTile >> 15u) & 7u) >= 3u && (vTile & (1u << 30)) != 0u))   // (not the lava, the sky)
        lit = lit * mix(1.0, 0.86, uLava) + (mix(col, vec3(dot(col, vec3(0.3, 0.55, 0.15))) * 1.1, obj ? 0.0 : 0.5) + 0.03) *
              vec3(1.50, 0.56, 0.12) * lavaFrom(at_, n, obj) * uLava * (1.0 + 0.06 * sin(uSky.y * 1.7) + 0.04 * sin(uSky.y * 4.3));
#endif
#ifndef MODEL
    if (fig_) {
        // The place has said how bright the figure is, and in what hue. Its
        // shape: how much light each pixel takes against a flat one, in five
        // steps as if drawn, and one more where it shines.
        const vec3 LUM = vec3(0.3, 0.59, 0.11);
        float day = 1.0 - 0.85 * uRoom.x, amb_ = dot(uAmbient * uTint, LUM) * day, sun_ = dot(uKey * uTint, LUM) * shade * day * (1.0 - 0.75 * figDark);
        // (from further round than the sun is: one that shines in the face shows no shape)
        vec3 side_ = normalize(L - 0.62 * max(dot(L, figV), 0.0) * figV + vec3(0.0, 0.10, 0.0));
        // (half of what comes from all about comes from the sun's side of the sky)
        vec3 f = vec3(amb_ * 0.34 * (0.45 + 0.55 * figN.y), 0.0, amb_ * 0.20) +
                 (0.62 * amb_ + 1.6 * sun_) * figureLight(side_) + 1.02 * uRoom.z * figLamps;
        f.y *= max(smoothstep(0.45, 0.75, figMetal), figGloss);   // metal and what is wet or hard: cloth, skin and hair are matt
        f.x /= 1.0 - 0.40 * figMetal;   // (metal: its shine makes up for the rest)
        // Metal shows what is about it: a band of the sky above, the dark ground below, lightning.
        float sky_ = 0.0, struck_ = 0.0;
        if (figMetal > 0.5) {
            vec2 way_ = vec2(dot(figN, vec3(1.0, 0.0, 0.0)), dot(figN, vec3(0.0, figV.z, -figV.y)));
            sky_ = smoothstep(0.30, 0.42, way_.y) * (1.0 - smoothstep(0.62, 0.76, way_.y));
            f.x += (0.26 * sky_ - 0.14 * smoothstep(-0.25, -0.55, way_.y)) * f.z;
            struck_ = uStrike.w * figureLight(normalize(uStrike.xyz + 0.8 * figV)).y;
            f.y += struck_;
        }
        // (a third of the light's hue stays out of it: fair hair in blue light is no green)
        lit = mix(lit, col * (dot(lit, LUM) / max(dot(col, LUM), 0.03)), 0.35 * min(uFigures, 1.0));
        float art = max(dot(col, LUM), 0.10), form = (f.x + 0.5 * f.y / art) / max(f.z, 0.02);
        float kind = surf.a * 255.0;
        if (kind > 250.0)          // the line
            lit *= 0.30;
        else if (kind > 210.0)     // it gives light itself
            lit = figKind > 4u ? (figKind == 5u ? vec3(1.0, 0.13, 0.05) : vec3(0.22, 0.78, 1.0)) * (0.35 + 1.5 * dot(tex.rgb, LUM)) * uAwake * 1.25 +
                                     vec3(0.9) * smoothstep(0.45, 0.8, dot(tex.rgb, LUM)) * uAwake * 0.6
                               : max(lit, tex.rgb * 1.5 + 0.06);
        else {
            form = form < 0.33 ? 0.34 : form < 0.56 ? 0.50 : form < 0.82 ? 0.72 : form < 1.16 ? 1.0 : figMetal > 0.5 ? 1.20 : 1.06;
            lit *= mix(1.0, form, uFigures);
            float lamp_ = dot(lit, LUM) / max(dot(col, LUM), 0.03);
            if (f.y > 0.30 * max(f.z, 0.02))
                lit = mix(lit, vec3(1.0, 0.94, 0.87) * min(lamp_, 1.05), (0.34 - 0.12 * figGloss) * uFigures);
            // (what burns beside it, in its own color, in two steps)
            vec3 glow_ = 1.02 * uRoom.z * figGlow + vec3(0.72, 0.86, 1.0) * struck_;
            float most_ = max(glow_.r, max(glow_.g, glow_.b));
            if (most_ > 0.10)
                lit = mix(lit, glow_ / most_ * max(lamp_, 0.85) * (0.40 + 1.0 * art), (most_ > 0.32 ? 0.62 : 0.30) * uFigures);
        }
    }
#endif
#if !defined(WORLD_MAP) && !defined(MODEL)
    lit *= 1.0 - craftShade;
    if (fig_ && !obj && uCraft.x < 0.9)   // (white, in a dark hall)
        lit = min(lit, vec3(1.0)) * uCraft.x * (1.0 - 0.35 * figDark);
    if (fig_ && !obj && uCraft.y > 0.0) {   // over a sea of fire: dark against it, its rims burn, some light left in its middle
        float off_ = length(surf.xy * 255.0 - 128.0) / 127.0;
        float rim_ = off_ > 0.62 ? 1.0 : off_ > 0.44 ? 0.45 : 0.0, mid_ = off_ < 0.16 ? 1.0 : off_ < 0.30 ? 0.5 : 0.0;
        float beat_ = 0.92 + 0.08 * sin(uSky.y * 7.0 + 0.03 * mid.x) * sin(uSky.y * 11.3 + 0.05 * mid.z);
        lit *= mix(vec3(0.34, 0.27, 0.26), vec3(0.66, 0.58, 0.52), mid_);
        lit = mix(lit, uCraft.yzw * beat_ * (0.55 + 0.75 * dot(col, vec3(0.3, 0.59, 0.11))), 0.80 * rim_);
    }
#endif
    float molten = 0.0;              // (as bright as it likes, whatever the art under it)
#if !defined(WORLD_MAP) && !defined(MODEL)
    if (uLava > 0.0 && !obj && ((vTile >> 15u) & 7u) == 3u) {
        // All of the lava's tiles, black skin too: red over green; its stones are grey.
        float in_ = smoothstep(1.15, 1.5, tex.r / max(tex.g, 0.01)) * smoothstep(0.08, 0.12, tex.r) * uLava;
        vec2 p = floor(vec2(vWorld.x, vWorld.z - vWorld.y) * 2.0) * 0.5;
        float art = smoothstep(0.70, 0.78, 0.70 * noise2(p / 18.0 + 0.045 * uSky.y) + 0.30 * noise2(p / 7.0 - 0.050 * uSky.y + 7.0));
        vec3 own = col * (1.05 + 0.25 * smoothstep(0.3, 0.6, col.r));
        lit = mix(lit, mix(lavaSea(p, 0.3, uSky.y) * 0.94, own, 0.75 * art), in_);   // (the art: three quarters at most)
        molten = in_ * (1.0 - 0.75 * art);
    }
#endif
    // Lava lights itself, in slow pulses that wander over it.
    float hot = obj ? 0.0 : smoothstep(0.55, 0.7, col.r) * (1.0 - smoothstep(0.4, 0.46, col.g / max(col.r, 0.01))) *
                            (1.0 - smoothstep(0.05, 0.09, col.b));
#ifdef WORLD_MAP
    hot *= 1.0 - sea_;
#endif
    if (hot > 0.0)
        lit = mix(lit, col * (1.02 + 0.2 * noise2(floor(vWorld.xz) / 14.0 + vec2(0.3, 0.2) * uSky.y) +
                              0.1 * sin(uSky.y * 1.3)), hot * uSky.w);
    // The sun through the windows, where it falls.
    if (uWins > 0) {
        float b = beamAt(at_);
        if (b > 0.01)   // (the sun is far: its shadows stay clear)
            b *= pastThem(at_, -normalize(uBeam) * 200.0, 6.0, obj);
        lit += (col * 0.95 + 0.03) * uBeamCol * b *
               (obj ? 0.7 * clamp(0.6 * dot(n, -normalize(uBeam)) + 0.4, 0.0, 1.0) : max(dot(n, -normalize(uBeam)), 0.0) + 0.1);
    }

#if !defined(WORLD_MAP) && !defined(MODEL)
    lit += shines * (1.0 - smoothstep(0.0, 0.05, deep_));
    if (uDepths > 0.5 && !obj && vWorld.y < -30.0) {
        vec2 q = vWorld.xz + vec2(7.0, 2.5) * uSky.y;
        float mist = smoothstep(0.38, 0.80, 0.55 * noise2(q / 46.0) + 0.30 * noise2(q / 19.0 + 7.0) + 0.15 * noise2(q / 8.0 - vec2(0.3, 0.1) * uSky.y));
        lit = lit * mix(0.50, 0.30, mist) + 0.050 * mix(vec3(0.95, 0.72, 1.20), vec3(0.60, 0.85, 1.30), smoothstep(0.9, 1.4, uKey.b / max(uKey.r, 0.01))) * (0.15 + 1.6 * mist);
    }
    if (deep_ > 0.0)   // mist lies on it
        lit += (0.5 * uHaze + 0.03) * smoothstep(0.0, 0.3, deep_) * 0.42 * smoothstep(0.40, 0.80, 0.6 * noise2(vWorld.xz / 31.0 + vec2(0.11, 0.04) * uSky.y) + 0.4 * noise2(vWorld.xz / 13.0 - vec2(0.09, 0.05) * uSky.y));
    if (polish >= 0.0) {   // flames and the far light in the floor
        vec3 V = normalize(uEye - vWorld), m = normalize(mix(vec3(0.0, 1.0, 0.0), n, mix(0.42, 1.0, step(0.001, deep_)))), R = reflect(-V, m), sum = vec3(0.0);
        for (int k = 0; k < 12; k++) {
            if (k >= uLamps)
                break;
            vec3 to = uLampPos[k] - vWorld;
            float d_ = max(length(to), 1.0), f_ = max(1.0 - d_ / (1.5 * uLampEtc[k].x), 0.0), s_ = max(dot(R, to / d_), 0.0);
            sum += step(dot(uLampDir[k], uLampDir[k]), 0.25) * uLampCol[k] * f_ * (0.60 * pow(s_, 90.0) + 0.16 * pow(s_, 14.0));
        }
        float fres = pow(1.0 - max(dot(m, V), 0.0), 2.0);
        lit += (0.35 + 0.65 * polish) * max(max(uStone.x, uMetal.x), 0.8 * uRock.x) * (sum * (0.35 + 1.4 * col) * uRoom.z + uKey * uTint * shade * (0.10 * pow(max(dot(R, L), 0.0), 10.0) + 0.07 * fres));
        lit += step(0.001, deep_) * smoothstep(0.0, 0.16, deep_) * (0.20 + 0.9 * fres) * (0.55 * uMasonry + 0.55 * uHaze + 0.03) * uTint * (0.35 + 0.8 * smoothstep(-0.10, 0.16, m.x + m.z));
    }
    for (int k = 0; k < 8 && uPuddle.w > 0.0 && !obj; k++) {   // it is night behind the windows too
        if (k >= uWins)
            break;
        vec4 w = uWin[k];
        vec2 in_ = smoothstep(vec2(-5.0), vec2(1.0), min(at_.xy - w.xz, w.yw - at_.xy));
        float bright = smoothstep(0.35, 0.75, dot(col, vec3(0.3, 0.55, 0.15)));
        lit *= mix(vec3(1.0), mix(vec3(0.62, 0.66, 0.82), vec3(0.16, 0.24, 0.50), bright), in_.x * in_.y * uPuddle.w * (1.0 - smoothstep(1.5, 4.0, abs(at_.z - uWinZ[k]))));
    }
    if (uPuddle.x > 0.0 && !obj && n.y > 0.55 && ni != 7 && (vTile & (1u << 24)) == 0u) {   // after rain: the ground darker, water where it lies low
        vec2 q = at_.xz;
        float low = 0.60 * noise2(q / 37.0 + 3.0) + 0.28 * noise2(q / 15.0 + 11.0) + 0.12 * noise2(q / 5.0);
        float up = smoothstep(0.90, 0.985, n.y), is = smoothstep(0.0, 0.045, low - 1.0 + 0.44 * uPuddle.x) * up;
        is *= 1.0 - 0.9 * smoothstep(0.0, 0.07, col.g - max(col.r, col.b));   // (grass drinks it)
        lit *= 1.0 - 0.24 * uPuddle.x * up;
        if (is > 0.0) {
            vec3 V = normalize(uEye - vWorld);
            vec2 g = 0.05 * (vec2(noise2(q / 6.0 + 0.5 * uSky.y), noise2(q / 6.0 + 9.0 - 0.45 * uSky.y)) - 0.5);
            for (int k = 0; k < 2 && uPuddle.y > 0.05; k++) {   // rings where drops hit it
                vec2 c = q / 9.0 + float(k) * 0.5, cell = floor(c), f = fract(c) - 0.5;
                float own = hash2(cell + 31.0 * float(k)), t = fract(1.3 * uSky.y + own), d = length(f - 0.3 * (vec2(own, fract(7.0 * own)) - 0.5));
                g += f / max(d, 0.05) * 0.35 * uPuddle.y * (1.0 - t) * exp(-pow((d - 0.42 * t) * 22.0, 2.0));
            }
            vec3 m = normalize(vec3(g.x, 1.0, g.y)), R = reflect(-V, m);
            vec3 sky = mix(vec3(0.34, 0.42, 0.52), vec3(0.72, 0.82, 0.92), clamp(R.y * 1.1 + 2.2 * (g.x + g.y) + 0.35 * noise2(q / 23.0 + R.xz * 2.0), 0.0, 1.0)) * uTint * rel;
            float fres = 0.22 + 0.50 * pow(1.0 - max(dot(m, V), 0.0), 2.0);
            lit = mix(lit, mix(lit * 0.55, sky, fres), is) + vec3(1.0, 0.95, 0.85) * uKey * pow(max(dot(R, L), 0.0), 90.0) * 0.5 * shade * is;
        }
    }
#endif
#ifndef WORLD_MAP
    if (uShafts > 0) {
        vec3 here = at_;
#ifndef MODEL
        if (uMirror.x > 0.5)   // (a shaft falls once, not in the picture too)
            here.x = uMirror.y - at_.x;
#endif
        float b = shaftAt(here, uSky.y);
        if (b > 0.01) {
            if (uShaftAmt[0].w > 1.5) {   // a beam's line over whatever is there, and the red light about it
                lit += uShaftCol * (0.95 * b * b + 0.35 * b) * (0.35 + 0.65 * smoothstep(0.0, 0.5, max(max(col.r, col.g), col.b)));
                b = 0.0;
            } else
            b *= pastThem(at_, uShaftDir * 200.0, 6.0, obj);
            lit += (pow(col, vec3(0.85)) * 0.95 + 0.012 * smoothstep(0.0015, 0.006, max(col.r, max(col.g, col.b)))) * uShaftCol * b * (1.0 - 0.72 * dot(col, vec3(0.3, 0.6, 0.1))) *
                   (obj ? 0.7 * clamp(0.6 * dot(n, uShaftDir) + 0.4, 0.0, 1.0) : (max(dot(n, uShaftDir), 0.0) + 0.08) * mix(0.22, 1.0, smoothstep(0.25, 0.85, n.y)));   // (a wall is only grazed)
        }
    }
#endif
#ifdef WORLD_MAP
    if (uFire.w > 0.0 && ((vTile >> 20u) & 7u) != 5u) {
        vec3 to = uFire.xyz - vWorld;
        float far = length(to * vec3(1.0, 1.0, 1.25)), by = obj ? 0.5 : clamp(0.45 + 0.8 * dot(n, to / max(far, 1.0)), 0.0, 1.25);
        float near_ = 1.0 - smoothstep(0.0, 135.0, far);
        lit += (pow(col, vec3(0.62)) * 0.62 + 0.012) * vec3(1.0, 0.43, 0.13) * (near_ * near_ * 2.5 * by * uFire.w);
    }
#endif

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
        vec4 f = texture(uMath, clamp(sp, vec2(0.004), vec2(0.996)));   // a: the light a spot keeps (0.5: none; under it, turned to its opposite)
        f.a = clamp((f.a * 255.0 - 128.0) / 127.0, -1.0, 1.0);
        if ((uFight > 0.0 || uMathFoot > 0.0) && !obj) {   // what hides the place hangs before it: its shape doesn't climb over things
            vec3 q = uEye + (vWorld - uEye) * clamp((uEye.y - uCam.z) / max(uEye.y - vWorld.y, 1.0), 0.5, 2.0);
            vec2 s = vec2(q.x - uCam.x, q.z - q.y - uCam.y) / vec2(256.0, 224.0);
            vec4 f2 = texture(uMath, clamp(s, vec2(0.004), vec2(0.996)));
            f2.a = clamp((f2.a * 255.0 - 128.0) / 127.0, -1.0, 1.0);
            float over = 1.0 - smoothstep(0.15, 0.45, min(abs(f.a), abs(f2.a)));
            if (uMathFoot > 0.0) {   // (a beam from above stands where it comes down)
                // (facing the eye, as who stands there does)
                vec3 at = vec3(uEye.x, uCam.z, uMathFoot + uCam.y + uCam.z), to = normalize(at - uEye), ray = vWorld - uEye;
                q = uEye + ray * (dot(at - uEye, to) / max(dot(ray, to), 1.0));
                s = vec2(q.x - uCam.x, uMathFoot - dot(q - at, vec3(0.0, -to.z, to.y))) / vec2(256.0, 224.0);
                f2 = texture(uMath, clamp(s, vec2(0.004), vec2(0.996)));
                f2.a = clamp((f2.a * 255.0 - 128.0) / 127.0, -1.0, 1.0);
                over = smoothstep(0.1, 0.3, max(max(f.r, f2.r), max(max(f.g, f2.g), max(f.b, f2.b))) * 2.0 - 1.004);
            }
            f = mix(f, f2, over);
            sp = mix(sp, s, over);
        }
        vec2 out_ = max(-sp, sp - 1.0);   // (a shape ends with the picture; what tints all of it goes on)
        float off = smoothstep(0.0, 0.05, max(out_.x, out_.y)) * (1.0 - smoothstep(0.3, 0.6, f.a));
        f = mix(f, vec4(vec3(0.502), 1.0), off);
        vec3 m = (f.rgb * 2.0 - 1.004) * uMathAmt;
        m *= step(vec3(0.012), abs(m));
        if (obj && uFight > 0.0 && (vTile & (1u << 31)) != 0u && f.a > 0.5)   // S3D_SUNK
            discard;
        if (obj && !painted)
            lit += col * m * (m.r + m.g + m.b > 0.0 ? 1.1 * clamp(0.5 + 0.7 * n.y, 0.0, 1.0) : 0.6);
        else
            lit = max(lit * mix(1.0, f.a, uMathAmt) + max(m, vec3(0.0)), vec3(0.0));
        more = max(m.r, max(m.g, m.b));
        lit *= obj ? 0.5 + 0.5 * uKeep.rgb : uKeep.rgb;
    }
    if ((vTile & (1u << 28)) != 0u)   // it gives light itself (S3D_SHINE)
        lit = obj && uFight > 0.0 ? pow(col, vec3(0.72)) : col;   // (a spell's dim parts too)

#if !defined(MODEL) && !defined(WORLD_MAP)
    // A lamp, a button, a screen in a machine's art (the rule of
    // scene3d_panels.h): lit in any dark, one here and there slowly blinking.
    if (!obj && uPanels > 0.0) {
        float hi = max(tex.r, max(tex.g, tex.b)), lo = min(tex.r, min(tex.g, tex.b));
        float on = smoothstep(0.42, 0.56, hi) * smoothstep(0.48, 0.62, (hi - lo) / max(hi, 0.01)) * (tex.r >= tex.g && tex.g > 0.45 * tex.r && tex.b < tex.g ? 0.0 : 1.0);
        vec2 which = floor(vec2(vWorld.x, vWorld.y + 0.7 * vWorld.z) / 6.0);
        float h = hash2(which), t = uSky.y * (0.35 + 0.5 * hash2(which + 9.0)) + 7.0 * h;
        on *= uPanels * (h > 0.72 ? 1.0 - 0.45 * smoothstep(0.45, 0.55, fract(t)) * (1.0 - smoothstep(0.92, 1.0, fract(t))) : 1.0);
        lit = max(lit, tex.rgb * mix(0.9, 1.12, h) * on + lit * (1.0 - on));
    }
#endif

    // Struck: a burst of light from before it, strongest in its middle, on
    // its own colors: its darks stay dark enough to see what it is.
    float struck = 0.0;
#ifndef MODEL
    if (obj && (vTile & (3u << 29)) == (3u << 29)) {
        struck = 1.0;
        lit = lit * 1.15 + pow(col, vec3(0.75)) * vec3(0.85, 0.78, 0.62) + vec3(0.09, 0.075, 0.05);
    }
#endif

    // The art stays the art: light makes a pixel no brighter than white
    // paint would be there, eased, and all of its color the same, so the
    // picture's own steps and hues never wash out.
    float gate = 1.0;         // what a gate leaves of the light of all behind it
#ifndef WORLD_MAP
    for (int k = 0; k < 6; k++) {
        if (k >= uMarks)
            break;
        float is = uMarkHow[k].x, amt = uMarkHow[k].y, R = uMark[k].w;
        vec3 to = vWorld - uMark[k].xyz;
        if (is == 5.0 && obj && uMarkHow[k].z < 0.0)      // (a gate: who comes out of it is before it)
            continue;
        if (is == 5.0) {          // a hole in the light: a black ball, and from all of its edge outwards the light goes out, softly
            vec3 C = uMark[k].xyz - uEye, ray = vWorld - uEye;
            float far_ = length(ray), s = clamp(dot(C, ray / far_), 0.0, far_), d = length(C - ray / far_ * s) / max(R, 1.0);
            vec3 off_ = (ray / far_ * s - C) / max(R * d, 0.01);
            float flow = 0.5 * (noise2(off_.xy * 2.6 + vec2(0.0, 1.9 * d + 0.9 * uMarkHow[k].w)) + noise2(off_.zy * 2.6 + vec2(7.0, 1.9 * d + 0.9 * uMarkHow[k].w))) - 0.5;   // (its reach wavers: what light is left runs in)
            float halo = exp(-max(d - 0.97, 0.0) * max(R, 14.0) / 30.0 * (1.0 + 0.7 * flow)), body = 1.0 - smoothstep(0.90, 1.02, d + 0.05 * flow);
            lit = mix(lit, dot(lit, vec3(0.3, 0.55, 0.15)) * vec3(0.80, 0.68, 1.05), 0.6 * halo * amt);
            lit *= 1.0 - amt * (obj ? 0.42 * halo : mix(0.93 * halo, 1.0, body));
            if (uMarkHow[k].z < 0.0)
                gate *= 1.0 - amt * (1.0 - smoothstep(0.90, 1.16, d + 0.05 * flow));
            continue;
        }
        if (is == 3.0) {          // the dark drinks the light about it, off all there is
            // (a soft halo, deepest at it; what light there is runs inwards in strands, and goes out)
            float d = length(to * vec3(1.0, 0.8, 1.0)) / max(R, 1.0) + 0.001, halo = amt * exp(-0.85 * d * d), l = log(d);
            vec2 way = to.xz / max(length(to.xz), 0.5);
            float strand = smoothstep(0.35, 0.75, noise2(way * 5.0 + 0.9 * l + 17.0 * uMarkHow[k].z)) * (0.5 + 0.5 * sin(7.0 * l + 4.0 * uMarkHow[k].w + 7.0 * noise2(way * 3.0 + 4.0)));
            lit = mix(lit, dot(lit, vec3(0.3, 0.55, 0.15)) * vec3(0.72, 0.55, 1.10), 0.55 * halo);
            lit *= 1.0 - halo * (0.74 - 0.34 * strand * smoothstep(0.45, 0.9, d));
            continue;
        }
        if (obj || n.y < 0.5 || abs(to.y) > 14.0)
            continue;
        float way = length(to.xz) / R, rough = noise2(vWorld.xz / 9.0 + 40.0 * uMarkHow[k].z) * 0.65 + noise2(vWorld.xz / 3.5 + 7.0) * 0.35;
        if (is == 1.0) {          // wet: a puddle with a dark damp rim; it dries from the rim in
            float e = way + 0.75 * (rough - 0.5), damp = 1.0 - smoothstep(0.55, 1.05, e + 0.35 * (1.0 - amt)), pool = 1.0 - smoothstep(0.30, 0.36, e + 0.62 * (1.0 - amt));
            lit *= 1.0 - 0.42 * damp * smoothstep(0.0, 0.35, amt);
            vec3 V = normalize(uEye - vWorld);
            vec2 g = 0.10 * (vec2(noise2(vWorld.xz / 5.0 + 1.3 * uMarkHow[k].w), noise2(vWorld.xz / 5.0 + 9.0 - 1.1 * uMarkHow[k].w)) - 0.5);
            vec3 m = normalize(vec3(g.x, 1.0, g.y)), R_ = reflect(-V, m);
            vec3 sky = mix(vec3(0.20, 0.27, 0.33), vec3(0.55, 0.68, 0.78), clamp(1.1 * R_.y + 2.0 * (g.x + g.y) + 0.4 * noise2(vWorld.xz / 19.0 + R_.xz), 0.0, 1.0)) * uTint * (1.0 - uRoom.x);
            float fres = 0.20 + 0.50 * pow(1.0 - max(dot(m, V), 0.0), 2.0);
            lit = mix(lit, mix(lit * 0.70, sky, fres), 0.90 * pool) + vec3(1.0, 0.95, 0.85) * uKey * pow(max(dot(R_, normalize(uLightDir)), 0.0), 90.0) * 0.35 * pool;
            lit += vec3(0.035, 0.042, 0.046) * (smoothstep(0.26, 0.31, e + 0.62 * (1.0 - amt)) * pool);   // (its edge stands up a little)
        } else if (is == 2.0) {   // frost: white ferns of it, thinner as it melts
            float e = way + 0.7 * (rough - 0.5) + 0.55 * (1.0 - amt), fern = pow(1.0 - abs(2.0 * noise2(vWorld.xz / 2.6 + 3.0 * noise2(vWorld.xz / 7.0)) - 1.0), 3.0);
            float cold = (1.0 - smoothstep(0.35, 1.0, e)) * (0.30 + 0.70 * fern);
            lit = mix(lit, vec3(0.62, 0.76, 0.90) * (0.45 + 0.75 * dot(lit, vec3(0.3, 0.5, 0.2))), 0.72 * cold);
            lit += vec3(0.5, 0.6, 0.7) * step(0.985, hash2(floor(vWorld.xz * 1.5))) * cold * 0.6;
        } else if (is == 4.0) {   // burnt: soot, and cracks in it that still glow at first
            float e = way + 0.9 * (rough - 0.5), soot = (1.0 - smoothstep(0.25, 1.0, e)) * amt;
            lit *= 1.0 - 0.62 * soot;
            lit += vec3(1.0, 0.33, 0.07) * 0.55 * smoothstep(0.55, 1.0, amt) * (1.0 - smoothstep(0.1, 0.6, e)) * smoothstep(0.66, 0.80, noise2(vWorld.xz / 2.2 + 30.0 * uMarkHow[k].z));
        }
    }
#endif
    float full = max(col.r, max(col.g, col.b)), top = max(lit.r, max(lit.g, lit.b));
    float lim = obj ? max(full, min(0.2 + 0.92 * full, 0.86)) : max(full * 1.08, min(0.42 + 0.95 * full, 0.92));
    lim = mix(lim, 1.0, 0.8 * struck);
    float knee = min(max(max(0.65 * lim, full), 0.9 * molten), lim - 0.01);
    if (!obj || painted)
        lim = max(lim, min(full + max(more, molten), 1.0));
    if (top > knee)
        lit *= (knee + (lim - knee) * (1.0 - exp((knee - top) / (lim - knee)))) / top;

    if (edge == 1u)   // no light turns the line round a sprite
        lit = col * uTint;

    float dist = length(vWorld - uEye);
    lit = mix(lit, uFog.rgb, uFog.a * smoothstep(uMisc.y, uMisc.z, dist));
    bool nothing = uAround.w > 0.0 && !obj && distance(tex.rgb, uVoid) < 0.014;   // the void: no light, no shade
    vec3 none = uAround.rgb;
    if (nothing && uMathAmt > 0.0 && uFight < 0.5 && uKeep.w < 0.5) {   // (but a beam of light is seen before it)
        vec3 add = max(texture(uMath, clamp(sp, vec2(0.004), vec2(0.996))).rgb * 2.0 - 1.012, vec3(0.0));
        none += mix(0.55, 0.92, smoothstep(0.55, 0.95, min(add.r, min(add.g, add.b)))) * add * here_;   // (all white: a flash)
    }
    if (nothing && uFight > 1.5) {   // (a dome of light over the place, and over what is black of it)
        vec4 q = texture(uMath, clamp(sp, vec2(0.004), vec2(0.996)));
        vec2 o2 = max(-sp, sp - 1.0);
        none = mix(none, max(none * clamp((q.a * 255.0 - 128.0) / 127.0, 0.0, 1.0) + (q.rgb * 2.0 - 1.004) * uMathAmt, vec3(0.0)), 1.0 - smoothstep(0.0, 0.05, max(o2.x, o2.y)));
    }
#if !defined(WORLD_MAP) && !defined(MODEL)
    // A cave's ragged edge: cut out as it is painted (on whichever layer), the deep ground below shows.
    if (!obj && uRagged > 0.5 && ((vTile >> 20u) & 7u) == 6u && !outside && texelFetch(uFlow, clamp(ivec2(floor(vec2(vWorld.x, vWorld.z - vWorld.y))), ivec2(0), ivec2(1023)), 0).g > 0.5)
        discard;
    if ((nothing || shut > 0.0) && uStone.y > 0.0) {
        vec4 under = belowAt(vWorld, shut > 0.5);
        none = mix(none, under.rgb, under.a * open * uStone.w);
    }
#endif
    none *= gate;
    lit = nothing ? none : mix(mix(uAround.rgb, lit, open), none, shut);
#ifndef MODEL
    if (!obj && vRound.x > 8.0)   // a vista's sky: the moon has its own light
        lit = 0.85 * tex.rgb * uDepth.z;
#endif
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
    oMat = vec4(0.0, obj ? (vTile & (1u << 28)) != 0u ? 0.7 : 1.0 : 0.0, (nothing || (!obj && uFight < 0.5 && max(tex.r, max(tex.g, tex.b)) < 0.03) ? 1.0 : cls) / 8.0, obj || ni == 7 || nothing ? 0.0 : float(min(ni, 5) + 1) / 8.0);
#endif
}
#endif
