/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * LoadExecPS2 as Up Your Arsenal and Deadlocked use it (load_exec.c): another program of the disc, or
 * the same one again, started with arguments. The program that asked does not come back.
 */
#ifndef OPENRAC_GAME_LOAD_EXEC_H
#define OPENRAC_GAME_LOAD_EXEC_H

#include <setjmp.h>

#include "openrac/guest.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Where openrac_load_exec_go lands (the entry's setjmp), armed by asking for it. */
jmp_buf* openrac_load_exec_jump(void);

/* Keeps the path and the arguments of LoadExecPS2(path, argc, argv), whose memory the next program
 * replaces, and says them on stderr after `game`. Returns the file's name in the path. */
const char* openrac_load_exec_keep(const char* game, gaddr path, int argc, gaddr argv);

/* Goes to the entry, the stack of the program that asked dropped. Returns only when nothing is armed. */
void openrac_load_exec_go(void);

/* Writes the argument block a crt0 reads at `block`: argc, argv (the path, then the arguments kept) and
 * the strings. argc is 0 before the first LoadExecPS2. */
void openrac_load_exec_write_arguments(gaddr block);

#ifdef __cplusplus
}
#endif

#endif
