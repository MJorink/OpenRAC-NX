#version 410 core

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
// Deadlocked's weather, lightning and colour filter. All coordinates are local to this view.
uniform sampler2D tex_T0; // world
uniform sampler2D tex_T1; // reversed depth
uniform sampler2D tex_T2; // repeating weather texture, first row at the top
uniform vec2 depth_map;
uniform vec4 distance_tint;
uniform vec4 fixed_tint;
uniform vec4 monochrome;
uniform vec4 blend_modes; // additive flags for the three layers, use world alpha for the veil
uniform vec2 radius;
uniform int has_veil;
uniform vec4 first_colour;
uniform vec4 second_colour;
uniform vec4 first_top;
uniform vec4 first_bottom;
uniform vec4 second_top;
uniform vec4 second_bottom;
in vec2 uv;
out vec4 colour;

// The depth's middle byte through the eased ramp of 004F7ED8. The copy at 0xffff fails
// the game's depth test for nearer objects, so the ramp never wraps around.
float distance_weight(float z) {
    float index = clamp(floor(z / 256.0), 0.0, 255.0);
    float t = 1.0 - index / 255.0;
    float ramp = floor(mix(index, (1.0 - t * t) * 255.0, 0.8));
    return floor((255.0 - ramp) * 0.5) / 128.0;
}

vec3 composite(vec3 base, vec3 source, float amount, float additive) {
    return clamp(base + (source - base * (1.0 - additive)) * amount, 0.0, 1.0);
}

vec3 scroll(vec4 top, vec4 bottom, vec4 tint) {
    vec4 row = mix(bottom, top, uv.y);
    vec3 rgb = texture(tex_T2, mix(row.xy, row.zw, uv.x)).rgb;
    return min(rgb * tint.rgb, vec3(1.0)) * tint.a;
}

void main() {
    vec4 world = texture(tex_T0, uv);
    vec3 rgb = world.rgb;
    float z = 0.0;
    float weight = 0.0;
    if (distance_tint.a > 0.0 || has_veil != 0) {
        z = texture(tex_T1, uv).r * depth_map.x + depth_map.y;
        weight = distance_weight(z);
    }
    if (distance_tint.a > 0.0 || fixed_tint.a > 0.0) {
        // A full-resolution four-tap approximation of the shifted 256-square copies.
        vec2 other = vec2(radius.x, -radius.y);
        vec3 soft = 0.25 * (texture(tex_T0, uv + radius).rgb + texture(tex_T0, uv - radius).rgb
                          + texture(tex_T0, uv + other).rgb + texture(tex_T0, uv - other).rgb);
        rgb = composite(rgb, soft * distance_tint.rgb, weight * distance_tint.a, blend_modes.x);
        rgb = composite(rgb, min(soft * fixed_tint.rgb, vec3(1.0)), fixed_tint.a, blend_modes.y);
    }
    if (has_veil != 0) {
        vec3 mist = scroll(first_top, first_bottom, first_colour)
                  + scroll(second_top, second_bottom, second_colour);
        float amount = blend_modes.w > 0.0 && z < 65536.0 ? world.a : weight;
        rgb = composite(rgb, min(mist, vec3(1.0)), amount, blend_modes.z);
    }
    // Colorblind and Sepia Tone use the original green byte as intensity.
    if (monochrome.a > 0.0) {
        rgb = rgb.g * monochrome.rgb;
    }
    colour = vec4(rgb, world.a);
}
