/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The C++ runtime of Size Matters (NTSC-U), which the console's compiler links
 * into the executable and into each level module: new and delete, and the
 * exceptions. An exception walks the console's stack and jumps into the middle
 * of a function, for which C has no form. Nothing in the game throws one: only
 * this runtime does, when new finds no memory or a cast to a reference fails,
 * and nothing in the game catches it, so that the console's program ends there.
 * The port's ends with the reason. */
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* Memory of `size` bytes, never 0: the handler that the game could set for that
 * is never set. */
static gaddr allocate(unsigned int size) {
    const gaddr block = game_malloc(size != 0 ? size : 1);

    /* The console throws bad_alloc. */
    if (block == 0) {
        openrac_game_crash("the game's memory is full (operator new)");
    }

    return block;
}

static void release(gaddr block) {
    if (block != 0) {
        game_free(block);
    }
}

/* operator new, new[] and delete (0x01E99788, 0x01E97000, 0x01E96F88) */
gaddr game___builtin_new(unsigned int size) {
    return allocate(size);
}

gaddr game___builtin_vec_new(unsigned int size) {
    return allocate(size);
}

void game___builtin_delete(gaddr block) {
    release(block);
}

/* The modules' copies, by LEVEL_01's. */
gaddr func_L01_00F38EF0(unsigned int size) {
    return allocate(size);
}

gaddr func_L01_00F36778(unsigned int size) {
    return allocate(size);
}

void func_L01_00F36700(gaddr block) {
    release(block);
}

/* __throw, __rethrow, __sjthrow, __sjpopnthrow (0x01E97C30, 0x01E97E10,
 * 0x01E97258, 0x01E973D0) */
void game___throw(void) {
    openrac_game_crash("a C++ exception (__throw)");
}

void game___rethrow(void) {
    openrac_game_crash("a C++ exception (__rethrow)");
}

void game___sjthrow(void) {
    openrac_game_crash("a C++ exception (__sjthrow)");
}

void game___sjpopnthrow(void) {
    openrac_game_crash("a C++ exception (__sjpopnthrow)");
}

/* __check_eh_spec, __throw_bad_cast, __throw_bad_typeid (0x01E98318,
 * 0x01E984D0, 0x01E98550) */
void game___check_eh_spec(void) {
    openrac_game_crash("a C++ exception that a function may not throw");
}

void game___throw_bad_cast(void) {
    openrac_game_crash("a C++ exception (bad_cast)");
}

void game___throw_bad_typeid(void) {
    openrac_game_crash("a C++ exception (bad_typeid)");
}

/* The modules' copies, in the same order. */
void func_L01_00F37398(void) {
    game___throw();
}

void func_L01_00F37578(void) {
    game___rethrow();
}

void func_L01_00F369C0(void) {
    game___sjthrow();
}

void func_L01_00F36B38(void) {
    game___sjpopnthrow();
}

void func_L01_00F37A80(void) {
    game___check_eh_spec();
}

void func_L01_00F37C38(void) {
    game___throw_bad_cast();
}

void func_L01_00F37CB8(void) {
    game___throw_bad_typeid();
}
