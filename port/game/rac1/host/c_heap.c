/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Ratchet & Clank: the C library's heap, moved to memory no level uses.
 *
 * On the disc malloc grows from 0x1FF8000, the top of the level heap. The game never calls it, and
 * Rilgar's level heap runs past that address: the last of its 2,048 effect particles lie at
 * 0x1FF8000 to 0x1FFACC0 (NTSC-U). A mod that takes memory with the game's malloc there shares it
 * with them. Many effects at once overwrite malloc's own records, and the mod's next free crashes
 * (T-323). An edited level's heap goes further still, over the whole of it.
 *
 * So the heap gets a block of the mods' memory (GUEST_MOD_BLOCKS) the first time something asks for
 * it. Without a mod that does, nothing changes.
 */
#include <limits.h>

#include "openrac/guest.h"
#include "rac1.h"

enum {
    C_HEAP_SIZE = 0x10000, /* twice the 32 KiB the port left above 0x1FF8000 */
    C_HEAP_ALIGN = 0x1000  /* malloc grows by pages */
};

/* The heap's end (heap_break), which sbrk moves; the disc's data starts it at 0x1FF8000. */
#define HEAP_BREAK RAC1_ADDR(0x0012FCF4u)

/* sbrk, what malloc grows the heap with: the game's C, on the heap's own block. */
RAC1_TYPE_func_00119110_result func_00119110(int increment) {
    const gaddr heap = openrac_guest_block("openrac", "C library heap", C_HEAP_SIZE, C_HEAP_ALIGN);

    /* No room for the block: INT_MAX passes EndOfHeap, so the game's C fails with ENOMEM. */
    if (heap == 0) {
        return func_00119110__game(INT_MAX);
    }

    /* The first call finds the disc's end, outside the block. */
    if (GREF(gaddr, HEAP_BREAK) < heap || GREF(gaddr, HEAP_BREAK) > heap + C_HEAP_SIZE) {
        GREF(gaddr, HEAP_BREAK) = heap;
    }

    const long long next = (long long)GREF(gaddr, HEAP_BREAK) + increment;

    /* The heap stays in its block; past it, ENOMEM as above. */
    if (next < heap || next > (long long)heap + C_HEAP_SIZE) {
        return func_00119110__game(INT_MAX);
    }

    return func_00119110__game(increment);
}
