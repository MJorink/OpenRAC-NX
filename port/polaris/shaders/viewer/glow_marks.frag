#version 410 core
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How far the world's pixel goes above alpha 0x80 (LevelScene::mark_glow), behind mesh_depth.vert.
in vec2 v_uv;
in float v_alpha;
flat in int v_glow;

uniform sampler2D tex_T0;
uniform vec4 material_colour;
uniform int raw_alpha;  // 1: tex_T0's red is the alpha as the game stores it; 0: its alpha, 1.0 = 0x80

layout(location = 0) out vec4 out_colour;

void main() {
    vec4 texel = texture(tex_T0, v_uv);
    float alpha = raw_alpha != 0 ? texel.r * 255.0 : texel.a * 128.0;

    // The GS keeps whole numbers up to 0xFF.
    alpha = min(floor(alpha * v_alpha * material_colour.a + 0.05), 255.0);

    // The world's alpha test: what fails it leaves the frame's alpha (TEST 0x5360B, AREF 0x60).
    if (alpha < 96.0) {
        discard;
    }

    // The game's palette for the glow: nothing up to 0x7F, then one more each step.
    out_colour = vec4(0.0, 0.0, 0.0, max(alpha - 127.0, 0.0) / 128.0);
}
