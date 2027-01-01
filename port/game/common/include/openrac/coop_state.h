/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The state of a game played in step (coop_step.h), compared and handed over: the game's memory
 * in pages, their checksums, and a packed copy of the pages that differ. Two computers can hand
 * it over only while both stand at the same place of the program, which the game's own C sees
 * to. Game thread only. */
#ifndef OPENRAC_COOP_STATE_H
#define OPENRAC_COOP_STATE_H

#include <stddef.h>
#include <stdint.h>

#include "openrac/guest.h"

#define COOP_PAGE 4096u
/* Main memory, then the scratchpad. */
#define COOP_PAGES (0x02000000u / COOP_PAGE + 4u)

/* A part of the port's own memory that the game's next ticks depend on, such as a count a host
 * file keeps: it travels with every copy and counts in the checksums. For plain numbers only:
 * no address of this process, nothing of this player's own (settings, window, link). Called
 * once for each, before the first game in step, in the same order in every program. */
void coop_state_add(void* bytes, uint32_t size);

/* The game memory from `from` to before `end`, multiples of 4, differs between two computers in
 * step: the checks leave it out. Called once for each such part, the lowest first. */
void coop_state_leave_out(gaddr from, gaddr end);

/* The checksum of each page. */
void coop_state_sums(uint32_t sums[COOP_PAGES]);

/* One checksum of the pages from `first` to before `end`, without what is left out. */
uint32_t coop_state_check(unsigned first, unsigned end);

/* A packed copy of the pages whose checksum is not `theirs`, with the port's own part of the
 * memory. The caller frees it. NULL without memory for it. */
uint8_t* coop_state_pack(const uint32_t theirs[COOP_PAGES], size_t* size);

/* Takes a copy. Returns 0, with nothing changed, for one that is broken or of another build. */
int coop_state_apply(const uint8_t* copy, size_t size);

#endif
