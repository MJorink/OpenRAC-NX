/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the online code did, in the port's log, and so in the file a player sends with a report. It has the
 * session's number and counts only: no names, no addresses, no room's code. */
#ifndef OPENRAC_RAC4_MP_LOG_H
#define OPENRAC_RAC4_MP_LOG_H

/* One line, as printf would write it. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
void rac4_mp_log(const char* format, ...);

/* Each frame: a line when the link, the room or the match is another than the frame before. */
void rac4_mp_log_changes(void);

#endif
