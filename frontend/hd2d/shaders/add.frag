// SPDX-License-Identifier: GPL-3.0-or-later
//
// A smaller picture added onto the 3D one (rays.frag's light in the air).
uniform sampler2D uSrc;
in vec2 vUV;
layout(location = 0) out vec4 oLit;
layout(location = 1) out vec4 oMat;
void main()
{
    oLit = vec4(texture(uSrc, vUV).rgb, 0.0);
    oMat = vec4(0.0);
}
