// SPDX-License-Identifier: GPL-3.0-or-later
//
// A smaller picture added onto the 3D one (rays.frag's light in the air).
uniform sampler2D uSrc;
uniform sampler2D uMat;
uniform vec3 uEdge;   // one world px in the picture; 1: not over the black about a place
uniform float uActors;   // how much of it goes over sprites (1: no matter what is there)
in vec2 vUV;
layout(location = 0) out vec4 oLit;
layout(location = 1) out vec4 oMat;
// The black about a place (the picture's material, b = 1 / 8, or nothing at
// all) is no part of it: nothing that drifts or lives here goes there. 1 in
// the place, 0 over the black, soft along the edge; a thin black line in the
// art doesn't count. px: one world px in the picture.
float kept(vec2 uv, vec2 px)
{
    float in_ = 0.0;
    for (int k = 0; k < 12; k++) {
        float w = 2.39996 * float(k);
        vec2 at = clamp(uv + vec2(cos(w), sin(w)) * sqrt((float(k) + 0.5) / 12.0) * 7.0 * px, vec2(0.001), vec2(0.999));
        vec2 on = texture(uMat, at).gb;
        in_ += on.x < 0.5 && on.y < 0.19 ? 0.0 : 1.0 / 12.0;
    }
    return smoothstep(0.35, 0.85, in_);
}
void main()
{
    float k = uActors < 1.0 ? mix(1.0, uActors, step(0.5, texture(uMat, vUV).g)) : 1.0;
    if (uEdge.z > 0.5)
        k *= kept(vUV, uEdge.xy);
    // a: how much of what is behind it hides (vapor); none for a plain copy
    vec4 s = texture(uSrc, vUV) * k;
    oLit = vec4(s.rgb, uActors < 1.0 ? s.a : 0.0);
    oMat = vec4(0.0);
}
