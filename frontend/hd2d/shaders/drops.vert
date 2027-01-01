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
out vec2 vUV;
out vec3 vWorld;
flat out vec4 vWhat;
flat out vec3 vCol;
void main()
{
    vUV = aUV;
    vWorld = aPos;
    vWhat = aWhat;
    vCol = aCol;
    gl_Position = uMVP * vec4(aPos, 1.0);
    if (int(aWhat.w + 0.5) == 7) {   // (a gate opens before whatever is there: as if that much nearer)
        vec4 q = uMVP * vec4(aPos + normalize(uEye - aPos) * 170.0, 1.0);
        gl_Position.z = q.z / q.w * gl_Position.w;
    }
}
