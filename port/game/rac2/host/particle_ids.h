/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Going Commando: what each particle is from one tick to the next, for the window to move it in the
 * frames between ticks (openrac_game_particle's `id`).
 *
 * The game reuses a freed record at once, so a record's slot does not say which particle it holds.
 * Each particle gets a number when it is made instead, and keeps it until it dies.
 *
 * Some particles are made again each tick in place of the last tick's: Space-ish Wars makes its
 * whole starry sky so. When a moby makes as many of a type as last tick, those of last tick that
 * are gone pass their numbers on, first to first and so on.
 *
 * It is all the port's own state, on the game's thread: game memory is only read.
 */
#ifndef OPENRAC_RAC2_PARTICLE_IDS_H
#define OPENRAC_RAC2_PARTICLE_IDS_H

#include <stdint.h>

/* The records of the particle pool (seen in game code: part_alloc_from_pool, func_002B9038). */
#define RAC2_PARTICLES 2048u

/* The bytes of a particle's record (seen in game code: PartProc, func_002B9420). */
#define RAC2_PARTICLE_BYTES 0x40u

/* Notes that the game made a particle of `type` in record `slot` while it updated the moby at
 * `maker` (0 for none). A slot past the pool is left out. */
void rac2_particle_made(uint32_t slot, uint32_t type, uint32_t maker);

/* Gives the particles made since the last call the numbers of those they take the place of.
 * `records` is the pool, as it is when its particles are drawn. */
void rac2_match_remade_particles(const uint8_t* records);

/* Returns the id of the particle in record `slot` of the pool, never 0: the same in each tick it
 * lives, and that of the one it took the place of. */
uint32_t rac2_particle_id(uint32_t slot);

#endif
