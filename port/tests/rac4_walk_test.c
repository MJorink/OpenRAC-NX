/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's scripted runs with no disc (host/walk.c): the levels and missions OPENRAC_RAC4_NEXT
 * asks for, each once at its frame, and the menu log's lines. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/rac4-ntsc/host/rac4_game.h"
#include "../game/rac4-ntsc/host/rac4_version.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

void rac4_walk_install(void);
void rac4_menu_log_text(float x, float y, gaddr text, int length);
void rac4_menu_log_glyph(void);
void rac4_menu_log_text_end(void);
void rac4_menu_log_left_out(uint64_t texture, float x, float y);
void func_0045CA60(int level, int save, int mission);
void func_0046A290(int mission);

#define LOG "rac4_walk_test.log"

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;
void (*openrac_game_on_frame)(unsigned frame);
int openrac_game_start_level = -1;

static int asked_level = -1, asked_mission = -1, asked_count;
static int swapped = -1;
static int in_level;
static int overlay = FRONTBIN_OVERLAY;
static unsigned first_hook;

#define CHECK(value) check((value), __LINE__)

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 walk check failed at line %d\n", line);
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

uint32_t rac4_program_loads(void) {
    return 3;
}

int rac4_level_known(int level) {
    return level == 1 || level == 4 || level == 42 || level == 44 || level == 62;
}

/* Two mission sets here, indexed by row rather than level. */
int func_0054AAD8(int level) {
    CHECK(rac4_level_known(level));
    return level == 1 ? 0 : 1;
}

int func_0054AA58(int set) {
    CHECK(set == 0 || set == 1);
    return set == 0 ? 8 : 3;
}

int rac4_in_level(void) {
    return in_level;
}

const char* openrac_env_string(const char* name) {
    if (strcmp(name, "OPENRAC_RAC4_MENU_LOG") == 0) {
        return LOG;
    }

    /* Two map changes, the second to a split-screen map, then an unknown level. */
    return strcmp(name, "OPENRAC_RAC4_NEXT") == 0
               ? "60:1,200:1:7,250:4:3,300:4:2,600:42,820:44,1800:62,2100:77"
               : NULL;
}

/* The game's own requests. */
void func_0045CA60(int level, int save, int mission) {
    CHECK(save == 0);
    asked_level = level;
    asked_mission = mission;
    ++asked_count;
}

void func_0046A290(int mission) {
    swapped = mission;
}

static void earlier_hook(unsigned frame) {
    first_hook = frame;
}

/* No menu skins remain when the script leaves the lobby. */
void rac4_skin_leave(void) {}

/* A map change returns through the multiplayer menu and waits for its own program and data. */
static void test_map_change(unsigned frame, int from, int to) {
    const int before = asked_count;

    /* All maps use the same program (seen in game code: func_001579A0). */
    overlay = 41;
    in_level = 1;
    GREF(int32_t, CURRENT_LEVEL) = from;
    openrac_game_on_frame(frame);
    CHECK(asked_level == 0 && asked_count == before + 1);

    /* The level number changes before the program does. */
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(int32_t, CHANGE_PENDING) = 1;
    openrac_game_on_frame(++frame);
    GREF(int32_t, CHANGE_PENDING) = 0;
    GREF(uint8_t, RAC4_LOBBY_DATA) = 1;
    openrac_game_on_frame(++frame);
    CHECK(asked_count == before + 1);

    /* The menu still needs to load its lobby data (seen in game code: func_L00_00707778). */
    overlay = 0;
    in_level = 0;
    GREF(uint8_t, RAC4_LOBBY_DATA) = 0;
    openrac_game_on_frame(++frame);
    CHECK(asked_count == before + 1);
    GREF(uint8_t, RAC4_LOBBY_DATA) = 1;
    openrac_game_on_frame(++frame);
    CHECK(asked_count == before + 2 && asked_level == to && asked_mission == -1);
    openrac_game_on_frame(++frame);
    CHECK(asked_count == before + 2);
}

int main(void) {
    char text[4096] = {0};

    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);
    openrac_game_on_frame = earlier_hook;
    rac4_walk_install();
    CHECK(openrac_game_on_frame != earlier_hook);

    /* A string of the font, with a button icon and the line's own separator in it. */
    memcpy(G(0x00500000u), "PRESS \x10 A|B", 12);
    rac4_menu_log_text(12.5f, 40.0f, 0x00500000u, -1);
    rac4_menu_log_glyph();
    rac4_menu_log_glyph();
    rac4_menu_log_text_end();
    rac4_menu_log_text(1.0f, 2.0f, 0x00500000u, 5);
    rac4_menu_log_text_end();
    rac4_menu_log_left_out(0x1234u, 3.0f, 4.0f);
    rac4_menu_log_text(1.0f, 2.0f, 0x00500000u, 0);
    GREF(int32_t, GAME_MODE) = 3;
    GREF(int32_t, CURRENT_LEVEL) = 1;
    openrac_game_on_frame(59);
    CHECK(first_hook == 59 && asked_count == 0);
    openrac_game_on_frame(60);
    CHECK(asked_count == 1 && asked_level == 1 && asked_mission == -1);

    /* Nothing is asked for while the game is on its way; then the mission of the level played. */
    GREF(int32_t, CHANGE_PENDING) = 1;
    openrac_game_on_frame(200);
    CHECK(swapped == -1);
    GREF(int32_t, CHANGE_PENDING) = 0;
    in_level = 1;
    openrac_game_on_frame(201);
    CHECK(swapped == 7 && asked_count == 1);

    /* One past the other set is refused. Its last mission still works. */
    openrac_game_on_frame(250);
    CHECK(asked_count == 1 && swapped == 7);
    openrac_game_on_frame(300);
    CHECK(asked_count == 2 && asked_level == 4 && asked_mission == 2);
    openrac_game_on_frame(500);
    CHECK(asked_count == 2);

    openrac_game_on_frame(600);
    CHECK(asked_count == 3 && asked_level == 42 && asked_mission == -1);
    test_map_change(820, 42, 44);
    test_map_change(1800, 44, 62);
    openrac_game_on_frame(2100);
    CHECK(asked_count == 7);

    FILE* log = fopen(LOG, "r");

    CHECK(log != NULL && fread(text, 1, sizeof text - 1, log) > 0);
    fclose(log);
    CHECK(
        strstr(
            text,
            "59\tmode=3\tlevel=1\tprogram=99\tloads=3\tpage=0\theld=0000\tout=1"
            "\t12,40|PRESS \\x10 A\\x7CB\tglyphs=2\t1,2|PRESS\tglyphs=0\n60\t"
        )
        == text
    );
    remove(LOG);
    free(openrac_guest_base);

    return 0;
}
