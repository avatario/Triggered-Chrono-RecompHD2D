// SPDX-License-Identifier: GPL-3.0-or-later
//
// A smaller picture added onto the 3D one (rays.frag's light in the air).
uniform sampler2D uSrc;
uniform sampler2D uMat;
uniform float uActors;   // how much of it goes over sprites (1: no matter what is there)
in vec2 vUV;
layout(location = 0) out vec4 oLit;
layout(location = 1) out vec4 oMat;
void main()
{
    float k = uActors < 1.0 ? mix(1.0, uActors, step(0.5, texture(uMat, vUV).g)) : 1.0;
    oLit = vec4(texture(uSrc, vUV).rgb * k, 0.0);
    oMat = vec4(0.0);
}
