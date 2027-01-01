/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See state_sums.h. Two runs with the same buttons must have the same memory at the same vertical
 * blank: play over the network rests on it.
 *
 * OPENRAC_MEMORY_SUMS=PREFIX[@BLANK] writes PREFIX.sums, a row for each blank: the checksum of
 * every 64 KB of the main memory, then of the scratchpad and of the threads' states, 4 bytes
 * each. With a blank, that one's main memory and scratchpad go whole to PREFIX.ram.
 * port/tools/game_checks/rac5/memory_sums.py compares two runs' files. */
#include "state_sums.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "threads.h"

/* The bytes that one checksum stands for, and the checksums of a row. */
#define BLOCK_BYTES 0x10000u
#define BLOCKS (GUEST_RAM_SIZE / BLOCK_BYTES)
#define ROW_WORDS (BLOCKS + 2u)

/* The longest name of a file. */
#define NAME_BYTES 1024

/* What the test asks for, read at the first blank. */
static struct {
    int read;
    FILE* sums;            /* NULL without a test */
    uint64_t dump_at;      /* the blank of the memory, 0 for none */
    char dump[NAME_BYTES]; /* and its file */
} asked;

/* The checksum of `size` bytes at `address`, a multiple of 8. */
static uint32_t sum_of(gaddr address, uint32_t size) {
    const uint8_t* bytes = (const uint8_t*)G(address);
    uint64_t sum = 0xCBF29CE484222325u; /* FNV-1a's start */

    /* Eight bytes at a time, with the upper half mixed into the lower. */
    for (uint32_t at = 0; at < size; at += sizeof sum) {
        uint64_t word;

        memcpy(&word, bytes + at, sizeof word);
        sum = (sum ^ word) * 0x100000001B3u; /* FNV-1a's prime */
        sum ^= sum >> 29;
    }

    return (uint32_t)(sum ^ sum >> 32);
}

/* Reads OPENRAC_MEMORY_SUMS and opens the file of the rows. */
static void read_environment(void) {
    const char* value = openrac_env_string("OPENRAC_MEMORY_SUMS");
    char name[NAME_BYTES];

    asked.read = 1;

    /* Not asked for. */
    if (value == NULL) {
        return;
    }

    const char* at = strrchr(value, '@');
    const int prefix = at != NULL ? (int)(at - value) : (int)strlen(value);

    asked.dump_at = at != NULL ? strtoull(at + 1, NULL, 10) : 0;
    snprintf(asked.dump, sizeof asked.dump, "%.*s.ram", prefix, value);
    snprintf(name, sizeof name, "%.*s.sums", prefix, value);
    asked.sums = fopen(name, "wb");

    /* The test's own mistake: the folder is not there. */
    if (asked.sums == NULL) {
        fprintf(stderr, "[warn] memory sums: cannot write %s\n", name);
    }
}

/* Appends this blank's row. */
static void write_row(void) {
    uint32_t row[ROW_WORDS];

    /* Each block has its sum. */
    for (uint32_t block = 0; block < BLOCKS; block++) {
        row[block] = sum_of(block * BLOCK_BYTES, BLOCK_BYTES);
    }

    row[BLOCKS] = sum_of(GUEST_SCRATCHPAD, GUEST_SCRATCHPAD_SIZE);
    row[BLOCKS + 1] = rac5_threads_sum();
    fwrite(row, sizeof row, 1, asked.sums);
}

/* Writes the memory whole. */
static void write_dump(void) {
    FILE* out = fopen(asked.dump, "wb");

    /* The test's own mistake: the folder is not there. */
    if (out == NULL) {
        fprintf(stderr, "[warn] memory sums: cannot write %s\n", asked.dump);
        return;
    }

    fwrite(G(0), 1, GUEST_RAM_SIZE, out);
    fwrite(G(GUEST_SCRATCHPAD), 1, GUEST_SCRATCHPAD_SIZE, out);
    fclose(out);
}

void rac5_state_sums(uint64_t field) {
    /* The environment does not change while the program runs. */
    if (!asked.read) {
        read_environment();
    }

    /* Not asked for, or the file could not be made. */
    if (asked.sums == NULL) {
        return;
    }

    write_row();

    /* The one blank that the test names: 0 is before the first. */
    if (field == asked.dump_at) {
        write_dump();
    }
}
