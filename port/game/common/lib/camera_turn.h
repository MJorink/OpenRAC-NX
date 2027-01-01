/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the follow camera Up Your Arsenal and Deadlocked share will turn by the right stick in the
 * next ticks, for the late camera latch (settings responsive_controls, frontend/camera_latch.cpp):
 * the pad's analog value for a report byte, and the spring that eases the turn towards it (0x00382BC8
 * in Up Your Arsenal, 0x0043A760 in Deadlocked). rac3-pal/host/camera_latch.c says how the camera
 * uses both. */
#ifndef OPENRAC_CAMERA_TURN_H
#define OPENRAC_CAMERA_TURN_H

#include <stdint.h>
#include <string.h>

#include "openrac/ps2float.h"

/* The spring's stiffness and damping at the camera's call, constants in both games. */
#define OPENRAC_CAMERA_STIFFNESS 2.0f
#define OPENRAC_CAMERA_DAMPING 4.0f

/* abs.s: x with its sign bit cleared, the rest of the pattern kept (the EE's values travel as bit
 * patterns: openrac/ps2float.h). */
static inline float openrac_ps2_abs_bits(float x) {
    uint32_t bits;

    memcpy(&bits, &x, sizeof bits);
    bits &= 0x7FFFFFFFu;
    memcpy(&x, &bits, sizeof x);

    return x;
}

/* neg.s: x with its sign bit flipped. */
static inline float openrac_ps2_neg_bits(float x) {
    uint32_t bits;

    memcpy(&bits, &x, sizeof bits);
    bits ^= 0x80000000u;
    memcpy(&x, &bits, sizeof x);

    return x;
}

/* The pad's analog x for a report byte: the pad code's dead zone of 0x30 about 0x7F, the rest over
 * 0x4C. */
static inline float openrac_camera_stick(uint8_t x) {
    const int d = x < 0x7F ? 0x7F - x : x - 0x7F;

    /* The dead zone turns nothing. */
    if (d < 0x30) {
        return 0.0f;
    }

    float f = (float)(d - 0x30) / (float)0x4C;

    f = f > 1.0f ? 1.0f : f;

    /* A stick left of centre turns the other way. */
    return x < 0x7F ? -f : f;
}

/* Returns how far the camera turns in `ticks` ticks towards `target`, from the spring's `value` and
 * `velocity` and at `speed`: a tick at a time, the last one in part, in the EE's arithmetic as the
 * game's spring computes it; the parts of a tick and their sum are the picture's own. */
static inline float openrac_camera_turn_ahead(
    float target, float value, float velocity, float speed, float ticks
) {
    float turned = 0.0f;

    /* One spring step a tick; a part tick at the end counts in part. */
    for (float left = ticks; left > 0.0f; left -= 1.0f) {
        const float diff = openrac_ps2_sub(target, value);
        const float most = openrac_ps2_abs_bits(diff);

        velocity = openrac_ps2_add(
            velocity,
            openrac_ps2_sub(
                openrac_ps2_mul(OPENRAC_CAMERA_STIFFNESS, diff),
                openrac_ps2_mul(OPENRAC_CAMERA_DAMPING, velocity)
            )
        );

        /* Kept within the distance left, either way. */
        if (openrac_ps2_lt(most, velocity)) {
            velocity = most;
        } else if (openrac_ps2_lt(velocity, openrac_ps2_neg_bits(most))) {
            velocity = openrac_ps2_neg_bits(most);
        }

        value = openrac_ps2_add(value, velocity);
        turned += openrac_ps2_mul(speed, value) * (left < 1.0f ? left : 1.0f);
    }

    return turned;
}

#endif /* OPENRAC_CAMERA_TURN_H */
