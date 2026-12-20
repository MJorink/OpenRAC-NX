/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "platform/switch/video_preset.h"
#undef NDEBUG
#include <assert.h>
#include <string.h>

int main(void) {
    int i;
    /* Each preset is recognised from its own values, with no handheld/docked override. */
    for (i = 0; i < OPENRAC_SWITCH_PRESET_COUNT; ++i) {
        const struct openrac_switch_preset* p = &openrac_switch_presets[i];
        assert(openrac_switch_preset_of(p->resolution, -1, -1, p->msaa, p->anisotropy,
                                        p->draw_distance) == i);
        /* An override, or any one value changed, makes it Custom. */
        assert(openrac_switch_preset_of(p->resolution, p->resolution, -1, p->msaa, p->anisotropy,
                                        p->draw_distance) == OPENRAC_SWITCH_PRESET_CUSTOM);
        assert(openrac_switch_preset_of(p->resolution, -1, 0, p->msaa, p->anisotropy,
                                        p->draw_distance) == OPENRAC_SWITCH_PRESET_CUSTOM);
        assert(openrac_switch_preset_of(p->resolution, -1, -1, p->msaa, p->anisotropy,
                                        p->draw_distance + 1) == OPENRAC_SWITCH_PRESET_CUSTOM);
    }
    /* The port's defaults (Auto resolution, 400 draw distance) are no preset. */
    assert(openrac_switch_preset_of(0, -1, -1, 1, 0, 400) == OPENRAC_SWITCH_PRESET_CUSTOM);

    /* Steps go around the three presets; from Custom, Right is the first and Left the last. */
    assert(openrac_switch_preset_step(OPENRAC_SWITCH_PRESET_PERFORMANCE, 1) == OPENRAC_SWITCH_PRESET_BALANCED);
    assert(openrac_switch_preset_step(OPENRAC_SWITCH_PRESET_QUALITY, 1) == OPENRAC_SWITCH_PRESET_PERFORMANCE);
    assert(openrac_switch_preset_step(OPENRAC_SWITCH_PRESET_PERFORMANCE, -1) == OPENRAC_SWITCH_PRESET_QUALITY);
    assert(openrac_switch_preset_step(OPENRAC_SWITCH_PRESET_CUSTOM, 1) == OPENRAC_SWITCH_PRESET_PERFORMANCE);
    assert(openrac_switch_preset_step(OPENRAC_SWITCH_PRESET_CUSTOM, -1) == OPENRAC_SWITCH_PRESET_QUALITY);

    /* Names: one a preset and Custom, none with '%' (the game's font draws a pad button for it). */
    for (i = 0; i <= OPENRAC_SWITCH_PRESET_COUNT; ++i) {
        assert(openrac_switch_preset_names[i] != 0 && strchr(openrac_switch_preset_names[i], '%') == 0);
    }
    return 0;
}
