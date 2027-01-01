// SPDX-FileCopyrightText: 2026 avatario
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 3D picture through a real lens: a thin lens focused where the camera
// looks, wide open and close by, as one photographs a small model. How far
// a point is out of focus comes from its distance alone (1 / z), not from
// where it is on the screen: a tower stays as sharp as the ground it stands
// on, from its foot to its top.
//
// Step 0 (compiled after scene3d_pic.frag: LENS_PREP), at half size: the
// picture, and the diameter of each point's disc, -1 (near) to 1 (far).
// Step 1: every pixel gathers the discs that reach it, on a spiral; what is
// behind the focus and what is in front of it apart, so a near thing's disc
// spreads over a sharp one and a sharp one never bleeds into the ground
// behind it.
// Step 2: a small tent over it, between the spiral's points.
in vec2 vUV;
layout(location = 0) out vec4 oBg;   // rgb, a = disc
layout(location = 1) out vec4 oFg;   // premultiplied rgb, a = coverage

#ifdef LENS_PREP
uniform float uInFocus;  // and that much more behind it
uniform vec2 uFoot;      // the strip along the foot that is out of focus: how tall (1: the picture), how much
uniform vec3 uLens;   // disc at 1 / z = 0, sharp about the focus, depth range over focus distance

void main()
{
    vec4 s, b;
    planesLinear(vUV, s, b);
    float z = max(1.0 + (texture(uLitBack, vUV).a - 0.5) * uLens.z, 0.05);
    float c = 1.0 - 1.0 / z;
    c = max(c - uLens.y - uInFocus, 0.0) * uLens.x;
    // (what is near: a strip along the picture's foot, always as tall, over
    // the ground and whoever stands in it alike)
    float foot = clamp((vUV.y - 1.0 + uFoot.x) / uFoot.x, 0.0, 1.0);
    if (foot > 0.0)
        c = max(c * (1.0 - foot), 0.0) - uFoot.y * uLens.x * foot * (2.0 - foot);
    if (matAt(vUV).r > 0.5)   // the interface is no part of the scene
        c = 0.0;
    oBg = vec4(min(s.rgb, vec3(4.0)), clamp(c, -1.0, 1.0));
    oFg = vec4(0.0);
}
#else
uniform sampler2D uSrc, uFg;
uniform int uStep;
uniform vec3 uDisc;   // largest radius in texels, points, 1 / height over width

void main()
{
    vec2 px = 1.0 / vec2(textureSize(uSrc, 0));
    vec4 c = texture(uSrc, vUV);
    if (uStep == 2) {
        vec4 a = vec4(0.0), b = vec4(0.0);
        for (int k = 0; k < 4; k++) {
            vec2 o = (vec2(float(k & 1), float(k >> 1)) - 0.5) * 1.6 * px;
            a += texture(uSrc, vUV + o);
            b += texture(uFg, vUV + o);
        }
        oBg = vec4(mix(c.rgb, a.rgb * 0.25, smoothstep(0.02, 0.15, c.a)), c.a);
        oFg = b * 0.25;
        return;
    }
    float R = uDisc.x, n = uDisc.y, soft = 1.5;
    vec4 far_ = vec4(c.rgb, 1.0) * 0.6, near_ = vec4(0.0);
    for (float i = 0.5; i < n; i += 1.0) {
        float r = sqrt(i / n) * R, t = i * 2.3999632;
        vec4 s = texture(uSrc, vUV + vec2(cos(t), sin(t)) * r * px);
        // bright points make the discs one sees in photographs
        float shine = 1.0 + 1.5 * smoothstep(0.7, 1.3, max(s.r, max(s.g, s.b)));
        float f = clamp((max(min(s.a, c.a), 0.0) * R - r + soft) / soft, 0.0, 1.0);
        if (s.a <= 0.0)   // sharp or nearer: not part of what is behind
            f *= 0.02;
        float g = s.a < 0.0 ? clamp((-s.a * R - r + soft) / soft, 0.0, 1.0) : 0.0;
        far_ += vec4(s.rgb, 1.0) * f * shine;
        near_ += vec4(s.rgb, 1.0) * g * shine;
    }
    oBg = vec4(far_.rgb / far_.a, max(c.a, 0.0));
    float cover = clamp(near_.a * 2.2 / n, 0.0, 1.0);
    if (c.a < 0.0)   // in the near field itself: all of it is its blur
        cover = max(cover, smoothstep(0.02, 0.12, -c.a));
    oFg = vec4(near_.a > 0.0 ? near_.rgb / near_.a : c.rgb, 1.0) * cover;
}
#endif
