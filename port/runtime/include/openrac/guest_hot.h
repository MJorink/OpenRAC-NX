/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * guest.h's GFRAME for the few translated files that do most of a tick's arithmetic (those hostgen
 * writes with openrac/ps2float.h, built with OPENRAC_PS2_FLOAT_INLINE): every small vector helper's
 * frame was a call to openrac_guest_frame, 3% of Going Commando's game thread on the Switch (Dec
 * 2026). It is inline here. Not for all of the game's C: its code would grow. */
#ifndef OPENRAC_GUEST_HOT_H
#define OPENRAC_GUEST_HOT_H

#include "openrac/guest.h"

/* openrac_guest_frame, which reports a full stack. */
__attribute__((always_inline)) static inline gaddr openrac_guest_frame_hot(uint32_t size) {
    const gaddr sp = (openrac_guest_sp - size) & ~0xFu;
    if (__builtin_expect(sp < GUEST_STACK_BOTTOM || sp > openrac_guest_sp, 0)) return openrac_guest_frame(size);
    openrac_guest_sp = sp;
    return sp;
}
#undef GFRAME
#define GFRAME(name, size)                                                                         \
    gaddr name##_saved_sp __attribute__((cleanup(openrac_guest_frame_end))) = openrac_guest_sp;    \
    const gaddr name = openrac_guest_frame_hot(size)

#endif /* OPENRAC_GUEST_HOT_H */
