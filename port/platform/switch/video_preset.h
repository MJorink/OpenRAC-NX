// SPDX-License-Identifier: GPL-3.0-or-later
// The in-game Video page's Preset row (video_page.cpp): a few settings stepped together, from
// lightest to heaviest. Header-only and free of the settings, so tests/switch_video_preset_test.c
// checks it on any host.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum {
    OPENRAC_SWITCH_PRESET_PERFORMANCE,
    OPENRAC_SWITCH_PRESET_BALANCED,
    OPENRAC_SWITCH_PRESET_QUALITY,
    OPENRAC_SWITCH_PRESET_COUNT,
    /* The settings match no preset (a row changed after one, or a handheld/docked override). */
    OPENRAC_SWITCH_PRESET_CUSTOM = OPENRAC_SWITCH_PRESET_COUNT,
};

/* What a preset sets. The resolution is an index into switch_video::kResolutions
 * (render_resolution.h) and becomes the common one, with both overrides cleared; the rest are
 * settings::Settings' msaa, anisotropy and draw_distance as they are stored. Lower resolutions and
 * filtering lighten the GPU; a shorter draw distance also lightens the CPU (fewer things drawn). */
struct openrac_switch_preset {
    int resolution, msaa, anisotropy, draw_distance;
};

static const struct openrac_switch_preset openrac_switch_presets[OPENRAC_SWITCH_PRESET_COUNT] = {
    {2, 1, 1, 100},  /* Performance: 854x480, no anti-aliasing, no anisotropy, original distance */
    {3, 1, 4, 150},  /* Balanced: 960x540, 4x anisotropy, 1.5x distance */
    {4, 2, 16, 200}, /* Quality: 1280x720, 2x anti-aliasing, 16x anisotropy, 2x distance */
};

static const char* const openrac_switch_preset_names[OPENRAC_SWITCH_PRESET_COUNT + 1] = {
    "Performance", "Balanced", "Quality", "Custom",
};

/* The preset the settings are now, or OPENRAC_SWITCH_PRESET_CUSTOM. */
static inline int openrac_switch_preset_of(
    int common, int handheld, int docked, int msaa, int anisotropy, int draw_distance
) {
    int i;
    if (handheld >= 0 || docked >= 0) {
        return OPENRAC_SWITCH_PRESET_CUSTOM;
    }
    for (i = 0; i < OPENRAC_SWITCH_PRESET_COUNT; ++i) {
        const struct openrac_switch_preset* p = &openrac_switch_presets[i];
        if (p->resolution == common && p->msaa == msaa && p->anisotropy == anisotropy
            && p->draw_distance == draw_distance) {
            return i;
        }
    }
    return OPENRAC_SWITCH_PRESET_CUSTOM;
}

/* The preset a step (by = 1 or -1) goes to from `current`: around the three presets; from Custom,
 * Right goes to the first and Left to the last. */
static inline int openrac_switch_preset_step(int current, int by) {
    const int n = OPENRAC_SWITCH_PRESET_COUNT;
    if (current < 0 || current >= n) {
        return by >= 0 ? 0 : n - 1;
    }
    return ((current + (by >= 0 ? 1 : -1)) % n + n) % n;
}

#ifdef __cplusplus
}
#endif
