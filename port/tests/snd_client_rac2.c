/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The native movie-audio wrappers must preserve the integer result read by Going Commando's
 * movie initialization and status callers, even though the native movie player owns the sound. The
 * check of its duckers uses this file too. */
#include "openrac/sound_engine.h"
#include "tests/snd_client_ducking.h"

#define openrac_sound_set_ducker snd_test_record_ducker
#include "../game/rac2/host/sound.c"

_Static_assert(
    __builtin_types_compatible_p(__typeof__(&func_001337F0), int (*)(void)),
    "movie status 4A returns an integer"
);
_Static_assert(
    __builtin_types_compatible_p(__typeof__(&func_00133820), int (*)(void)),
    "movie status 4B returns an integer"
);
_Static_assert(
    __builtin_types_compatible_p(__typeof__(&func_00133850), int (*)(int, int, int, int, int, int)),
    "movie initialization returns an integer"
);

/* Calls the three movie wrappers and returns their results combined, so the test sees each is an
 * integer the callers read. */
int snd_test_rac2_movie_results(void) {
    return func_001337F0() | func_00133820() | func_00133850(0x400, 0x1000, 0x400, 0, 5, 3);
}

void snd_test_rac2_ducker(int index, uint32_t settings) {
    func_001328C0(index, settings);
}
