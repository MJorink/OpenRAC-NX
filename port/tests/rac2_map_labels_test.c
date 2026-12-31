/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/*
 * Tests that what Going Commando's map draws after a label is still cut to the map (map_labels.c,
 * draw_settings.c): the clip the 2D layer's quads are recorded with, through the calls v1.01's
 * DrawMapOverlay and FontPrintWindow make, with the fix on and off. No disc: the game's memory is
 * the test's own.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../game/common/lib/ui_state.h"
#include "game_protos.h"
#include "map_labels.h"
#include "openrac/game_host.h"
#include "rac2.h"

/* Prints the line of a failed check and ends the test with 1. */
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

/* Where the test's display list starts. */
#define LIST 0x01000000u

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = GUEST_RAM_SIZE;
/* The executable's data is where v1.01 has it. */
gaddr openrac_relocate_low, openrac_relocate_high;

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

static unsigned char s_fix;

/* The fix's switch: any other key is a mistake. */
const unsigned char* openrac_game_fix(const char* key) {
    CHECK(key[0] == 'f' && key[4] == 'm' && key[8] == 'c');
    return &s_fix;
}

/* VU1_setScissor's packet: a register's word and its name, 0x40. */
void func_002FC620__game(int x0, int x1, int y0, int y1) {
    const gaddr at = GREF(gaddr, RAC2_LIST_CURSOR);

    GREF(uint32_t, at) = 0x10000002u;
    GREF(uint32_t, at + 12u) = 0x50000002u;
    GREF(uint64_t, at + 16u) = 0x1000000000008001ull;
    GREF(uint64_t, at + 24u) = 0xEu;
    GREF(uint64_t, at + 32u) =
        (uint64_t)x0 | (uint64_t)x1 << 16 | (uint64_t)y0 << 32 | (uint64_t)y1 << 48;
    GREF(uint64_t, at + 40u) = 0x40u;
    GREF(gaddr, RAC2_LIST_CURSOR) = at + 48u;
}

/* The other routines draw_settings.c wraps, and what they tell of: not called here. */
#define NOT_CALLED(name)                                                                           \
    void name(void) {                                                                              \
        CHECK(!#name);                                                                             \
    }
NOT_CALLED(func_00284FC0__game)
NOT_CALLED(func_002FC748__game)
NOT_CALLED(func_002FC7A8__game)
NOT_CALLED(func_002FC808__game)
NOT_CALLED(func_L00_0037B6F0__game)
NOT_CALLED(func_L00_0037B750__game)
NOT_CALLED(func_L00_0037B7B0__game)
NOT_CALLED(func_L00_002F08D0__game)
NOT_CALLED(func_L00_002F0930__game)

void func_0027C540__game(int keep) {
    CHECK(!keep && !"func_0027C540__game");
}

void func_002FC410__game(unsigned int data, unsigned int size) {
    CHECK(!data && !size && !"func_002FC410__game");
}

void func_L08_00389B68__game(
    int count, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g
) {
    CHECK(!count && !(a | b | c | d | e | f | g) && !"func_L08_00389B68__game");
}

void openrac_ui_textures_record(gaddr cursor) {
    CHECK(!cursor && !"openrac_ui_textures_record");
}

void openrac_ui_textures_start(gaddr count, gaddr entries) {
    CHECK(!count && !entries && !"openrac_ui_textures_start");
}

void openrac_strip_state_picture(gaddr picture) {
    CHECK(!picture && !"openrac_strip_state_picture");
}

void openrac_strip_state_view(gaddr view) {
    CHECK(!view && !"openrac_strip_state_view");
}

void openrac_strip_state_set(uint32_t name, uint64_t word) {
    (void)name;
    (void)word;
}

/* Whether what is drawn now is cut to columns `x0` to `x1` and lines `y0` to `y1`. */
static int cut_to(int x0, int x1, int y0, int y1) {
    const uint16_t* cut = openrac_ui_state_now()->scissor;

    return cut[0] == x0 && cut[1] == x1 && cut[2] == y0 && cut[3] == y1;
}

static int whole(void) {
    return cut_to(0, 511, 0, 415);
}

/* A place of the map's window, the test's own. */
static int in_map(void) {
    return cut_to(212, 425, 87, 354);
}

/* FontPrintWindow through the small font's print: the text's box, `*text` what its glyphs are cut
 * to (1 the map, 0 the box), then the whole screen. */
static void print_label(int* text) {
    rac2_map_label(1);
    func_002FC620(380, 479, 200, 229);
    *text = in_map();
    CHECK(*text || cut_to(380, 479, 200, 229));
    func_002FC620(0, 511, 0, 415);
    rac2_map_label(0);
}

/* DrawMapOverlay: its clip, a label, and what comes after it; returns whether that is cut to the
 * map. */
static int draw_map(int clipped, int* text) {
    rac2_map_drawn(clipped);

    /* The full-screen map sets no clip. */
    if (clipped) {
        func_002FC620(212, 425, 87, 354);
        CHECK(in_map());
    }

    print_label(text);
    const int after = in_map();

    func_002FC620(0, 511, 0, 415);
    rac2_map_drawn(0);
    CHECK(whole());

    return after;
}

/* The map with the fix on and off, the full-screen map, and a text that is not the map's. */
int main(void) {
    int text;

    openrac_guest_base = calloc(1, GUEST_RAM_SIZE + 64u);
    CHECK(openrac_guest_base != NULL);
    GREF(gaddr, RAC2_LIST_CURSOR) = LIST;
    func_002FC620(0, 511, 0, 415);
    CHECK(whole());

    /* On: the label and the icons and arrow after it are cut to the map, as on v2.00 and PAL. */
    s_fix = 1;
    CHECK(draw_map(1, &text) && text);
    /* The full-screen map's labels are cut to their boxes as ever. */
    CHECK(!draw_map(0, &text) && !text);
    /* So is a text drawn with no map. */
    print_label(&text);
    CHECK(!text && whole());

    /* Off: v1.01's own, where the first label ends the map's clip. */
    s_fix = 0;
    CHECK(!draw_map(1, &text) && !text);

    free(openrac_guest_base);
    puts("RAC2 map labels passed");

    return 0;
}
