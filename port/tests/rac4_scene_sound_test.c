/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's scenes without a voice in the player's language (host/scene_sound.c), with a made-up
 * table. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"

void rac4_scene_sound_install(void);

static uint8_t memory[0x200000];
uint8_t* openrac_guest_base = memory;
uint32_t openrac_guest_ram_size = sizeof memory;
gaddr openrac_relocate_low, openrac_relocate_high;
void (*openrac_game_on_frame)(unsigned frame);

static int in_level;

int rac4_in_level(void) {
    return in_level;
}

/* One side of a scene in a language. */
static int32_t* side(unsigned scene, unsigned language, unsigned left) {
    return &GREF(int32_t, 0x001CFB00u + scene * 0x14Cu + language * 8u + left * 4u);
}

/* Stops the test with `line` when `ok` is false. */
static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 scene sound failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

int main(void) {
    rac4_scene_sound_install();
    /* Scene 0 has English and French, scene 1 every one, scene 2 none, scene 3 is no scene. */
    *side(0, 0, 0) = 5;
    *side(0, 0, 1) = 0x44;
    *side(0, 2, 0) = 0x83;
    *side(0, 2, 1) = 0xC2;
    *side(1, 0, 0) = 0x101;
    *side(1, 0, 1) = 0x140;
    *side(1, 3, 0) = 0x17F;
    *side(1, 3, 1) = 0x1BE;
    *side(3, 0, 0) = 0xFFFF;

    /* French is there; German is not, and only in a level is it looked for. */
    GREF(uint8_t, 0x00171DF5u) = 2;
    in_level = 1;
    openrac_game_on_frame(0);
    CHECK(*side(0, 2, 0) == 0x83 && *side(0, 2, 1) == 0xC2 && *side(0, 3, 0) == 0);
    GREF(uint8_t, 0x00171DF5u) = 3;
    in_level = 0;
    openrac_game_on_frame(1);
    CHECK(*side(0, 3, 0) == 0);
    in_level = 1;
    openrac_game_on_frame(2);
    CHECK(*side(0, 3, 0) == 5 && *side(0, 3, 1) == 0x44);
    CHECK(*side(1, 3, 0) == 0x17F && *side(1, 3, 1) == 0x1BE);
    CHECK(*side(2, 3, 0) == 0 && *side(3, 3, 0) == 0);
    puts("rac4 scene sound: ok");

    return 0;
}
