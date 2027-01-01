/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's text check with no disc (host/text_check.c): the texts are written once a level runs,
 * never while it loads, and the texts asked for are shown in turn. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/rac4-ntsc/host/rac4_game.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

void rac4_text_check_install(void);
gaddr func_0045E038(int text);
int func_00496CB0(int player, int text);
void func_L00_0062C970(gaddr text, int frames);

#define OUT "rac4_text_check_test.txt"
#define LANGUAGE 0x00171DF5u
#define TEXT 0x00100000u

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;
void (*openrac_game_on_frame)(unsigned frame);

static int overlay = 2, in_level, looked_up, shown[3], shown_count, spoken;
static uint32_t loads = 1;

#define CHECK(value) check((value), __LINE__)

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 text check failed at line %d\n", line);
        exit(1);
    }
}

gaddr openrac_relocate_code(gaddr address) {
    return address;
}

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

int openrac_game_loaded_overlay(void) {
    return overlay;
}

int rac4_in_level(void) {
    return in_level;
}

uint32_t rac4_program_loads(void) {
    return loads;
}

const char* openrac_env_string(const char* name) {
    return strcmp(name, "OPENRAC_RAC4_TEXTS") == 0      ? OUT
           : strcmp(name, "OPENRAC_RAC4_LANGUAGE") == 0 ? "3"
           : strcmp(name, "OPENRAC_RAC4_SHOW") == 0     ? "2:7,p0x2A,s7"
                                                        : NULL;
}

/* The game's lookup: one text, number 7. */
gaddr func_0045E038(int text) {
    ++looked_up;
    return text == 7 ? TEXT : 0x0021EEE0u;
}

void func_L00_0062C970(gaddr text, int frames) {
    CHECK(text == TEXT && frames > 0);
    ++spoken;
}

int func_00496CB0(int player, int text) {
    CHECK(player == 0 && shown_count < 4);
    shown[shown_count++ / 2] = text;
    return 0;
}

static void frames(int count) {
    while (count-- > 0) {
        openrac_game_on_frame(0);
    }
}

int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);
    strcpy(G(TEXT), "\x12 OK");
    GREF(int32_t, CURRENT_LEVEL) = 2;
    rac4_text_check_install();
    CHECK(openrac_game_on_frame != NULL);

    /* The language is chosen before a level is there; a level that loads is left alone. */
    frames(40);
    CHECK(GREF(uint8_t, LANGUAGE) == 3 && looked_up == 0);
    in_level = 1;
    GREF(int32_t, GAME_MODE) = 6;
    frames(40);
    CHECK(looked_up == 0 && shown_count == 0);

    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    frames(29);
    CHECK(looked_up == 0);
    frames(40);
    CHECK(looked_up == 0x8002 && shown_count == 4 && shown[0] == 7 && shown[1] == 0x2A && spoken == 2);

    /* The next level's texts are read too. */
    loads = 2;
    GREF(int32_t, CURRENT_LEVEL) = 4;
    shown_count = 0;
    frames(31);
    CHECK(looked_up == 0x10002);

    /* So are the multiplayer menu's, and nothing is shown there. */
    overlay = in_level = shown_count = 0;
    loads = 3;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    frames(40);
    CHECK(looked_up == 0x18002 && shown_count == 0);

    char text[64] = {0};
    FILE* const in = fopen(OUT, "r");
    CHECK(in != NULL && fread(text, 1, sizeof text - 1, in) > 0);
    fclose(in);
    CHECK(strcmp(text, "2 3 7 12204f4b\n4 3 7 12204f4b\n0 3 7 12204f4b\n") == 0);
    remove(OUT);

    return 0;
}
