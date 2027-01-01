/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The host's memory card for a co-op game online. The game that is played is the host's, and every
 * computer runs it: one that found other saves on its card would go another way. So a guest plays with
 * a card of its own beside his, a copy of the host's, and his own saves are never touched. */
#ifndef OPENRAC_RAC4_COOP_CARD_H
#define OPENRAC_RAC4_COOP_CARD_H

#include <stddef.h>
#include <stdint.h>

/* The most that is sent. */
#define COOP_CARD_MOST 0x800000u

/* The folders of the card `dir` and their files; malloc'd. NULL when there is no memory. */
uint8_t* coop_card_pack(const char* dir, size_t* size);
/* Makes the card `dir` the same: files it has more go. Returns 0, with nothing changed, for bytes that
 * are no card: they come from another player's computer. */
int coop_card_apply(const char* dir, const uint8_t* bytes, size_t size);

#endif
