// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Water and light in the air (scene3d_fx.c, s3d_fx_drops), in the world.
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aWhat;   // opacity, size (px), a number of its own, kind
layout(location = 3) in vec3 aCol;
uniform mat4 uMVP;
uniform vec3 uEye;
uniform vec4 uAir;
out vec2 vUV;
out vec3 vWorld;
flat out vec4 vWhat;
flat out vec3 vCol;
out vec2 vThick;                      // (the lying dark: how thick, how much floor)
void main()
{
    vUV = aUV;
    vWorld = aPos;
    vWhat = aWhat;
    vCol = aCol;
    vThick = aWhat.xy;
    if (int(aWhat.w + 0.5) == 45) {   // (the dark: its ribbons curl more the higher they are)
        float h = aUV.y * 0.5 + 0.5, t = 0.69 * uAir.y, o = aWhat.z * 41.0;
        vec2 own = fract(aWhat.z * vec2(7.31, 13.7));   // (each with a way of its own)
        float bend = sin((2.2 + 2.2 * own.x) * h - (1.0 + 0.7 * own.y) * t + o) * 0.65 + sin((5.5 + 3.5 * own.y) * h - 2.3 * t + 2.3 * o) * 0.35 + 0.7 * (own.x - 0.5) * h;
        vWorld.x += (4.0 + 4.5 * own.y) * bend * h * (0.45 + 0.55 * h) + 2.5 * aCol.y * sin(0.7 * t + o);
        vWorld.z += 2.0 * h * sin(4.1 * h - 1.7 * t + 1.7 * o);
    }
    gl_Position = uMVP * vec4(vWorld, 1.0);
    if (int(aWhat.w + 0.5) == 7) {   // (a gate opens before whatever is there: as if that much nearer)
        vec4 q = uMVP * vec4(aPos + normalize(uEye - aPos) * 170.0, 1.0);
        gl_Position.z = q.z / q.w * gl_Position.w;
    }
}
