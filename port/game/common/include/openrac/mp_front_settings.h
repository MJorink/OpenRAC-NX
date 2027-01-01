/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The online settings of the front end, the same for every game. Call on the game thread. */
#ifndef OPENRAC_MP_FRONT_SETTINGS_H
#define OPENRAC_MP_FRONT_SETTINGS_H

#include "mpui/front/contract.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The window supplies its own options when present. Its row ids follow the online ones. */
enum {
    OPENRAC_FRONT_WINDOW_SETTING = 1000
};

void openrac_front_settings_source(
    void (*fill)(openrac_front_state*), void (*change)(const openrac_front_command*)
);

/* Publishes the online settings shared with the in-game Multiplayer tab. */
void openrac_front_fill_settings(openrac_front_state* state);

/* Applies a setting. Returns 1 for its commands, a disabled row's included. */
int openrac_front_settings_command(const openrac_front_command* command);

#ifdef __cplusplus
}
#endif

#endif
