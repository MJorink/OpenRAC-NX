/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Native counterpart to the retail ELF startup at 0x001574E8.
 *
 * The port owns the EE thread and memory, so the retail kernel syscalls and
 * thread hand-off are not run. Keep the user-mode initialization that precedes
 * the retail main loop, then pass it the same argc/argv block as the ELF.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "game/common/lib/load_exec.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"

void rac4_load_boot_program(void); /* boot_program.c */
void rac4_exec_reload(void);       /* exec.c */

/* The game's own startup steps and main loop, which this file calls (the decompilation's names). */
int func_0012D690(void);
void func_00126E20(int cache);
int func_0011EAD0(int callback);
int func_00157C58(int count, int entries);
void rac4_options_install(void);      /* options.c */
void rac4_options_restarted(void);    /* options.c */
void rac4_play_host_install(void);    /* play.c */
void rac4_play_install(void);         /* play.c */
void rac4_tools_install(void);        /* tools.c */
void rac4_camera_latch_install(void); /* camera_latch.c */
void rac4_walk_install(void);         /* walk.c */
void rac4_scene_sound_install(void);  /* scene_sound.c */
void rac4_text_check_install(void);   /* text_check.c */
void rac4_players_install(void);      /* players.c */
void rac4_coop_install(void);         /* coop.c */

/* The mods' play table is the port's before the game runs, as Up Your Arsenal's: the mods load
 * before the startup below and keep the table they find then. */
__attribute__((constructor)) static void install_play_early(void) {
    rac4_play_host_install();
}

/* Writes the startup step `step` to stderr at once, so a hang shows the last step reached. */
static void trace_boot(const char* step) {
    fprintf(stderr, "BOOT: %s\n", step);
    fflush(stderr);
}

/* func_0012D690 is part of the retail entry path. These two steps inspect
 * or program PS2-only kernel state; the port supplies its system calls and
 * drives timing from the host frame loop instead. Preserve the other work
 * in the initializer. */
int func_0012D580(void) {
    trace_boot("skip retail kernel syscall-table patch");
    return 0;
}

/* Leaves out the retail EE interrupt-controller setup; the host frame loop drives timing. */
int func_0012DD90(void) {
    trace_boot("skip retail EE interrupt-controller setup");
    return 0;
}

/* Leaves out the retail EE interrupt-controller setup for one source, `which`. */
int func_0012DC30(int which) {
    (void)which;
    trace_boot("skip retail EE interrupt-controller setup");
    return 0;
}

/* Answers that EE interrupts are enabled: 0. */
int func_001275F0(void) {
    /* The retail helper returns whether EE interrupts are disabled (CP0
     * Status bit 0). The host frame loop has no EE interrupt mask. */
    return 0;
}

/* Runs the retail startup's user-mode steps, then the main loop with crt0's argument block. Returns
 * what the main loop returns. */
int func_001574E8(void) {
    static gaddr stack;
    static int installed;
    uint32_t argc;

    stack = openrac_guest_sp;

    /* The game's card poll (func_00466310) empties its list of saves only on a card's first answer: without it
     * a file just made showed four used slots. */
    openrac_lib_card_announced = 1;

    /* LoadExecPS2 comes back here (exec.c), the stack of the program that called it dropped. */
    if (setjmp(*openrac_load_exec_jump()) == 0) {
        rac4_load_boot_program();
    } else {
        openrac_guest_sp = stack;
        rac4_exec_reload();
        rac4_options_restarted();
    }

    trace_boot("func_0012D690");
    func_0012D690();
    trace_boot("func_00126E20");
    func_00126E20(0);
    trace_boot("func_0011EAD0");
    /* 0x00131960 is the game function the retail startup registers here (assumed). */
    func_0011EAD0(0x00131960);

    /* crt0's argument block (seen in game code: func_001574E8): argc at 0x001BD300, argv after it. */
    memcpy(&argc, G(0x001BD300u), sizeof argc);

    /* The hooks stay over a LoadExecPS2: they are the port's, not the program's. */
    if (!installed) {
        installed = 1;
        rac4_options_install();
        rac4_play_install();
        rac4_tools_install();
        rac4_camera_latch_install();
        rac4_walk_install();
        rac4_scene_sound_install();
        rac4_text_check_install();
        rac4_players_install();
        rac4_coop_install();
    }

    return func_00157C58((int)argc, 0x001BD304);
}

/* 0x0012DB90: a store made in kernel mode (interrupts off, `sw a1, 0(a0)`, eret), rac3's
 * func_00125090. The timer's setters (0x0012DC00, 0x0012DC10, 0x0012DC20) write T0's COUNT, MODE and
 * COMP through it at 0xB0001000, the registers' kernel segment; the port keeps them at 0x10001000. */
void func_0012DB90(gaddr address, int value) {
    GREF(uint32_t, address & 0x1FFFFFFFu) = (uint32_t)value;
}
