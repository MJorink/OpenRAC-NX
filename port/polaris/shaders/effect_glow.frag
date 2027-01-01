#version 410 core
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How far an effect's pixel goes above alpha 0x80 (EffectRenderer::mark_glow): direct.frag's alpha
// and alpha test alone.
in vec3 v_stq;
in vec4 v_colour;
in float v_colour_w;

uniform sampler2D tex_T0;
uniform int textured;
uniform int tcc;                // take alpha from the texture
uniform int tfx;                // 0 modulate, 1 decal, 2 highlight, 3 highlight2
uniform float tex_alpha_scale;  // 1: texture alpha in the chip's units; 0.5: 0..255
uniform int alpha_test;         // 0 off, else TEST.ATST (2 LESS ... 7 NOTEQUAL)
uniform float alpha_ref;
uniform int alpha_keep_failing;  // the pixels the test rejects are drawn, not those it passes

layout(location = 0) out vec4 out_colour;

bool alpha_passes(float a) {
    switch (alpha_test) {
        case 2: return a < alpha_ref;
        case 3: return a <= alpha_ref;
        case 4: return a == alpha_ref;
        case 5: return a >= alpha_ref;
        case 6: return a > alpha_ref;
        case 7: return a != alpha_ref;
        default: return true;
    }
}

void main() {
    float a = floor(v_colour.a / v_colour_w + 0.01);
    if (textured != 0 && tcc != 0) {
        float t = floor(texture(tex_T0, v_stq.xy / v_stq.z).a * 255.0 * tex_alpha_scale + 0.05);
        if (tfx == 0) {
            a = floor(a * t / 128.0);
        } else {
            a = tfx == 2 ? a + t : t;
        }
    }
    a = clamp(a, 0.0, 255.0);
    if (alpha_test != 0 && alpha_passes(a) == (alpha_keep_failing != 0)) {
        discard;
    }
    // The game's palette: nothing up to 0x7F, then one more each step.
    out_colour = vec4(0.0, 0.0, 0.0, max(a - 127.0, 0.0) / 128.0);
}
