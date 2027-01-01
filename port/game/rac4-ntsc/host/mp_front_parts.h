/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the front end's files share about the game's fonts and texts. */
#ifndef OPENRAC_RAC4_MP_FRONT_PARTS_H
#define OPENRAC_RAC4_MP_FRONT_PARTS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns the number of the glyph of the Unicode character `code`, 0 when the fonts have none. */
unsigned rac4_front_glyph(uint32_t code);

/* Fills the Latin-1 table for mp_text_hud with the game's two-byte letters. */
void rac4_front_glyphs(uint16_t glyphs[256]);

/* Copies a text in the game's bytes to `out` as UTF-8, without its icons and colours. `out` has room
 * for at least one byte. */
void rac4_front_utf8(char* out, size_t size, const uint8_t* text);

#ifdef __cplusplus
}
#endif

#endif
