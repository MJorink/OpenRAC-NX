/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's LoadExecPS2 (rac3-pal/host/exec.c is Up Your Arsenal's).
 *
 * The game is one executable, SCUS_974.65, and starts itself again to change between the campaign and
 * the online game: the main menu's multiplayer row (0x004B7188) and the online menus' way out
 * (0x0074A408 of level 0) end in 0x0045C6E8, which stops the sound, the pads and the network and calls
 * 0x0012D9D8 with the arguments "multi" and "BOPT=...". main (0x00157C58) reads them.
 * The online menus also start the disc's network settings, NETGUI\NTGUI.ELF (0x00733BE0), which are
 * not part of the port.
 *
 * As on the console the program is copied over memory once more and crt0's steps run again (entry.c);
 * the functions and the level programs are the same ones, so what the runtime knows of them stays. */
#include <stdio.h>
#include <string.h>

#include "game/common/lib/load_exec.h"
#include "openrac/game_host.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"
#include "rac4_game.h"

/* The first byte of the game's programs, the end of the console's memory, and crt0's argument block. */
#define PROGRAM_BEGIN 0x00100000u
#define MEMORY_END 0x02000000u
#define ARGUMENTS 0x001BD300u

void rac4_load_boot_program(void); /* boot_program.c */

/* The game's program in place of the one that asked, with the arguments it was given. */
void rac4_exec_reload(void) {
    memset(G(PROGRAM_BEGIN), 0, MEMORY_END - PROGRAM_BEGIN);
    openrac_game_program_replaced();
    openrac_game_kernel_reset();
    rac4_sound_reset();
    openrac_game_restore_overlay(OPENRAC_OVERLAY_EXE);
    rac4_load_boot_program();
    openrac_load_exec_write_arguments(ARGUMENTS);
}

/* LoadExecPS2(path, argc, argv), 0x0012D9D8. */
void func_0012D9D8(gaddr path, int argc, gaddr argv) {
    const char* name = openrac_load_exec_keep("rac4", path, argc, argv);

    /* The network settings are the only other program the game names. */
    if (strncmp(name, "NTGUI", 5) != 0) {
        openrac_load_exec_go();
    }

    fprintf(stderr, "[info] rac4: %s is not part of the port: not started\n", name);
}
