// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Spray, drops and rings of water (scene3d_fx.c, s3d_fx_drops), in the world.
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aWhat;   // opacity, size (px), a number of its own, kind
uniform mat4 uMVP;
out vec2 vUV;
out vec3 vWorld;
flat out vec4 vWhat;
void main()
{
    vUV = aUV;
    vWorld = aPos;
    vWhat = aWhat;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
