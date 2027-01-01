/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Pictures held under a pause menu or across a map change (kept_picture.c). */
#ifndef OPENRAC_RAC4_KEPT_PICTURE_H
#define OPENRAC_RAC4_KEPT_PICTURE_H

#include <stdint.h>

/* The picture is about to be covered with the colour `rgba`, alpha 0x80 for the whole of it. Returns 0
 * for a cover to leave out: a fade held at black over the picture this file put under a page. */
int rac4_picture_covered(uint32_t rgba);

/* Keeps the complete online loading page, before the programs that drew it are replaced. */
void rac4_keep_loading_page(void);
/* Covers a gap after that page until play begins or the match is cancelled. */
void rac4_show_loading_page(void);

#endif
