/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's audio and video options with no disc and no window: the page is a table of names
 * and values here, the port's options a list of ten, and the pad's buttons are given one a frame.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

void func_004BA958(void);
void func_004B9DF8(void);
void func_004BA888(void);
void func_004BA338(int by);
void func_L00_006421B8(int by);
void rac4_options_install(void);
void rac4_options_restarted(void);

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_guest_static(uint32_t size) {
    (void)size;
    return 0x00800000u;
}

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 options check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

/* The page: what each element shows and whether it is there. The group's number is 0x120000. */
#define GROUP 0x00120000
static gaddr text_of[0x100];
static int shown_of[0x100];
static unsigned colour_of[0x100], shadow_of[0x100];
static float shadow_x[0x100], shadow_y[0x100];
static int button, player, closed, highlights;

/* The game's rows (0x003D9528) and records. */
#define TABLE 0x003D9528u
#define RECORD_ROW 0x0030A494u
static const int32_t rows[8][4] = {
    {1, 0x11, 0x2B, 0x22}, {1, 0x10, 0x2A, 0x21}, {1, 0x0F, 0x28, 0x1E}, {1, 0x0E, 0x27, 0x1B},
    {1, 0x0D, 0x26, 0x18}, {1, 0x0C, 0x25, 0x17}, {1, 0x0B, 0x24, 0x16}, {1, 0x0A, 0x23, 0x15},
};

static int slot(int element) {
    CHECK(element >= GROUP && element < GROUP + 0x100);
    return element - GROUP;
}

static const char* shown_text(int number) {
    return shown_of[number] && text_of[number] != 0 ? (const char*)G(text_of[number]) : "-";
}

int func_00505B20(void) {
    return player;
}
int func_004983E8(int layer) {
    const int now = button;

    CHECK(layer == 6);
    button = 0;
    return now;
}
int func_00497980(int sound) {
    (void)sound;
    return 1;
}
gaddr func_0045E038(int text) {
    const gaddr at = 0x00810000u + 16u * (gaddr)(text & 0xFFF);

    snprintf((char*)G(at), 16, "%X", (unsigned)text);
    return at;
}
int func_00504D68(int element, unsigned int flag, unsigned int on) {
    (void)slot(element), (void)flag, (void)on;
    return 1;
}
int func_00504F68(unsigned int element, int shown) {
    shown_of[slot((int)element)] = shown;
    return 1;
}
int func_00505238(int element, gaddr text) {
    text_of[slot(element)] = text;
    return 1;
}
int func_00505328(int element, unsigned colour) {
    colour_of[slot(element)] = colour;
    return 1;
}
int func_005049B8(int element, unsigned colour) {
    shadow_of[slot(element)] = colour;
    return 1;
}
int func_005048B8(int element, float x, float y) {
    shadow_x[slot(element)] = x;
    shadow_y[slot(element)] = y;
    return 1;
}
int func_00505DD0(unsigned int group, int element) {
    CHECK(group == GROUP);
    (void)slot(element);
    return 1;
}
int func_00506860(int element, int text, int colour, float x, float y, float w, float h) {
    CHECK(x > 0.9f && y > 0.3f && y < 0.75f && w == h);
    text_of[slot(element)] = (gaddr)text;
    colour_of[slot(element)] = (unsigned)colour;
    shown_of[slot(element)] = 1;
    return 1;
}
int func_004BA050(int by) {
    CHECK(by == 0);
    func_00505238(GROUP + 0x22, func_0045E038(0x236));
    return 0;
}
int func_004BA0D0(int by) {
    (void)by;
    return 0;
}
int func_004BA3B0(int by) {
    (void)by;
    return 0;
}
int func_004BA490(int by) {
    (void)by;
    return 0;
}
void func_004BA620(void) {
    ++highlights;
}
void func_004BA6D8(void) {
    ++highlights;
}
void func_004BA928(void) {
    ++closed;
}
void func_004B9DF8__game(void) {}
void func_004BA888__game(void) {
    /* The game's own reader: Cross runs the row's action. */
    if (func_004983E8(6) == 1 && GREF(int32_t, RECORD_ROW) == 5) {
        func_004BA338(1);
    }
}
void func_004BA958__game(void) {
    GREF(int32_t, 0x002217E0u) = GROUP;
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 4; ++j) {
            GREF(int32_t, TABLE + 20u * (gaddr)i + 4u * (gaddr)j) = rows[i][j];
        }
        shown_of[rows[i][2]] = shown_of[rows[i][3]] = 1;
        func_00505238(GROUP + rows[i][2], func_0045E038(0x2347 + i));
    }
    for (int i = 0x18; i <= 0x20; ++i) {
        shown_of[i] = 1;
    }
}

/* The port's options: ten, the third with an accent, and one item of a mod. */
static int option_rows = 10, stepped_row = -1, stepped_by;

int openrac_game_option_rows(void) {
    return option_rows;
}
void openrac_game_option_row_text(int row, char* label, char* value, int size) {
    snprintf(label, (size_t)size, row == 2 ? "R\x8Csolution" : "Row %d", row);
    snprintf(value, (size_t)size, "Value %d", row);
}
void openrac_game_option_step(int row, int by) {
    stepped_row = row;
    stepped_by = by;
}
void openrac_game_option_word(const char* english, char* out, int size) {
    snprintf(out, (size_t)size, "%s", english);
}
int openrac_mod_pages_items(int pause) {
    CHECK(pause == 0);
    return 1;
}
int openrac_mod_pages_label(int pause, int index, char* out, int size) {
    CHECK(pause == 0 && index == 0);
    return snprintf(out, (size_t)size, "A mod");
}
int openrac_mod_pages_view_of(openrac_mod_pages_view* out) {
    memset(out, 0, sizeof *out);
    strcpy(out->title, "Title");
    out->rows = 9;
    out->cursor = 8;
    for (int i = 0; i < 9; ++i) {
        snprintf(out->row[i].label, sizeof out->row[i].label, "Line %d", i);
    }
    return 1;
}

/* What a mod is told of the rows, and whether it draws them itself. */
static int mod_draws, told_first, told_count, told_total, told_cursor;

int openrac_menu_rows_options(
    int first, int count, int total, int cursor, const openrac_menu_row_box* boxes
) {
    CHECK(boxes == NULL);
    told_first = first;
    told_count = count;
    told_total = total;
    told_cursor = cursor;
    return mod_draws;
}
int openrac_menu_rows_mod_page(int first, int count, const openrac_menu_row_box* boxes) {
    CHECK(boxes == NULL);
    told_first = first;
    told_count = count;
    return mod_draws;
}

int openrac_game_language = 1;
static int kept_language, kept_subtitles = -1;
void (*openrac_game_on_frame)(unsigned frame);
const openrac_mod_pages_host* openrac_game_mod_pages;

int openrac_game_option(const char* key, int fallback) {
    return strcmp(key, "game_subtitles") == 0 ? 1 : fallback;
}
void openrac_game_set_option(const char* key, int value) {
    if (strcmp(key, "game_language") == 0) {
        kept_language = value;
    } else if (strcmp(key, "game_subtitles") == 0) {
        kept_subtitles = value;
    }
}

/* The control options, every row different for each of four players, by `seed`: up/down, left/right and
 * speed by camera mode, the camera mode twice, the vibration, and quick select's pause for all. */
static void set_controls(int seed) {
    for (int i = 0; i < 3 * 3 * 4; ++i) {
        GREF(int32_t, 0x00171D50u + 4u * (gaddr)i) = seed + i;
    }
    for (int i = 0; i < 4; ++i) {
        GREF(uint8_t, 0x00171DE0u + (gaddr)i) = (uint8_t)(seed + i);
        GREF(uint8_t, 0x00171DECu + (gaddr)i) = (uint8_t)(seed + 2 * i);
        GREF(int32_t, 0x001711D0u + 4u * (gaddr)i) = seed + 3 * i;
    }
    GREF(uint8_t, 0x00171DF4u) = (uint8_t)(seed + 1);
}

static int controls_are(int seed) {
    int same = GREF(uint8_t, 0x00171DF4u) == (uint8_t)(seed + 1);

    for (int i = 0; i < 3 * 3 * 4; ++i) {
        same &= GREF(int32_t, 0x00171D50u + 4u * (gaddr)i) == seed + i;
    }
    for (int i = 0; i < 4; ++i) {
        same &= GREF(uint8_t, 0x00171DE0u + (gaddr)i) == (uint8_t)(seed + i);
        same &= GREF(uint8_t, 0x00171DECu + (gaddr)i) == (uint8_t)(seed + 2 * i);
        same &= GREF(int32_t, 0x001711D0u + 4u * (gaddr)i) == seed + 3 * i;
    }
    return same;
}

static void press(int code) {
    button = code;
    func_004BA888();
}

int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);

    /* The game's page: the wide picture's row says Video, the progressive scan's is off. */
    func_004BA958();
    CHECK(strcmp(shown_text(0x25), "VIDEO") == 0 && strcmp(shown_text(0x17), "") == 0);
    CHECK(GREF(int32_t, TABLE + 6 * 20) == 0);
    CHECK(shown_of[0x18] && !shown_of[0x82]);
    for (int i = 0x80; i < 0x88; ++i) {
        CHECK(shadow_of[i] == 0x40000000u);
        CHECK(shadow_x[i] == 2.0f / 512.0f && shadow_y[i] == 2.0f / 384.0f);
    }

    /* Cross on it: the port's rows on the eight bars, the sliders away. */
    GREF(int32_t, RECORD_ROW) = 5;
    press(1);
    CHECK(GREF(int32_t, RECORD_ROW) == 0 && !shown_of[0x18] && !shown_of[0x22]);
    press(0);
    CHECK(strcmp(shown_text(0x2B), "ROW 0") == 0 && strcmp(shown_text(0x80), "VALUE 0") == 0);
    CHECK(strcmp(shown_text(0x23), "ROW 7") == 0);
    CHECK(colour_of[0x2B] == 0x80D0D0D0u && colour_of[0x80] == colour_of[0x2B]);
    /* An accented letter is this font's: 0x80 and its number. */
    CHECK(strcmp(shown_text(0x28), "R\x80\x14SOLUTION") == 0);

    /* Down to the ninth row: the bars move. Left and Right step the row under the cursor. */
    for (int i = 0; i < 8; ++i) {
        press(6);
    }
    CHECK(GREF(int32_t, RECORD_ROW) == 7 && strcmp(shown_text(0x23), "ROW 8") == 0);
    CHECK(colour_of[0x2B] == 0x80808080u && colour_of[0x80] == colour_of[0x2B]);
    CHECK(colour_of[0x23] == 0x80D0D0D0u && colour_of[0x87] == colour_of[0x23]);
    press(7);
    CHECK(stepped_row == 8 && stepped_by == -1);
    press(8);
    CHECK(stepped_row == 8 && stepped_by == 1);

    /* Up from the first row is the last: the mod's item, whose page Cross opens. */
    press(6);
    press(6);
    press(6);
    CHECK(GREF(int32_t, RECORD_ROW) == 0 && strcmp(shown_text(0x2B), "ROW 0") == 0);
    press(5);
    CHECK(strcmp(shown_text(0x23), "A mod") == 0);
    CHECK(told_first == 3 && told_count == 8 && told_total == 11 && told_cursor == 10);
    /* A mod draws the rows itself: the bars are empty, the cursor stays. */
    mod_draws = 1;
    press(0);
    CHECK(strcmp(shown_text(0x23), "") == 0 && strcmp(shown_text(0x2B), "") == 0);
    CHECK(GREF(int32_t, RECORD_ROW) == 7);
    mod_draws = 0;
    rac4_options_install();
    CHECK(openrac_game_mod_pages->shown() == -1);
    press(1);
    CHECK(openrac_game_mod_pages->shown() == 0);
    press(0);
    CHECK(strcmp(shown_text(0x2B), "Title") == 0 && strcmp(shown_text(0x23), "Line 8") == 0);
    CHECK(GREF(int32_t, RECORD_ROW) == 7);
    CHECK(told_first == 2 && told_count == 7);
    /* A mod draws the page's rows: the title stays. */
    mod_draws = 1;
    press(0);
    CHECK(strcmp(shown_text(0x2B), "Title") == 0 && strcmp(shown_text(0x23), "") == 0);
    mod_draws = 0;
    openrac_game_mod_pages->go_back();
    press(0);
    CHECK(strcmp(shown_text(0x2B), "ROW 0") == 0);

    /* Fewer rows than before: the cursor stays on one. */
    press(5);
    option_rows = 3;
    press(0);
    CHECK(GREF(int32_t, RECORD_ROW) == 3 && strcmp(shown_text(0x23), "") == 0);
    CHECK(told_first == 0 && told_count == 4 && told_total == 4 && told_cursor == 3);

    /* Triangle: the game's rows again, the cursor on Video. */
    press(2);
    CHECK(GREF(int32_t, RECORD_ROW) == 5 && strcmp(shown_text(0x25), "VIDEO") == 0);
    CHECK(shown_of[0x18] && shown_of[0x22] && !shown_of[0x80]);
    CHECK(strcmp(shown_text(0x2B), "2347") == 0);
    CHECK(colour_of[0x24] == 0x80404040u);

    /* The levels' own copy of the row opens it too. Start closes every page. */
    func_L00_006421B8(1);
    press(0);
    CHECK(strcmp(shown_text(0x25), "VIDEO") != 0);
    press(13);
    CHECK(closed == 1);
    func_004B9DF8();

    /* Each frame: the game's wide picture off, its options kept for the next run. */
    GREF(uint8_t, 0x00171DEBu) = 1;
    GREF(uint8_t, 0x00171DF5u) = 4;
    GREF(uint8_t, 0x00171D3Du) = 1;
    GREF(int32_t, 0x00171D4Cu) = 1024;
    openrac_game_on_frame(1);
    /* The first program's own values stay: nothing was set yet. */
    CHECK(GREF(uint8_t, 0x00171D3Du) == 1 && GREF(int32_t, 0x00171D4Cu) == 1024);
    CHECK(GREF(uint8_t, 0x00171DEBu) == 0);
    CHECK(kept_language == 3 && openrac_game_language == 3);
    CHECK(GREF(uint8_t, 0x00171D3Eu) == 1 && kept_subtitles == 1);

    /* A quit to the title starts the program anew with subtitles off: the player's choice stays. */
    GREF(uint8_t, 0x00171D3Eu) = 0;
    rac4_options_restarted();
    openrac_game_on_frame(2);
    CHECK(GREF(uint8_t, 0x00171D3Eu) == 1 && kept_subtitles == 1);

    /* So do the help text and the dialogue volume, switched off or silent as well. */
    GREF(uint8_t, 0x00171D3Du) = 0;
    GREF(int32_t, 0x00171D4Cu) = 0;
    openrac_game_on_frame(3);
    GREF(uint8_t, 0x00171D3Du) = 1;
    GREF(int32_t, 0x00171D4Cu) = 1024;
    rac4_options_restarted();
    openrac_game_on_frame(4);
    CHECK(GREF(uint8_t, 0x00171D3Du) == 0 && GREF(int32_t, 0x00171D4Cu) == 0);

    /* A save brings its own, which the next quit keeps. */
    GREF(uint8_t, 0x00171D3Du) = 1;
    GREF(int32_t, 0x00171D4Cu) = 409;
    openrac_game_on_frame(5);
    CHECK(GREF(uint8_t, 0x00171D3Du) == 1 && GREF(int32_t, 0x00171D4Cu) == 409);
    GREF(uint8_t, 0x00171D3Du) = 0;
    GREF(int32_t, 0x00171D4Cu) = 1024;
    rac4_options_restarted();
    openrac_game_on_frame(6);
    CHECK(GREF(uint8_t, 0x00171D3Du) == 1 && GREF(int32_t, 0x00171D4Cu) == 409);

    /* The control options of all four players the same way, a save's after them, and nothing beside them. */
    set_controls(5);
    openrac_game_on_frame(7);
    set_controls(0);
    GREF(int32_t, 0x00171D44u) = 700; /* a volume the game hands on itself */
    rac4_options_restarted();
    openrac_game_on_frame(8);
    CHECK(controls_are(5) && GREF(int32_t, 0x00171D44u) == 700);
    set_controls(90);
    openrac_game_on_frame(9);
    CHECK(controls_are(90));
    set_controls(0);
    rac4_options_restarted();
    openrac_game_on_frame(10);
    CHECK(controls_are(90));

    free(openrac_guest_base);
    puts("rac4 options: ok");
    return 0;
}
