// SPDX-FileCopyrightText: 2026 jerbanpls
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 3D diorama (scene3d.h): one 8x8 tile per quad, in world space (map
// pixels, y up). uMVP is the camera's, or the key light's for the shadow
// map. The tile it shows is decoded from VRAM per pixel (scene3d.frag).
// With WORLD_MAP, uOffset moves the whole mesh (a wrapping world map's
// neighbouring copies).
//
// With MODEL, an asset pack's model (hd2d.h hd2d_models): its own normal
// and vertex color instead of a tile, always raised (it casts shadows).
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
#ifdef MODEL
layout(location = 3) in vec3 aNrm;
layout(location = 4) in vec4 aCol;
out vec3 vNrm;
out vec4 vCol;
#else
layout(location = 2) in uint aTile;
layout(location = 5) in float aNear;   // px nearer the eye it counts as (scene3d.h)
layout(location = 6) in vec2 aRound;   // a sprite's roundness (scene3d.h)
layout(location = 7) in float aCell;   // its tile in uEdges, 1..
out vec2 vRound;
flat out int vCell;
uniform vec4 uNearEye;                 // the eye, 1 (not set for the light's view)
#endif
uniform mat4 uMVP;
uniform mat4 uLightMVP;
#if defined(WORLD_MAP) || defined(MODEL)
uniform vec3 uOffset;
#define POS (aPos + uOffset)
#define SHOWN POS
#else
#define POS aPos
// Past a side of the place its ground goes on, mirrored there (on, twice the
// side's x): lit as the piece it is a picture of.
uniform vec2 uMirror;
uniform vec2 uAgain;   // past its top edge: drawn again so far up (0: itself); the edge
uniform float uLeafy;   // the light's view of a wood: its tops end in leaves, not in a line
// (past the foot it goes on mirrored: that joins whatever is there)
#define SHOWN (uAgain.x < 0.0 ? vec3(uMirror.x > 0.5 ? uMirror.y - aPos.x : aPos.x, aPos.y, 2.0 * (uAgain.y + aPos.y) - aPos.z) : (uMirror.x > 0.5 ? vec3(uMirror.y - aPos.x, aPos.yz) : aPos) - vec3(0.0, 0.0, uAgain.x))
#endif
out vec2 vUV;
out vec3 vWorld;
out vec4 vShadow;
flat out uint vTile;
invariant gl_Position;   // a room's light layer is drawn on the same surfaces again

void main()
{
    vUV = aUV;
#ifdef MODEL
    vTile = 1u << 24u;   // S3D_RAISED
    vNrm = aNrm;
    vCol = aCol;
#else
    vTile = aTile;
    vRound = aRound;
    vCell = int(aCell);
#endif
    vWorld = POS;
    vShadow = uLightMVP * vec4(POS, 1.0);
    gl_Position = uMVP * vec4(SHOWN, 1.0);
#if !defined(WORLD_MAP) && !defined(MODEL)
    if (uLeafy > 0.0 && (vTile & (1u << 19)) == 0u) {
        vec3 q = SHOWN;
        float up = uLeafy * smoothstep(14.0, 44.0, q.y);
        q.x += up * (4.5 * sin(0.17 * q.z + 0.8) + 3.5 * sin(0.41 * q.z + 0.05 * q.x) + 2.0 * sin(0.83 * q.z));
        q.z += up * (3.0 * sin(0.21 * q.x + 2.0) + 2.0 * sin(0.53 * q.x));
        gl_Position = uMVP * vec4(q, 1.0);
    }
#endif
#ifndef MODEL
    if (aNear > 0.0 && uNearEye.w > 0.5) {
        vec4 q = uMVP * vec4(SHOWN + normalize(uNearEye.xyz - SHOWN) * aNear, 1.0);
        gl_Position.z = q.z / q.w * gl_Position.w;
    }
#endif
}
