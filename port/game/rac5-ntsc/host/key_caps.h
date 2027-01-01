/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The player's keys in place of the buttons in Size Matters' texts (key_caps.c). */
#ifndef OPENRAC_RAC5_KEY_CAPS_H
#define OPENRAC_RAC5_KEY_CAPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The buttons that the game's texts have as signs: Cross, Square, Triangle and Circle, in the order
 * of the font. Its texts write the others as words. */
#define RAC5_KEY_CAPS 4

/* From now on button `i` of the texts is drawn as a key with `labels[i]`: one line or two ("\n"
 * between them) of up to five capitals each. NULL or an empty one leaves the game's button. */
void rac5_key_labels(const char* const labels[RAC5_KEY_CAPS]);

/* Whether the texts show keys now: the player is on the keyboard. */
int rac5_key_labels_on(void);

/* Draws the key of the button that is at texel `u`, `v` of the picture `picture`, in the rectangle
 * `at` of the game's 2D pixels. Returns 0, and draws nothing, for what is no button of the font or
 * has no key now. */
int rac5_draw_key(
    unsigned int picture, const float at[4], unsigned int u, unsigned int v, uint32_t colour
);

#ifdef __cplusplus
}
#endif

#endif
