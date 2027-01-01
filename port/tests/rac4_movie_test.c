/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's movie callback on synthetic cues. Both versions use the shared host source and
 * its primary addresses here, with a relocation for the program running the movie.
 */
#include <math.h>
#include <rac4_version.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/game_host.h"

int func_004EEEB0(int sector, int bytes, int allocator, int channel, int display_mode);
int rac4_movie_plays(void);

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "movie check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

static uint8_t memory[0x400000];
uint8_t* openrac_guest_base = memory;
gaddr openrac_guest_sp = sizeof memory;
gaddr openrac_relocate_low = 0x21E180, openrac_relocate_high = 0x780000;

gaddr openrac_relocate_data(gaddr address) {
    return address + 0x10000;
}

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp -= (size + 15u) & ~15u;
    return openrac_guest_sp;
}

#define FLAGS GREF(uint32_t, 0x21DAD8)
#define TITLE GREF(int, 0x24A800)
#define TIME GREF(int, 0x247074)
#define BUFFER GREF(gaddr, 0x2470B8)
#define CURSOR GREF(gaddr, 0x231E20)
#define FONT GREF(int, 0x21DEC4)
#define HEIGHT GREF(int, 0x1D3F44)
#define ENABLED GREF(uint8_t, 0x171D3E)
#define LANGUAGE GREF(uint8_t, 0x171DF5)
#define WIDE GREF(uint8_t, 0x171DEB)

static void (*draw)(int);
static int skips, result;

int openrac_game_play_movie_captioned(
    uint32_t sector, uint32_t bytes, int audio, int start_skips, void (*captions)(int)
) {
    CHECK(sector == 11 && bytes == 55 && audio == 3);
    CHECK(start_skips == skips);
    CHECK(rac4_movie_plays());
    draw = captions;
    FLAGS |= 0x100; /* the player can change unrelated bits */
    return result;
}

static void check_queue(void) {
    for (unsigned flags = 0; flags < 256; ++flags) {
        for (result = 0; result <= 1; ++result) {
            FLAGS = flags;
            skips = flags < 128 && flags != 2 && flags != 66;
            CHECK(func_004EEEB0(11, 55, 0, 3, 0) == result);
            CHECK(!rac4_movie_plays());
            CHECK(FLAGS == ((flags & 127) | 0x100));
        }
    }
    CHECK(draw != NULL);
    FLAGS = 0;
}

/* The calls to the same layout, font and box routines as other game text. */
static int lines, measured, panels, printed, box_height;
static int top, bottom, panel_alpha, box_y;
static uint32_t ink;
static float pulse;

static struct {
    float x, y;
    int align, shadow;
    uint32_t colour;
    gaddr text;
} line[4];

void func_004596E0(void) {}

void func_004E7990(int name, unsigned long long word, int unused) {
    CHECK(name == 0x42 && word == 0x44 && unused == 0);
}

void func_00454350(int font) {
    FONT = font;
}

float func_00453928(float angle) {
    return cosf(angle);
}

uint32_t func_00453C68(int from, int to, float part) {
    CHECK(from == 0x7FE0E0E0 && to == 0x5F66CCFF);
    pulse = part;
    return 0x12345678;
}

gaddr func_0045E038(int id) {
    CHECK(id == 0x244);
    return 0x320000;
}

void func_00454A70(
    float x,
    float y,
    float sx,
    float sy,
    unsigned long long colour,
    gaddr text,
    int length,
    int align,
    int shadow,
    unsigned long long shade,
    float dx,
    float dy
) {
    CHECK(FONT == 0 && sx == 1 && sy == 1 && length == -1);
    CHECK(lines < 4 && shade == 0x80000000u && dx == (float)shadow && dy == dx);
    CHECK(CURSOR != 0 && CURSOR != 0x1234);
    CURSOR += 32;
    line[lines].x = x;
    line[lines].y = y;
    line[lines].text = text;
    line[lines].align = align;
    line[lines].shadow = shadow;
    line[lines++].colour = (uint32_t)colour;
}

void func_00455E78(
    gaddr layout,
    float sx,
    float sy,
    unsigned long long colour,
    gaddr text,
    int length,
    unsigned long long shade
) {
    int16_t* box = G(layout);
    CHECK(FONT == 0 && sx == 1 && sy == 1 && length == -1 && shade == 0x80000000u);
    CHECK(box[0] == 200 && box[1] == 420 && box[2] == 40 && box[3] == 472);
    CHECK(box[4] == 256 && box[8] == 18);
    if (box[9] == 7) {
        CHECK(!measured && !panels && box[5] == HEIGHT - (WIDE ? 54 : 100));
        box[6] = 101;
        box[7] = (int16_t)box_height;
        ink = (uint32_t)colour;
        measured = 1;
    } else {
        CHECK(panels == 1 && box[9] == 3 && colour == ink);
        CHECK(box[5] == (top + bottom) / 2 && !printed);
        box_y = box[5];
        printed = (int)text;
    }
}

void func_0044ABC0(int y0, int y1, int x0, int x1, int alpha, int rgb) {
    CHECK(measured && !panels && !printed);
    CHECK(x0 == 196 && x1 == 316 && rgb == 0x40404);
    top = y0;
    bottom = y1;
    panel_alpha = alpha;
    ++panels;
}

static void blank(int passed) {
    const int previous = TIME;
    lines = printed = measured = panels = 0;
    draw(passed);
    CHECK(TIME == previous + passed);
    CHECK(FONT == 1 && CURSOR == 0x1234 && openrac_guest_sp == sizeof memory);
}

/* Seven offsets a row. Make the first offset the end of the table. */
static void cue(int row, int start, int end, int offset, const char* text) {
    int16_t* words = G(BUFFER + (gaddr)row * 18u);
    words[0] = (int16_t)start;
    words[1] = (int16_t)end;
    for (int i = 2; i < 9; ++i) {
        words[i] = (int16_t)offset;
    }
    strcpy(G(BUFFER + (gaddr)offset), text);
}

static void check_dialogue(void) {
    cue(0, 60, 90, 72, "A");
    cue(1, 60, 100, 300, "B");
    cue(2, 65, -1, 350, "C");
    cue(3, 99, 99, 400, "D");
    blank(59);
    CHECK(!panels);
    blank(1);
    CHECK(!measured && !lines);
    ENABLED = 1;
    blank(0);
    CHECK(printed == (int)BUFFER + 72 && ink == 0x10181818 && panel_alpha == 12);
    CHECK(top == 289 && bottom == 335 && box_y == 312);
    blank(8);
    CHECK(ink == 0x80C0C0C0 && panel_alpha == 96);
    blank(22);
    CHECK(printed == (int)BUFFER + 72 && ink == 0x10181818);
    blank(1);
    CHECK(printed == (int)BUFFER + 300);
    WIDE = 1;
    box_height = 90;
    blank(9);
    CHECK(printed == (int)BUFFER + 300 && bottom == HEIGHT - 20 && box_y == 346);
    blank(1);
    CHECK(!measured && !lines);
    box_height = 36;
    WIDE = 0;

    /* The length limit counts bytes, and the first ordinary cue ends the search. */
    TIME = 70;
    memset(G(BUFFER + 72), 'x', 150);
    blank(0);
    CHECK(!panels);
    GREF(uint8_t, BUFFER + 72 + 149) = 0;
    blank(0);
    CHECK(panels == 1);
}

static void check_marked(void) {
    TIME = 0;
    ENABLED = 0;
    cue(0, 1, 80, 72, "*One");
    cue(1, 1, 80, 90, "**Two");
    cue(2, 1, 80, 110, "Off");
    cue(3, 1, 80, 130, "*Three");
    blank(1);
    CHECK(lines == 3 && !panels);
    CHECK(line[0].text == BUFFER + 73 && line[0].x == 256 && line[0].y == 208);
    CHECK(line[0].colour == 0x08E0E0E0 && line[0].align == 1 && !line[0].shadow);
    CHECK(line[1].text == BUFFER + 92 && line[1].x == 32 && line[1].y == 64 && !line[1].align);
    CHECK(line[2].text == BUFFER + 131 && line[2].y == 228);
    WIDE = 1;
    blank(17);
    CHECK(line[0].colour == 0x90E0E0E0 && line[1].y == 24);
    ENABLED = 1;
    blank(1);
    CHECK(lines == 2 && panels == 1 && line[0].colour == 0xB0E0E0E0);
    CHECK(box_y == 358);
    blank(61);
    CHECK(line[0].colour == 0x08E0E0E0);
    blank(1);
    CHECK(!lines && !panels);
    WIDE = 0;

    cue(0, 81, 83, 72, "*Short");
    blank(0);
    CHECK(line[0].colour == 0x18E0E0E0);
}

static void check_languages(void) {
    int16_t* words = G(BUFFER);
    TIME = 5;
    cue(0, 1, 10, 18, "*Test");
    for (int col = 0; col < 7; ++col) {
        words[2 + col] = (int16_t)(18 + 10 * col);
        strcpy(G(BUFFER + (gaddr)words[2 + col]), "*Test");
    }
    for (int lang = 0; lang < 8; ++lang) {
        LANGUAGE = (uint8_t)lang;
        blank(0);
        const int columns[] = {0, 0, 1, 2, 3, 4, 0, 0};
        const int expected = RAC4_DISC == 1 && columns[lang] == 0 ? 5 : columns[lang];
        CHECK(lines == 1 && line[0].text == BUFFER + 19 + (gaddr)expected * 10);
    }
}

static void check_title(void) {
    const gaddr buffer = BUFFER;

    cue(0, 1, 100, 18, "*Hidden");
    TIME = 5;
    TITLE = 2;
    FLAGS = 0x41;
    blank(0);
    CHECK(!lines && !panels);
    FLAGS = 1;
    BUFFER = 0;
    ENABLED = 0;
    TIME = 0;
    blank(25);
    CHECK(lines == 1 && line[0].text == 0x320000 && line[0].colour == 0x12345678);
    CHECK(line[0].align == 1 && line[0].shadow && line[0].x == 256 && line[0].y == 335);
    CHECK(fabsf(pulse - 0.5f) < 0.0001f);
    WIDE = 1;
    blank(25);
    CHECK(line[0].y == 390 && pulse == 1);
    blank(50);
    CHECK(pulse == 0);
    TITLE = FLAGS = WIDE = 0;
    BUFFER = buffer;
    ENABLED = 1;
}

static void check_bad_records(void) {
    int16_t* words = G(BUFFER);
    cue(0, 1, 200, 18, "First");
    TIME = 0;
    LANGUAGE = 2;
    words[3] = -1;
    blank(1);
    CHECK(!lines && !panels);
    words[3] = 32767;
    GREF(uint8_t, BUFFER + 32767) = '*';
    blank(0);
    CHECK(!lines && !panels);
    words[3] = 72;
    strcpy(G(BUFFER + 72), "*\x80");
    blank(0);
    CHECK(!lines && !panels);
    strcpy(G(BUFFER + 72), "*\x80\x01");
    blank(0);
    CHECK(lines == 1 && line[0].text == BUFFER + 73);
    words[2] = 71;
    strcpy(G(BUFFER + 72), "*Test");
    blank(0);
    CHECK(!lines && !panels);
    BUFFER = GUEST_RAM_SIZE - 1;
    blank(0);
    CHECK(!lines && !panels);
    BUFFER = 0;
    blank(1);
    CHECK(!lines && !panels);
}

int main(void) {
    FONT = 1;
    CURSOR = 0x1234;
    HEIGHT = 416;
    BUFFER = 0x300000;
    box_height = 36;
    check_queue();
    check_dialogue();
    check_marked();
    check_languages();
    check_title();
    check_bad_records();
    return 0;
}
