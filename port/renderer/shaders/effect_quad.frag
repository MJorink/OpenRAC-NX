#version 410 core
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// direct.frag for the effect quads that fill the screen (smoke, fire, glows), and nothing else:
// textured with TFX modulate and TCC on, no fog, no alpha test, blended Cs As + Cd, Cd - Cs As or
// (Cs - Cd) As + Cd. The same arithmetic in the same order, so the same pixels
// (EffectRenderer::plain_quad picks the quads). A handheld GPU spends its frame in the cases of
// direct.frag these quads never take, once for every layer of smoke.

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
    vec4 t = (v_pair > 0.5 ? texture(tex_T2, uv) : texture(tex_T0, uv)) * 255.0;
#else
    vec4 t = texture(tex_T0, uv) * 255.0;
#endif
    vec4 c = v_colour / v_colour_w;
    c.rgb = min(c.rgb * t.rgb / 128.0, 255.0);
    c.a = min(floor(floor(c.a + 0.01) * floor(t.a * tex_alpha_scale + 0.05) / 128.0), 255.0);
    vec3 weighted = c.rgb * min(c.a, source_scale == 5 ? 128.0 : 255.0) / 128.0;
    c.rgb = source_scale == 5 ? max(weighted - 0.498, 0.0) : min(floor(weighted + 0.001), 255.0);
    out_colour = vec4(c.rgb / 255.0, c.a / 128.0);
}
