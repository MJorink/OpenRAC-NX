/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: which program is loaded (libraries.tsv, port = wrap; Going Commando's is
 * rac2/host/level.c, Up Your Arsenal's rac3-pal/host/program.c).
 *
 * main (0x00157C58) runs a program's entry; when it returns, 0x001579A0 copies the next program
 * over the one that ran (its records, read into the buffer *0x0021DA24 names) and returns that
 * program's entry, and the loop goes round. The first program is the boot program's own menus.
 *
 * Every program but the boot one is known by its entry (config/us/levels.tsv): the disc has 47
 * level programs, 14 of them different. The split-screen numbers (21 to 35) hold the same program
 * as the story level 20 below, and the multiplayer maps (41 to 74) all hold level 41's. The code
 * and the C are the first level's of each group, so that is the overlay. frontbin, the front end's
 * own program, is overlay 99 (trespasser/translator/csource/rac4_view.py). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../common/lib/program_records.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"
#include "skin_model.h"
#include "rac4_version.h"

/* What a level's program replaces: hostgen.json's "relocate". */
#define PROGRAMS_LOW 0x0021E180u
#define PROGRAMS_HIGH 0x00780000u
/* $gp, the same in every program (0x001574E8 sets it once). */
#define PROGRAM_GP 0x0022597Fu
/* The boot program's own code that a level carries a copy of: its .text, up to its end. */
#define MENU_TEXT 0x003F1000u
#define MENU_TEXT_SIZE 0x0015C6D8u
/* Where the next program was read (0x00462320): a header, whose third word is its records' place. */
#define PROGRAM_BUFFER 0x0021DA24u
#define BUFFER_RECORDS 8u

/* Each program's entry and the overlay its functions are registered under. */
static const struct {
    gaddr entry;
    int overlay;
} kPrograms[] = {
    {0x00437C30u, FRONTBIN_OVERLAY},
    {0x00594458u, 0},
    {0x00528098u, 1},
    {0x004DF558u, 2},
    {0x004E1418u, 4},
    {0x005052D8u, 5},
    {0x004D90D8u, 6},
    {0x004CA598u, 7},
    {0x004E2018u, 8},
    {0x004ECFD8u, 10},
    {0x004D9BD8u, 11},
    {0x004F3718u, 13},
    {0x004EBF58u, 14},
    {0x004FC458u, 15},
    {0x004A7D98u, 41},
};

/* The game's own 0x001579A0, translated: copies the next program in and returns its entry. */
int func_001579A0__game(void);

static int loaded_overlay = OPENRAC_OVERLAY_EXE;
/* The map of the multiplayer program, which all of them share; -1 for any other program. */
static int loaded_map = -1;
/* How many programs were loaded since the start. */
static uint32_t program_loads;
/* The overlays whose program the runtime has been handed, a bit each. */
static uint64_t kept[2];

uint32_t rac4_program_loads(void) {
    return program_loads;
}

/* Requests a level without saving. Returns zero for a number the disc has no level for. */
int rac4_start_level(int level) {
    /* The menus' own program (level 0) and the levels play.c names. */
    if (level != 0 && !rac4_level_known(level)) {
        return 0;
    }

    /* A menu's page may be up. */
    if (loaded_overlay == FRONTBIN_OVERLAY) {
        rac4_skin_leave();
    }

    rac4_request_level(level, -1);
    fprintf(stderr, "[info] rac4: asked for level %d\n", level);

    return 1;
}

/* Returns the overlay of the program whose entry is `entry`; OPENRAC_OVERLAY_EXE when none is. */
static int overlay_of(gaddr entry) {
    for (size_t i = 0; i < sizeof kPrograms / sizeof kPrograms[0]; ++i) {
        /* Every program starts at its own address. */
        if (kPrograms[i].entry == entry) {
            return kPrograms[i].overlay;
        }
    }

    return OPENRAC_OVERLAY_EXE;
}

/* The split-screen numbers of the story's levels 1 to 15 (20 more). */
#define SPLIT_FIRST 21
#define SPLIT_LAST 35

/* openrac_game_program_level (game_host.h). */
static int program_level(void) {
    return loaded_map;
}

/* A program is in memory; the level it plays was written before it. */
static void note_program(int overlay) {
    loaded_overlay = overlay;
    loaded_map = -1;

    const int level = GREF(int32_t, CURRENT_LEVEL);

    /* A match's maps share a program. So do the story's level and its split-screen number, whose
     * file has fewer ties and shrubs: drawn as the story's, they would not be the ones in memory. */
    if (overlay == MATCH_OVERLAY
        || (level >= SPLIT_FIRST && level <= SPLIT_LAST && level - 20 == overlay)) {
        loaded_map = level;
    }
    openrac_game_program_level = program_level;
}

/* Hands the runtime the program about to be copied in, once: it finds the loaded program's addresses
 * for the boot program's and another level's by their code. The disc's level table has the levels
 * but not frontbin, so without this the front end's data the pairs miss was looked for in no
 * program (rac3-pal/host/program.c keeps its levels the same way). */
static void keep_next_program(void) {
    const gaddr buffer = GREF(gaddr, PROGRAM_BUFFER);
    const gaddr records = buffer + GREF(gaddr, buffer + BUFFER_RECORDS);
    const int overlay = overlay_of(openrac_program_entry(records));

    /* A program that is none of the table's, or one already kept, has nothing to keep. */
    if (overlay == OPENRAC_OVERLAY_EXE || ((kept[overlay / 64] >> (overlay % 64)) & 1u) != 0) {
        return;
    }

    openrac_program_keep(overlay, records, OPENRAC_RECORD_WORDS);
    kept[overlay / 64] |= (uint64_t)1 << (overlay % 64);
}

/* Copies the next program in. From then on a code address in the programs' range means that
 * program's function (the overlay the runtime looks in). */
int func_001579A0(void) {
    static int relocation_set;

    /* Before the first program is copied in: the boot program's code is what its copies in the
     * levels are paired with. */
    if (!relocation_set) {
        relocation_set = 1;
        openrac_guest_set_relocation(
            PROGRAMS_LOW,
            PROGRAMS_HIGH,
            PROGRAM_GP,
            (const uint8_t*)G(MENU_TEXT),
            MENU_TEXT,
            MENU_TEXT_SIZE
        );
        openrac_guest_set_level_range(PROGRAMS_LOW, PROGRAMS_HIGH);
    }

    keep_next_program();

    const int entry = func_001579A0__game();
    int32_t level;

    memcpy(&level, G(CURRENT_LEVEL), sizeof level);
    note_program(overlay_of((gaddr)entry));
    ++program_loads;
    rac4_program_loaded(loaded_overlay);
    fprintf(
        stderr,
        "[info] rac4: next program: level %d, overlay %d, entry 0x%08x\n",
        (int)level,
        loaded_overlay,
        (unsigned)entry
    );

    return entry;
}

/* hostgen.json: "overlay_hook": true. */
int openrac_game_loaded_overlay(void) {
    return loaded_overlay;
}

/* A warm save-state restores the program and the runtime's overlay together. */
void openrac_game_restore_overlay(int overlay) {
    note_program(OPENRAC_OVERLAY_EXE);
    /* A cold state drops the runtime's programs first (main.cpp): they are handed over again. */
    kept[0] = kept[1] = 0;

    for (size_t i = 0; i < sizeof kPrograms / sizeof kPrograms[0]; ++i) {
        /* A number no program has means the boot program was in memory. */
        if (kPrograms[i].overlay == overlay) {
            note_program(overlay);
        }
    }

    /* PAL's numbers for 50 Hz, as after a load; the ones changed already stay as they are. */
    rac4_program_loaded(loaded_overlay);
}

/* No save-states yet: what the host C of the matches and of co-op keeps is in none. */
int openrac_game_snapshot_fits(int overlay) {
    (void)overlay;

    return 0;
}

void openrac_game_snapshot_restored(void) {}

size_t openrac_game_snapshot_state(void* out, const void* in) {
    (void)out;
    (void)in;

    return 0;
}
