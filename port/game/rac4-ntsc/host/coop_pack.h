/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Bytes made smaller for the line, and back: runs copied from up to 64 KB before. Game memory is mostly
 * zeroes, tables and repeated records. What comes back is read from the network, so every length and
 * distance is checked. */
#ifndef OPENRAC_RAC4_COOP_PACK_H
#define OPENRAC_RAC4_COOP_PACK_H

#include <stddef.h>
#include <stdint.h>

/* The most bytes `size` bytes can take packed. */
size_t coop_pack_room(size_t size);
/* Packs `size` bytes of `in` into `out`, which has coop_pack_room(size) bytes. Returns the size. */
size_t coop_pack(const uint8_t* in, size_t size, uint8_t* out);
/* Unpacks into exactly `room` bytes at `out`. Returns 0 when `in` is broken or of another size. */
int coop_unpack(const uint8_t* in, size_t size, uint8_t* out, size_t room);

#endif
