/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Further banks of Up Your Arsenal's protected values (mp_protected.c). The multiplayer's generated
 * C includes this (hostgen.json "protos_include"). The turrets' unk_19E6, MpHero's
 * unk_1A41 and quick select's ScrambledValueKeyMp.key need "gref_members" for direct reads.
 * The vehicle reads state_type[0], which already goes through GREF as an array access. */
#ifndef OPENRAC_RAC3_MP_PROTECTED_H
#define OPENRAC_RAC3_MP_PROTECTED_H

#include <stddef.h>

#include "openrac/guest.h"

/* 0: the game's own pools, for rooms of up to eight. Else the number of the map's load (mp_wide.c). */
extern int rac3_mp_wide_banks;
/* A temporary map switch moves the original pools and local heroes only. */
void rac3_mp_protected_relocate(void);
/* The address a one-byte access of the game's goes to while the banks are in use. */
gaddr rac3_mp_protected_byte(gaddr address);
/* The same byte for the port's own readers, which name the handle the byte belongs to. */
gaddr rac3_mp_protected_of(gaddr handle, gaddr address);

/* A comparison with the disc's code (discdiff.py) runs the C on the game's pools alone. */
#ifndef OPENRAC_GAMES_OWN_POOLS
static inline void* rac3_mp_protected_at(gaddr address, size_t size) {
    if (size == 1 && __builtin_expect(rac3_mp_wide_banks != 0, 0)) {
        address = rac3_mp_protected_byte(address);
    }

    return G(address);
}

#undef GREF
#define GREF(T, a) (*(T*)rac3_mp_protected_at((a), sizeof(T)))
#endif

#endif
