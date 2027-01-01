/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's own sound client, for the check of its duckers. */
#include "openrac/sound_engine.h"
#include "tests/snd_client_ducking.h"

#define openrac_sound_set_ducker snd_test_record_ducker
#include "../game/rac3-pal/host/sound.c"

void snd_test_rac3_ducker(int index, uint32_t settings) {
    func_0013BF68(index, settings);
}
