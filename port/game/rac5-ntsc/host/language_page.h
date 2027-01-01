/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The page of PAL's front end that asks for the language, before the first films: a grid of flags,
 * one selected (seen in game code: FRONTEND 0x0152F8 to 0x015920 of PAL). options.c has it begin on
 * the language of the last run, menu_grids.c lets the mouse select. Only a release with
 * RAC5_LANGUAGE_PAGE (rac5_version.h) has one. */
#ifndef OPENRAC_RAC5_LANGUAGE_PAGE_H
#define OPENRAC_RAC5_LANGUAGE_PAGE_H

#include <rac5_version.h>

#define RAC5_LANGUAGE_CELLS (RAC5_BASE_00 + RAC5_LANGUAGE_PAGE)
/* Its columns and its rows. */
#define RAC5_LANGUAGE_SIDE 4
/* The picture of a cell (0: the cell is empty) and the language, row by row. */
#define RAC5_LANGUAGE_FLAG(cell) (RAC5_LANGUAGE_CELLS - 0x40u + (gaddr)(cell) * 4u)
#define RAC5_LANGUAGE_AT(cell) (RAC5_LANGUAGE_CELLS + (gaddr)(cell) * 4u)
/* The selected cell. */
#define RAC5_LANGUAGE_COLUMN (RAC5_LANGUAGE_CELLS + 0x68u)
#define RAC5_LANGUAGE_ROW (RAC5_LANGUAGE_CELLS + 0x6Cu)
/* The steps until the page is shown in the selected language, 0 when it is. */
#define RAC5_LANGUAGE_SOON (RAC5_LANGUAGE_CELLS + 0x70u)

#endif
