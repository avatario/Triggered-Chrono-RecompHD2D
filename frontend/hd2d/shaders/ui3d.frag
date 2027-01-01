// SPDX-FileCopyrightText: 2026 jerbanpls
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Over the 3D diorama: the console frame's UI (text boxes, menus, HUD:
// the layer G-buffer's top BG level, as light.frag classifies it), flat and
// sharp, as the 2D path keeps it, and the console's pixels the scene doesn't
// hold (uBox: a text box's window on BG1, hd2d.c s3d_box_mask). Everything
// else is discarded.
uniform sampler2D uColor;    // the console's frame (.bgr), nearest
uniform usampler2D uLayer;   // its layer G-buffer
uniform int uUiZ;            // z level that is UI, -1: none
uniform usampler2D uBox;     // 1: the console's pixel, whatever its layer; 2: never (fog)
uniform int uOnly;           // 1: only the sprites that lie flat (3), the rest is drawn elsewhere;
                             // 4 and up: only the part of a fight's spell with that number, at uFx
uniform vec4 uFx;            // its middle and its size in the picture, 0-1
uniform int uEncode;         // 1: into the upscaled picture (fsr_easu.frag's encoding, a = UI)
in vec2 vUV;
layout(location = 0) out vec4 oLit;
layout(location = 1) out vec4 oMat;

void main()
{
    if (uOnly >= 16) {           // it whole (uColor: that, twice the screen's size); 17, 18: its left, its right half
        vec2 at = (vUV - uFx.xy) / uFx.zw + 0.5;
        vec4 b = texelFetch(uColor, clamp(ivec2(at * vec2(512.0, 448.0)), ivec2(0), ivec2(511, 447)), 0);
        if (at != clamp(at, 0.0, 1.0) || b.a < 0.5 || (uOnly == 17 && at.x > 0.5) || (uOnly == 18 && at.x <= 0.5))
            discard;
        oLit = uEncode == 1 ? vec4(b.bgr / (max(b.r, max(b.g, b.b)) + 1.0), 1.0) : vec4(b.bgr, 0.5);
        oMat = vec4(1.0, 0.0, 5.0 / 8.0, 0.0);
        return;
    }
    vec2 uv = uOnly >= 4 ? (vUV - uFx.xy) / uFx.zw + 0.5 : vUV;   // texture order: 0 is the picture's top row
    ivec2 size = textureSize(uLayer, 0);
    ivec2 p = clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);
    uint l = texelFetch(uLayer, p, 0).r;
    bool ui = uUiZ >= 0 && int(l >> 4u) == uUiZ && int(l & 7u) < 4;
    uint box = texelFetch(uBox, p, 0).r;
    if (uOnly >= 4 ? box != uint(uOnly) || uv != clamp(uv, 0.0, 1.0) : box >= 4u || (uOnly == 1 && box != 3u))
        discard;
    if (uOnly < 4 && (box & 1u) == 0u && (!ui || box == 2u))
        discard;
    vec3 c = texelFetch(uColor, p, 0).bgr;
    oLit = uEncode == 1 ? vec4(c / (max(c.r, max(c.g, c.b)) + 1.0), 1.0) : vec4(c, 0.5);
    oMat = vec4(1.0, 0.0, 5.0 / 8.0, 0.0);
}
