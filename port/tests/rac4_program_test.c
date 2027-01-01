/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's program load (game/rac4-ntsc/host/program.c, boot_program.c and
 * common/lib/program_records.c) with made records: the boot program copied from its file, the next
 * program handed to the runtime before the game copies it, and the overlay its entry names. The
 * runtime, the game's own copy and the disc are stand-ins; no byte of the game. The entries are
 * config/us/levels.tsv's and programs.tsv's (rac4-decomp). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac4-ntsc/host/rac4_game.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

int func_001579A0(void);
void rac4_load_boot_program(void);

#define BUFFER_WORD 0x0021DA24u
#define BUFFER 0x00700000u
#define RECORDS (BUFFER + 0x100u)
#define FRONTBIN_ENTRY 0x00437C30u
#define SARATHOS_ENTRY 0x004E1418u
#define MAPS_ENTRY 0x004A7D98u
#define CRT0 0x001574E8u

static uint8_t memory[0x02000000];
uint8_t* openrac_guest_base = memory;
gaddr openrac_relocate_low, openrac_relocate_high;

static uint8_t file[256];
static uint32_t file_size;
static int pieces, piece_overlay, known_level = 1, asked = -2;
static gaddr piece_base[8];
static uint32_t piece_size[8];
/* 'r' the range is set, 'k' a piece is kept, 'c' the game copies. */
static char order[32];

#define CHECK(ok)                                                                                  \
    do {                                                                                           \
        if (!(ok)) {                                                                               \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #ok);                               \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

static void note(char what) {
    const size_t n = strlen(order);

    if (n + 1 < sizeof order) {
        order[n] = what;
    }
}

uint64_t openrac_disc_file_size(const char* path) {
    CHECK(strcmp(path, "programs/SCUS_974.65.records") == 0);
    return file_size;
}

int openrac_disc_read_file(const char* path, void* out, uint64_t size) {
    (void)path;
    memcpy(out, file, (size_t)size);
    return 1;
}

void openrac_guest_set_relocation(
    gaddr low, gaddr high, gaddr gp, const uint8_t* code, gaddr base, uint32_t size
) {
    CHECK(low == 0x0021E180u && high == 0x00780000u && gp == 0x0022597Fu);
    CHECK(code == G(0x003F1000u) && base == 0x003F1000u && size == 0x0015C6D8u);
    note('r');
}

void openrac_guest_set_level_range(gaddr low, gaddr high) {
    CHECK(low == 0x0021E180u && high == 0x00780000u);
}

void openrac_guest_add_level_program(int level, gaddr base, const uint8_t* bytes, uint32_t size) {
    (void)bytes;
    CHECK(pieces < 8);
    piece_overlay = level;
    piece_base[pieces] = base;
    piece_size[pieces++] = size;
    note('k');
}

/* No skin model is shown here (host/skin_model.c). */
void rac4_skin_leave(void) {}

/* The game's copy: the entry of the buffer's program, the buffer used for something else after. */
int func_001579A0__game(void) {
    const int entry = GREF(int32_t, RECORDS + 12u);

    note('c');
    memset(G(BUFFER), 0xAA, 0x200);
    return entry;
}

/* The developer start leaves the mission choice to the level switch. */
void rac4_request_level(int level, int mission) {
    CHECK(mission == -1);
    asked = level;
}

int (*openrac_game_program_level)(void);

int rac4_level_known(int level) {
    return level == known_level;
}

/* Writes a record at `at` and returns where the next goes. */
static uint8_t* record(
    uint8_t* at, uint32_t address, uint32_t size, uint32_t kind, uint32_t entry
) {
    const uint32_t head[4] = {address, size, kind, entry};

    memcpy(at, head, sizeof head);
    memset(at + sizeof head, 0x5A, size);
    return at + sizeof head + size;
}

/* A program of two pieces in the read buffer, another program's record after it. */
static void read_program(uint32_t entry) {
    uint8_t* at = G(RECORDS);

    GREF(gaddr, BUFFER_WORD) = BUFFER;
    GREF(uint32_t, BUFFER) = 0x40; /* another part of the header: not the program's place */
    GREF(uint32_t, BUFFER + 8u) = RECORDS - BUFFER;
    at = record(at, 0x0021E180u, 8, 1, entry);
    at = record(at, 0x00400000u, 16, 1, entry);
    record(at, 0x00500000u, 4, 1, entry + 4);
    memset(order, 0, sizeof order);
    pieces = 0;
}

static void boot_program(void) {
    uint8_t* at = file;

    at = record(at, 0x00100000u, 24, 0x70000006u, CRT0); /* register use: loads nowhere */
    at = record(at, CRT0, 16, 1, CRT0);
    at = record(at, 0x02000000u - 4u, 8, 1, CRT0); /* past main memory: not copied */
    file_size = (uint32_t)(at - file);
    rac4_load_boot_program();
    CHECK(GREF(uint32_t, CRT0) == 0x5A5A5A5Au && GREF(uint32_t, 0x00100000u) == 0);
    CHECK(GREF(uint32_t, 0x02000000u - 4u) == 0);
}

int main(void) {
    boot_program();
    CHECK(openrac_game_loaded_overlay() == OPENRAC_OVERLAY_EXE);

    /* A level: kept before the copy, both its pieces and no more. */
    read_program(SARATHOS_ENTRY);
    CHECK(func_001579A0() == (int)SARATHOS_ENTRY);
    CHECK(strcmp(order, "rkkc") == 0);
    CHECK(openrac_game_loaded_overlay() == 4 && piece_overlay == 4);
    CHECK(piece_base[0] == 0x0021E180u && piece_size[0] == 8);
    CHECK(piece_base[1] == 0x00400000u && piece_size[1] == 16);

    /* Back to the front end: its own program, which the disc's level table does not have. */
    read_program(FRONTBIN_ENTRY);
    func_001579A0();
    CHECK(strcmp(order, "kkc") == 0);
    CHECK(openrac_game_loaded_overlay() == FRONTBIN_OVERLAY && piece_overlay == FRONTBIN_OVERLAY);

    /* The same programs again are not kept twice; a map is level 41's program whatever its number. */
    read_program(SARATHOS_ENTRY);
    func_001579A0();
    CHECK(strcmp(order, "c") == 0 && openrac_game_loaded_overlay() == 4);
    GREF(int32_t, CURRENT_LEVEL) = 74;
    read_program(MAPS_ENTRY);
    /* Five bytes followed by three bytes of padding leave the second header at the same word. */
    GREF(uint32_t, RECORDS + 4u) = 5;
    func_001579A0();
    CHECK(pieces == 2 && piece_size[0] == 5 && piece_base[1] == 0x00400000u);
    CHECK(piece_overlay == 41 && openrac_game_loaded_overlay() == 41);
    CHECK(openrac_game_loaded_level() == 74);

    /* No program of the table's: nothing is kept, and the boot program's functions are used. */
    read_program(0x00123450u);
    func_001579A0();
    CHECK(strcmp(order, "c") == 0 && openrac_game_loaded_overlay() == OPENRAC_OVERLAY_EXE);
    CHECK(rac4_program_loads() == 5);

    /* A saved state's program, and one there is none of. */
    openrac_game_restore_overlay(FRONTBIN_OVERLAY);
    CHECK(openrac_game_loaded_overlay() == FRONTBIN_OVERLAY);
    CHECK(openrac_game_loaded_level() == FRONTBIN_OVERLAY);
    openrac_game_restore_overlay(3);
    CHECK(openrac_game_loaded_overlay() == OPENRAC_OVERLAY_EXE);
    read_program(FRONTBIN_ENTRY);
    func_001579A0();
    CHECK(strcmp(order, "kkc") == 0);

    CHECK(rac4_start_level(9) == 0 && asked == -2);
    CHECK(rac4_start_level(0) == 1 && asked == 0);
    return 0;
}
