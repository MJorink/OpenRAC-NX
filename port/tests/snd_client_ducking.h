/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Going Commando's and Up Your Arsenal's own sound clients, each in a file of its own as both define
 * functions by address (snd_client_rac2.c, snd_client_rac3.c): what they ask of the duckers. */
#ifndef OPENRAC_TESTS_SND_CLIENT_DUCKING_H
#define OPENRAC_TESTS_SND_CLIENT_DUCKING_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Calls the game's own function with the settings at guest address `settings` (0: none). */
void snd_test_rac2_ducker(int index, uint32_t settings);
void snd_test_rac3_ducker(int index, uint32_t settings);
/* Takes the place of openrac_sound_set_ducker in both. */
void snd_test_record_ducker(
    uint32_t index, int32_t source, uint32_t targets, int32_t level, int32_t down, int32_t up
);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_TESTS_SND_CLIENT_DUCKING_H */
