#version 410 core
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// direct.frag for the effect quads that fill the screen (smoke, fire, glows), and nothing else:
// textured with TFX modulate and TCC on, no fog, no alpha test, blended Cs As + Cd, Cd - Cs As or
// (Cs - Cd) As + Cd. The same colours bit for bit (EffectRenderer::plain_quad picks the quads) in
// fewer instructions: a handheld GPU pays for each of them once for every layer of smoke. So the
// divisions by 128 are one (powers of two, which lose nothing), and what the 8-bit target clamps
// is not clamped here.

in vec3 v_stq;
in vec4 v_colour;
in float v_colour_w;
#ifdef OPENRAC_EFFECT_PAIR
flat in float v_pair;  // direct.frag's: the batch's second texture
uniform sampler2D tex_T2;
#endif

uniform sampler2D tex_T0;
uniform float tex_alpha_scale;
uniform int source_scale;  // direct.frag's: 1 (As) or 5 (As, cut)

layout(location = 0) out vec4 out_colour;

void main() {
    // Q is 1 at every vertex of an effect quad (effect.vert): there is nothing to divide by.
    vec2 uv = v_stq.xy;
#ifdef OPENRAC_EFFECT_PAIR
    vec4 t = v_pair > 0.5 ? texture(tex_T2, uv) : texture(tex_T0, uv);
#else
    vec4 t = texture(tex_T0, uv);
#endif
    float w = 1.0 / v_colour_w;
    float a = floor(v_colour.a * w + 0.01) * floor(t.a * 255.0 * tex_alpha_scale + 0.05);
    a = min(floor(a / 128.0), 255.0);
    // Nearly half of a smoke column's pixels: all three blends leave the picture's colour as it is.
    if (a <= 0.0) {
        discard;
    } else {
        // direct.frag's colour times 128, then weighed by As / 128: 16384 in all.
        vec3 c = min((v_colour.rgb * w) * (t.rgb * 255.0), vec3(255.0 * 128.0));
        if (source_scale == 5) {
            c = max(c * min(a, 128.0) / 16384.0 - 0.498, 0.0);
        } else {
            c = floor(c * a / 16384.0 + 0.001);
        }
        out_colour = vec4(c / 255.0, a / 128.0);
    }
}
