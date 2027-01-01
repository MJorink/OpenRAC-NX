/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's two executables, and LoadExecPS2 between them.
 *
 * The disc has two programs the console runs: SCES_524.56, which SYSTEM.CNF boots (the single
 * player game and the main menu), and I5BOOTN.ELF, the multiplayer game. Both are the same loader
 * (i5bootn's code at 0x00800000, rac3-decomp's src/i5bootn) carrying a game WAD-compressed at file
 * offset 0x7080, as the records a level program is made of. The main menu's MULTIPLAYER row ends
 * the boot program with LoadExecPS2("cdrom0:\I5BOOTN.ELF;1", 2, {..., "BOPT=..."}) (0x003980A0,
 * 0x00124ED8), and leaving multiplayer starts SCES_524.56 again the same way.
 *
 * The port builds both into one program (the multiplayer one from hostgen.json beside mp/, its
 * C names starting with mp_) and does what the console does: LoadExecPS2 never returns, the stack
 * of the program that called it is dropped (a longjmp to func_0013ADA8, the port's entry), the
 * other program's records are copied over memory, its functions registered in place of the
 * first's, and its crt0's steps run with the arguments the kernel hands it (argv[0] the path,
 * then the caller's).
 *
 * The packed games are unpacked when the disc is set up, not here: the extractor writes each
 * loader's records (its WAD-compressed stream at file offset 0x7080, unpacked) to
 * programs/<file>.records beside the disc's files (tools/openrac_common/disc_files.py). The
 * port reads those, never the disc image or the loader's packed stream. */
#include "exec.h"

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "game/common/lib/load_exec.h"
#include "game/common/lib/program_records.h"
#include "openrac/guest.h"
#include "rac3_version.h"

static int running = RAC3_EXEC_BOOT;

int rac3_exec_program(void) {
    return running;
}

void rac3_exec_set_program(int program) {
    running = program;
}

jmp_buf* rac3_exec_jump(void) {
    return openrac_load_exec_jump();
}

/* The records of a program (programs/<file>.records, the extractor's unpacking of the loader's
 * packed game) copied to their addresses (common/lib/program_records.c). The entry of the last
 * record, 0 when there is no program there. */
uint32_t rac3_exec_load_program(const char* file) {
    char path[160];

    snprintf(path, sizeof path, "programs/%s.records", file);
    return openrac_program_load(path, "rac3");
}

/* The argument block a crt0 reads (common/lib/load_exec.c). */
void rac3_exec_write_arguments(gaddr block) {
    openrac_load_exec_write_arguments(block);
}

/* LoadExecPS2(path, argc, argv): the program named starts in place of the one running, which does
 * not come back. */
void rac3_load_exec(gaddr path, int argc, gaddr argv) {
    const char* name = openrac_load_exec_keep("rac3", path, argc, argv);

    /* Only the game's own two executables are started; the boot file is named by the release. */
    if (strncmp(name, "I5BOOTN.ELF", 11) == 0) {
        running = RAC3_EXEC_MULTIPLAYER;
        openrac_load_exec_go();
    } else if (strncmp(name, RAC3_BOOT_FILE, 11) == 0) {
        running = RAC3_EXEC_BOOT;
        openrac_load_exec_go();
    }

    /* Another program of the disc (the network settings): not part of the port, which goes on in the
     * program that asked (as before LoadExecPS2 was answered). The Sly 2 demo does not get here
     * (sly_demo.c). */
    fprintf(stderr, "[info] rac3: %s is not one of the game's programs: not started\n", name);
}
