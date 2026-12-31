/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * guest.h's G and GFRAME for the few translated files that do most of a tick's arithmetic (those
 * hostgen writes with openrac/ps2float.h, built with OPENRAC_PS2_FLOAT_INLINE). Their small vector
 * helpers take pointers to their callers' locals and to the scratchpad: with compact guest memory
 * every access through one was a call to openrac_guest_offset_far, 6% of Going Commando's game
 * thread on the Switch (Dec 2026), and every helper's frame a call to openrac_guest_frame, 3%.
 * Both are inline here. Not for all of the game's C: its code would grow. Same addresses either way. */
#ifndef OPENRAC_GUEST_HOT_H
#define OPENRAC_GUEST_HOT_H

#include "openrac/guest.h"

#if defined(__SWITCH__) || defined(OPENRAC_COMPACT_GUEST_MEMORY)
__attribute__((always_inline)) static inline uint32_t openrac_guest_offset_hot(gaddr a) {
    if (a < GUEST_RAM_SIZE) return a;
    if (a - GUEST_PORT < GUEST_PORT_SIZE) return OPENRAC_COMPACT_PORT + (a - GUEST_PORT);
    if (a - GUEST_SCRATCHPAD < GUEST_SCRATCHPAD_SIZE) return OPENRAC_COMPACT_SCRATCH + (a - GUEST_SCRATCHPAD);
    return openrac_guest_offset_far(a);
}
#undef G
#define G(a) ((void*)(openrac_guest_base + openrac_guest_offset_hot((gaddr)(a))))
#endif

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
