/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Plays an online match with no menu and nobody there, for a test on this computer: off unless
 * OPENRAC_RAC4_MP_PLAY is set. The menus use mp_net.h and mp_match.h just as this does. */
#ifndef OPENRAC_RAC4_MP_PROBE_H
#define OPENRAC_RAC4_MP_PROBE_H

#include <stdint.h>

#define PROBE_RULES 0x58 /* the bytes of a match's rules */

/* Each frame, from net_update's wrap. */
void rac4_mp_probe(void);
/* With OPENRAC_RAC4_STEPS=1: the game's steps and the match's clock beside the computer's, a line a second. */
void rac4_probe_steps(void);

/* mp_probe_script.c: what this console's hero does in the match, and the scores it sees. */
void rac4_mp_probe_script(void);
/* Whether the script leaves it to the pad to get ready for the next match; presses it once the RESULTS are up. */
int rac4_mp_probe_by_hand(int results);
/* The script's presses, over the first pad's packet of 32 bytes (pad.c). */
void rac4_mp_probe_pad(uint8_t packet[32]);
/* OPENRAC_RAC4_MP_RULES over a mode's own rules: "OFFSET=VALUE,...", the offset hexadecimal. */
void rac4_mp_probe_rules(uint8_t rules[PROBE_RULES]);
/* The first slot of those who join, "slot=N" after the rules: two consoles show what is wrong past the
 * tenth player. */
int rac4_mp_probe_first_slot(int slots);

#endif
