/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * newlib's <sys/types.h> without its macro `quad` (BSD's old name of quad_t), which renames the
 * port's own functions and fields of that name in the files that happen to include it. */
#include_next <sys/types.h>
#undef quad
