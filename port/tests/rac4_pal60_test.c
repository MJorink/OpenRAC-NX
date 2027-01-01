/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's PAL disc at 60 Hz with no disc: a scene's 80 frames spread over 96 ticks
 * (rac4-pal/host/scene60.c) and the programs' data words (pal60.c). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/rac4-pal/host/pal60_words.h"
#include "../game/rac4-pal/host/rac4_version.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

#define SCENE 0x00237100u
#define CAMERA 0x00500000u
#define MOBY 0x00510000u
#define KEYS 0x00520000u
#define SPREAD 0x00600000u
#define CUT_FRAME 50

void func_00464648(void);
void func_0046F6B8(unsigned int moby);
void func_00464648__game(void);
void func_0046F6B8__game(unsigned int moby);

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;

static float seen_pose;

#define CHECK(value) check((value), __LINE__)

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 pal60 check failed at line %d\n", line);
        exit(1);
    }
}

gaddr openrac_relocate_code(gaddr address) {
    return address;
}

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_guest_static(uint32_t size) {
    (void)size;
    return SPREAD;
}

/* The game's unpacking of a block: a camera that goes one a frame, and jumps at the cut, and one
 * moby at the same place, a position every two frames. */
void func_00464648__game(void) {
    GREF(int32_t, SCENE + 0x78u) = 0;
    GREF(uint16_t, SCENE + 0x80u) = 120;
    GREF(uint16_t, SCENE + 0x84u) = 1;
    GREF(uint32_t, SCENE + 0x94u) = CAMERA;
    GREF(uint32_t, SCENE + 0x1F0u) = MOBY;
    GREF(uint32_t, MOBY + 0xACu) = KEYS;

    for (unsigned i = 0; i < 80; ++i) {
        GREF(float, CAMERA + i * 0x20u) = (float)i + (i >= CUT_FRAME ? 1000.0f : 0.0f);
        GREF(uint8_t, CAMERA + i * 0x20u + 0xCu) = i == CUT_FRAME;
    }
    for (unsigned i = 0; i <= 40; ++i) {
        GREF(float, KEYS + i * 0x10u) = (float)(2 * i);
    }
}

void func_0046F6B8__game(unsigned int moby) {
    seen_pose = GREF(float, moby + 0x44u);
}

static void test_block(void) {
    int cuts = 0;

    GREF(int32_t, SCENE + 0x7Cu) = 0;
    func_00464648();
    CHECK(GREF(uint32_t, SCENE + 0x94u) == SPREAD);
    CHECK(GREF(uint16_t, SCENE + 0x80u) == 146); /* 120 frames, 2.4 s */

    for (unsigned tick = 0; tick < 96; ++tick) {
        const gaddr entry = SPREAD + tick * 0x20u;
        const float x = GREF(float, entry), at = (float)tick * 80.0f / 96.0f;

        /* Nothing between the two views is ever shown. */
        CHECK(x <= CUT_FRAME - 1 || x >= 1000.0f + CUT_FRAME);
        CHECK(fabsf((x < 1000.0f ? x : x - 1000.0f) - at) < 1.1f);

        if (GREF(uint8_t, entry + 0xCu) != 0) {
            ++cuts;
            CHECK((tick & 1) == 1 && x >= 1000.0f && GREF(float, entry - 0x20u) < 1000.0f);
        }

        /* The pose is the frame's half, and the player's own number is back afterwards. */
        GREF(int32_t, SCENE + 0x78u) = (int32_t)tick;
        GREF(float, MOBY + 0x44u) = (float)tick * 0.5f;
        func_0046F6B8(MOBY);
        CHECK(GREF(float, MOBY + 0x44u) == (float)tick * 0.5f);
        CHECK(fabsf(seen_pose * 2.0f - at) < 2.1f);
    }

    CHECK(cuts == 1);

    /* A moby that is not the scene's keeps its pose. */
    GREF(float, MOBY + 0x1044u) = 7.5f;
    func_0046F6B8(MOBY + 0x1000u);
    CHECK(seen_pose == 7.5f);
}

static void test_words(void) {
    const Pal60Word* first = &kProgramWords[0];
    const Pal60Word* second = &kProgramWords[1];

    GREF(uint32_t, first->at) = first->pal;
    GREF(uint32_t, second->at) = 0x12345678u;
    rac4_program_loaded(first->program + 1000);
    CHECK(GREF(uint32_t, first->at) == first->pal);
    rac4_program_loaded(first->program);
    CHECK(GREF(uint32_t, first->at) == first->ntsc);
    /* A word that is not PAL's is left. */
    CHECK(GREF(uint32_t, second->at) == 0x12345678u);
    /* The options' frame rate is the boot program's data. */
    GREF(int32_t, 0x00171DB8u) = 1;
    rac4_program_loaded(first->program + 1000);
    CHECK(GREF(int32_t, 0x00171DB8u) == 1);
    rac4_program_loaded(OPENRAC_OVERLAY_EXE);
    CHECK(GREF(int32_t, 0x00171DB8u) == 0);
}

/* An instance file is known by its size and all its numbers. */
static void test_files(void) {
    const gaddr file = 0x00800000u;
    const Pal60FileWord* first = &kFileWords[0];
    const size_t count = sizeof kFileWords / sizeof kFileWords[0];
    size_t rows = 0;

    /* The first file with more than one. */
    while (first[1].size != first->size) {
        ++first;
        CHECK(first + 1 < kFileWords + count);
    }
    while (first + rows < kFileWords + count && first[rows].size == first->size) {
        GREF(uint32_t, file + first[rows].at) = first[rows].pal;
        ++rows;
    }
    CHECK(rows > 1);

    rac4_file_unpacked(file, first->size + 1u);
    CHECK(GREF(uint32_t, file + first->at) == first->pal);

    /* One number is another's: not the file. */
    GREF(uint32_t, file + first[rows - 1].at) ^= 1u;
    rac4_file_unpacked(file, first->size);
    CHECK(GREF(uint32_t, file + first->at) == first->pal);
    GREF(uint32_t, file + first[rows - 1].at) ^= 1u;

    rac4_file_unpacked(file, first->size);
    for (size_t i = 0; i < rows; ++i) {
        CHECK(GREF(uint32_t, file + first[i].at) == first[i].ntsc);
    }
}

int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);
    test_block();
    test_words();
    test_files();
    free(openrac_guest_base);
    return 0;
}
