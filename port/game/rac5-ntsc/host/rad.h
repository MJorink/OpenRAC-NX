/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' films (rad.c), for the rest of the host. */
#ifndef OPENRAC_RAC5_RAD_H
#define OPENRAC_RAC5_RAD_H

#ifdef __cplusplus
extern "C" {
#endif

/* Whether a film is open: from its file's opening to its closing, at its end or when it is
 * skipped. */
int rac5_film_open(void);

#ifdef __cplusplus
}
#endif

#endif
