/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What differs between Size Matters' releases for the host code that they share, for this one. The
 * shared code states the USA release's offsets in the modules, so here each is what it says. PAL has
 * a header of this name with its own (release_carry_rac5.py), which <rac5_version.h> finds there. */
#ifndef OPENRAC_RAC5_VERSION_H
#define OPENRAC_RAC5_VERSION_H

/* The picture: fields a second, and how long one lasts in microseconds (59.94 Hz). */
#define RAC5_FIELDS_A_SECOND 60
#define RAC5_FIELD_MICROSECONDS 16683u
/* The game waits for two fields: its steps a second. */
#define RAC5_STEPS_A_SECOND 30

/* The rooms of a match: a server keeps those of games that cannot play together apart. */
#define RAC5_COOP_FAMILY "rac5-60-1"

/* A text of the disc's: the number of this release for the USA release's `number`. */
#define RAC5_TEXT(number) (number)

/* The bytes of a letter's record in the fonts. */
#define RAC5_LETTER_BYTES 4u

/* The front end's page of languages, an offset in it: none in this release. */
#define RAC5_LANGUAGE_PAGE 0u

/* Where the game loads the front end and the first level. */
#define RAC5_BASE_00 0x00F97B80u
#define RAC5_BASE_01 0x00D4B380u

/* The place of the USA release's `offset` in the module `number` (two digits). */
#define RAC5_AT(number, offset) (offset)

#endif /* OPENRAC_RAC5_VERSION_H */
