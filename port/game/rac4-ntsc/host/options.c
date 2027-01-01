/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's options: the port's Video page in the pause menu's and the title's audio and video
 * options, the game's own wide picture kept off, and the options a console forgets at power off
 * remembered between runs, as Up Your Arsenal's port has them (rac3-pal/host/options.c).
 *
 * The page (built by 0x004BA958 from the disc's layout 0x25, its record of five words a player at
 * 0x0030A490: state, the row chosen, three pictures) has eight rows, at 0x003D9528, five words each:
 * enabled, the row's bar, its name's element, its value's, and the action, called with 1 for Cross
 * and Right, -1 for Left and 0 to show the value. From the top: stereo (+8 of the options at
 * 0x00171D38), subtitles (+6), three volumes whose values are sliders (+0xC, +0x10, +0x14), the
 * wide picture (+0xB3), the progressive scan (0x0021DE6C) and the help text (+5).
 *
 * The window's picture has the player's shape (the Video page's Picture), so the game's own 16:9,
 * which narrows the interface for a television that stretches it back, is kept off, and its row
 * gives its place to the Video page: Cross on it shows the port's rows (game_host.h,
 * openrac_game_option_*) on the same eight bars, moving with the cursor. The progressive scan's row
 * is off: it only changes the television's signal, and the window draws at its own resolution.
 *
 * The mods' main-menu items are the Video page's last rows, after the port's own, and a mod's page
 * (openrac_mod_pages_host) is shown on the same bars.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "draw_state.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "rac4_version.h"

/* The options block, resident: one for every program. */
#define OPTIONS 0x00171D38u
#define OPTION_HELP (OPTIONS + 0x05u)      /* a byte */
#define OPTION_SUBTITLES (OPTIONS + 0x06u) /* a byte */
#define OPTION_SOUND (OPTIONS + 0x08u)     /* a word: 0 or 1 */
#define OPTION_DIALOGUE (OPTIONS + 0x14u)  /* a word: 0 to 1024 */
#define OPTION_WIDESCREEN (OPTIONS + 0xB3u)
/* The control options: up/down, left/right and turn speed, words [option][camera mode][player], four
 * players a row; each player's camera mode, as the options and as his hero have it; the vibration, a byte
 * a pad, and after its eight whether quick select pauses the game. */
#define OPTION_LOOK (OPTIONS + 0x18u)
#define OPTION_CAMERA (OPTIONS + 0xA8u)
#define OPTION_VIBRATION (OPTIONS + 0xB4u)
#define CHOSEN_CAMERA 0x001711D0u
/* A byte: 0 and 1 English, 2 French, 3 German, 4 Spanish, 5 Italian. */
#define OPTION_LANGUAGE (OPTIONS + 0xBDu)

#define PAGE_GROUP 0x002217E0u /* the page's group: its elements' numbers are counted from it */
#define PAGE_RECORDS 0x0030A490u
#define RECORD_BYTES 0x14u
#define RECORD_ROW 0x04u
#define ROWS_TABLE 0x003D9528u
#define ROW_BYTES 0x14u
#define ROW_NAME 0x08u
#define ROW_VALUE 0x0Cu

#define FIRST_SLIDER 0x18 /* the volumes' sliders: three elements each */
#define LAST_SLIDER 0x20
#define OWN_VALUES 0x80 /* the port's own values, one a row, past the page's elements */

enum {
    ROWS = RAC4_OPTION_ROWS,
    ROW_VIDEO = 5,
    FIRST_VOLUME = 2,
    LAST_VOLUME = 4
};

#define BUTTONS_OF_MENUS 6 /* 0x004983E8's argument in the page's own reader */

/* The menus' buttons (0x004983E8) and sounds (0x00497980). */
enum {
    BUTTON_CROSS = 1,
    BUTTON_TRIANGLE = 2,
    BUTTON_UP = 5,
    BUTTON_DOWN = 6,
    BUTTON_LEFT = 7,
    BUTTON_RIGHT = 8,
    BUTTON_START = 13
};

/* A row's colours, as the page's own (0x004BA6D8, 0x004BA620): chosen, not chosen, switched off. */
#define COLOUR_CHOSEN 0x80D0D0D0u
#define COLOUR_ROW 0x80808080u
#define COLOUR_OFF 0x80404040u
#define COLOUR_SHADOW 0x40000000u

enum {
    SOUND_MOVE = 0,
    SOUND_CHOOSE = 0x10,
    SOUND_BACK = 0xC
};

#define TEXT_BYTES 0x40u

int func_00505B20(void);
int func_004983E8(int layer);
int func_00497980(int sound);
gaddr func_0045E038(int text);
int func_00504D68(int element, unsigned int flag, unsigned int on);
int func_00504F68(unsigned int element, int shown);
int func_00505238(int element, gaddr text);
int func_00505328(int element, unsigned colour);
int func_005049B8(int element, unsigned colour);  /* its shadow's */
int func_005048B8(int element, float x, float y); /* where its shadow lies */
int func_00505DD0(unsigned int group, int element);
int func_00506860(int element, int text, int colour, float x, float y, float w, float h);
int func_004BA050(int by);
int func_004BA0D0(int by);
int func_004BA490(int by);
void func_004BA620(void);
void func_004BA6D8(void);
void func_004BA928(void);
void func_004B9DF8__game(void);
void func_004BA888__game(void);
void func_004BA958__game(void);

static int video_open;
static int option_count;  /* the port's option rows of the Video page, the mods' items after */
static int first_row;     /* the row on the topmost bar */
static int mod_item = -1; /* the mod's main-menu item whose page shows, -1 none */

/* The names and values of the eight bars, in game memory: 0 until the first page. */
static gaddr s_texts;

static gaddr name_text(int bar) {
    return s_texts + (gaddr)bar * 2u * TEXT_BYTES;
}

static gaddr value_text(int bar) {
    return name_text(bar) + TEXT_BYTES;
}

/* Element `number` of the page. */
static int element(int number) {
    return RAC4_WORD(int32_t, PAGE_GROUP) + number;
}

static int row_element(int bar, unsigned word) {
    return element(RAC4_WORD(int32_t, ROWS_TABLE + (gaddr)bar * ROW_BYTES + word));
}

/* The bar the cursor is on, of the player the interface is updated for. */
static int32_t* cursor(void) {
    return &RAC4_WORD(int32_t, PAGE_RECORDS + (gaddr)func_00505B20() * RECORD_BYTES + RECORD_ROW);
}

/* The port's texts come in Ratchet & Clank's code (options_menu.cpp, game_text: a vowel's four
 * accents, acute, grave, circumflex and diaeresis, from 0x80 for A, capitals then small letters,
 * E, I, O and U eight further on each; then N, C and the sharp s). This font has the letters of
 * Latin 1, as 0x80 and the letter's number (0x00454258; the numbers read off font 0's page). */
static unsigned font_letter(unsigned code) {
    static const uint8_t vowels[5][8] = {
        {0x0C, 0x0B, 0x0D, 0x0F, 0x29, 0x28, 0x2A, 0x2C},
        {0x14, 0x13, 0x15, 0x16, 0x31, 0x30, 0x32, 0x33},
        {0x18, 0x17, 0x19, 0x1A, 0x35, 0x34, 0x36, 0x37},
        {0x1D, 0x1C, 0x1E, 0x20, 0x3A, 0x39, 0x3B, 0x3D},
        {0x23, 0x22, 0x24, 0x26, 0x40, 0x3F, 0x41, 0x42},
    };
    static const uint8_t others[5] = {0x1B, 0x38, 0x12, 0x2F, 0x27};

    if (code >= 0x80 && code < 0xA8) {
        return vowels[(code - 0x80) / 8][code % 8];
    }

    return code >= 0xA8 && code < 0xAD ? others[code - 0xA8] : 0;
}

/* Puts `text`, in Ratchet & Clank's code, at `at` in this font's, cut to the text's room. */
static void put_text(gaddr at, const char* text) {
    uint8_t* const out = (uint8_t*)G(at);
    unsigned used = 0;

    for (const uint8_t* c = (const uint8_t*)text; *c != 0; ++c) {
        const unsigned letter = font_letter(*c);

        if (used + (letter != 0 ? 2u : 1u) >= TEXT_BYTES) {
            break;
        }

        if (letter != 0) {
            out[used++] = 0x80;
            out[used++] = (uint8_t)letter;
        } else {
            out[used++] = *c < 0x80 ? *c : (uint8_t)'?';
        }
    }

    out[used] = 0;
}

/* Shows bar `bar`'s name and value. */
static void show_bar(int bar, const char* name, const char* value) {
    put_text(name_text(bar), name);
    put_text(value_text(bar), value);
    func_00505238(row_element(bar, ROW_NAME), name_text(bar));
    func_00505238(element(OWN_VALUES + bar), value_text(bar));
}

/* Hides the game's values and sliders and shows the port's in their place, or the other way. */
static void show_own(int own) {
    for (int bar = 0; bar < ROWS; ++bar) {
        if (bar < FIRST_VOLUME || bar > LAST_VOLUME) {
            func_00504F68((unsigned)row_element(bar, ROW_VALUE), !own);
        }

        func_00504F68((unsigned)element(OWN_VALUES + bar), own);
    }

    for (int number = FIRST_SLIDER; number <= LAST_SLIDER; ++number) {
        func_00504F68((unsigned)element(number), !own);
    }
}

/* Gives the port's rows the colours of the page's: the disc's page never colours the port's own
 * values, and leaves the name of a row it has switched off dark. */
static void colour_bars(void) {
    for (int bar = 0; bar < ROWS; ++bar) {
        const unsigned colour = bar == *cursor() ? COLOUR_CHOSEN : COLOUR_ROW;

        func_00505328(row_element(bar, ROW_NAME), colour);
        func_00505328(element(OWN_VALUES + bar), colour);
    }
}

/* Puts a word of the port's in capitals, as the game writes all of this page. The codes are
 * font_letter's: a vowel's small letters are four past its capitals, n's and c's one. */
static void capitals(char* text) {
    for (uint8_t* c = (uint8_t*)text; *c != 0; ++c) {
        if (*c >= 'a' && *c <= 'z') {
            *c = (uint8_t)(*c - 0x20);
        } else if (*c >= 0x80 && *c < 0xA8) {
            *c &= (uint8_t)~4u;
        } else if (*c == 0xA9 || *c == 0xAB) {
            --*c;
        }
    }
}

/* The Video row's name, its value none. */
static void name_video_row(void) {
    char word[TEXT_BYTES];

    openrac_game_option_word("Video", word, (int)sizeof word);
    capitals(word);
    put_text(name_text(ROW_VIDEO), word);
    put_text(value_text(ROW_VIDEO), "");
    func_00505238(row_element(ROW_VIDEO, ROW_NAME), name_text(ROW_VIDEO));
    func_00505238(row_element(ROW_VIDEO, ROW_VALUE), value_text(ROW_VIDEO));
}

/* Moves the cursor to bar `bar`. */
static void choose_bar(int bar) {
    func_004BA620();
    *cursor() = bar;
    func_004BA6D8();
}

/* How many rows the Video page has: the port's options, then the mods' items. */
static int video_rows(void) {
    option_count = openrac_game_option_rows();
    return option_count + openrac_mod_pages_items(0);
}

static void video_show(void) {
    if (video_rows() <= 0) {
        return;
    }

    video_open = 1;
    first_row = 0;
    show_own(1);
    choose_bar(0);
}

/* Puts the game's rows back, the cursor on the Video row. */
static void video_hide(void) {
    static const uint16_t names[ROWS] = RAC4_OPTION_NAMES;

    video_open = 0;
    mod_item = -1;
    show_own(0);

    for (int bar = 0; bar < ROWS; ++bar) {
        func_00505238(row_element(bar, ROW_NAME), func_0045E038(names[bar]));
    }

    for (int bar = 0; bar < ROWS; ++bar) {
        const int on = RAC4_WORD(int32_t, ROWS_TABLE + (gaddr)bar * ROW_BYTES) != 0;

        func_00505328(row_element(bar, ROW_NAME), on ? COLOUR_ROW : COLOUR_OFF);
    }

    name_video_row();
    func_004BA050(0);
    func_004BA0D0(0);
    RAC4_SHOW_PROGRESSIVE();
    func_004BA490(0);
    choose_bar(ROW_VIDEO);
}

/* Moves the cursor by `by` rows among `rows`, past the ends to the other one, the bars with it. */
static void move(int by, int rows) {
    const int row = (first_row + *cursor() + by + rows) % rows;

    if (row < first_row) {
        first_row = row;
    } else if (row >= first_row + ROWS) {
        first_row = row - ROWS + 1;
    }

    choose_bar(row - first_row);
    func_00497980(SOUND_MOVE);
}

/* The Video page's rows on the bars. */
static void show_rows(int rows) {
    char name[TEXT_BYTES], value[TEXT_BYTES];
    const int shown = rows - first_row < ROWS ? rows - first_row : ROWS;
    /* A mod may draw the rows in this page's place: the bars stay, empty. */
    const int drawn_by_mod =
        openrac_menu_rows_options(first_row, shown, rows, first_row + *cursor(), NULL);

    for (int bar = 0; bar < ROWS; ++bar) {
        const int row = first_row + bar;

        name[0] = value[0] = 0;

        if (drawn_by_mod) {
            show_bar(bar, "", "");
            continue;
        }

        if (row < option_count) {
            openrac_game_option_row_text(row, name, value, (int)TEXT_BYTES);
            capitals(name);
            capitals(value);
        } else if (row < rows) {
            openrac_mod_pages_label(0, row - option_count, name, (int)TEXT_BYTES);
        }

        show_bar(bar, name, value);
    }
}

/* A mod's page on the bars: its title, its rows and its footer, or its question; the bars kept on
 * the page's cursor. */
static void show_mod_page(void) {
    static openrac_mod_pages_view v;

    if (!openrac_mod_pages_view_of(&v)) {
        return;
    }

    const int rows = v.asking ? 1 : v.rows + v.footer_lines;
    const int chosen = v.asking ? 0 : v.cursor;
    /* The title keeps the first bar. */
    const int room = ROWS - 1, top = chosen < room ? 0 : chosen - room + 1;
    const int left = v.asking || top > v.rows ? 0 : v.rows - top;
    /* A mod may draw the page's rows in its place, not its question. */
    const int drawn_by_mod = openrac_menu_rows_mod_page(top, left < room ? left : room, NULL);

    show_bar(0, v.title, "");

    for (int bar = 1; bar < ROWS; ++bar) {
        const int row = top + bar - 1;

        if (row >= rows) {
            show_bar(bar, "", "");
        } else if (v.asking) {
            show_bar(bar, v.question, "");
        } else if (row < v.rows) {
            const char* const label = drawn_by_mod ? "" : v.row[row].label;
            const char* const value = drawn_by_mod ? "" : v.row[row].value;

            show_bar(bar, label, value);
        } else {
            show_bar(bar, v.footer[row - v.rows], "");
        }
    }

    if (*cursor() != chosen - top + 1) {
        choose_bar(chosen - top + 1);
    }
}

static int mod_shown(void) {
    return mod_item;
}

/* Returns 0: the items open from the options page only. */
static int mod_main_menu(void) {
    return 0;
}

static void mod_open_main(int index) {
    (void)index;
}

/* Back to the Video page's rows. */
static void mod_go_back(void) {
    if (mod_item >= 0) {
        mod_item = -1;
        first_row = 0;
        choose_bar(0);
    }
}

static void mod_sound(int cue) {
    (void)cue;
    func_00497980(SOUND_CHOOSE);
}

static const openrac_mod_pages_host mod_pages = {
    .shown = mod_shown,
    .main_menu = mod_main_menu,
    .open_main = mod_open_main,
    .go_back = mod_go_back,
    .sound = mod_sound,
};

/* 0x004BA958: builds the page. The port adds a value of its own to each bar, which the volumes'
 * have none of, and names the wide picture's row. */
void func_004BA958(void) {
    if (s_texts == 0) {
        s_texts = openrac_guest_static(ROWS * 2u * TEXT_BYTES);
    }

    func_004BA958__game();
    video_open = 0;
    mod_item = -1;

    for (int bar = 0; bar < ROWS; ++bar) {
        /* The page's own values stand at 0.924 of the width, and each at its name's height. */
        static const float height[8] =
            {0.305f, 0.365f, 0.423f, 0.481f, 0.538f, 0.599f, 0.659f, 0.716f};
        const int own = element(OWN_VALUES + bar);

        put_text(value_text(bar), "");
        func_00506860(
            own, (int)value_text(bar), (int)COLOUR_ROW, 0.924f, height[bar], 1.11f, 1.11f
        );

        /* Aligned as they are: 0x1407. */
        for (int bit = 0; bit < 32; ++bit) {
            func_00504D68(own, 1u << bit, (0x1407 >> bit) & 1);
        }

        func_005049B8(own, COLOUR_SHADOW);
        func_005048B8(own, 2.0f / 512.0f, 2.0f / 384.0f);
        func_00504F68((unsigned)own, 0);
        func_00505DD0((unsigned)element(0), own);
    }

#ifdef RAC4_OPTION_PROGRESSIVE
    RAC4_WORD(int32_t, ROWS_TABLE + RAC4_OPTION_PROGRESSIVE * ROW_BYTES) = 0;
#endif
    name_video_row();
}

/* 0x004B9DF8: takes the page down. */
void func_004B9DF8(void) {
    video_open = 0;
    mod_item = -1;
    func_004B9DF8__game();
}

/* 0x004BA338: the wide picture's row: Cross or Right opens the port's page; the byte stays off. */
void func_004BA338(int by) {
    GREF(uint8_t, OPTION_WIDESCREEN) = 0;
    name_video_row();

    if (by > 0) {
        func_00497980(SOUND_CHOOSE);
        video_show();
    }
}

/* The levels' copy of it, under a name of its own: their page's table of rows calls this one. */
void func_L00_006421B8(int by);

void func_L00_006421B8(int by) {
    func_004BA338(by);
}

/* 0x004BA888: the page's buttons, each frame it is up. */
void func_004BA888(void) {
    if (!video_open) {
        func_004BA888__game();
        return;
    }

    /* While a mod's page shows, the port reads the pad itself (mod_ui.cpp). */
    if (mod_item >= 0) {
        show_mod_page();
        colour_bars();
        return;
    }

    int rows = video_rows();
    const int row = first_row + *cursor();
    const int button = func_004983E8(BUTTONS_OF_MENUS);

    switch (button) {
        case BUTTON_START:
            func_004BA928();
            return;
        case BUTTON_TRIANGLE:
            func_00497980(SOUND_BACK);
            video_hide();
            return;
        case BUTTON_UP:
        case BUTTON_DOWN:
            move(button == BUTTON_UP ? -1 : 1, rows);
            break;
        case BUTTON_CROSS:
        case BUTTON_RIGHT:
        case BUTTON_LEFT:
            if (row < option_count) {
                openrac_game_option_step(row, button == BUTTON_LEFT ? -1 : 1);
                func_00497980(SOUND_CHOOSE);
            } else if (button == BUTTON_CROSS) {
                func_00497980(SOUND_CHOOSE);
                mod_item = row - option_count;
                return;
            }

            break;
        default:
            break;
    }

    /* A step may take a row away (the HUD's, with the picture's shape): the cursor stays on one. */
    rows = video_rows();

    if (first_row > 0 && first_row + ROWS > rows) {
        first_row = rows > ROWS ? rows - ROWS : 0;
    }

    if (first_row + *cursor() >= rows && rows > 0) {
        choose_bar(rows - 1 - first_row);
    }

    show_rows(rows);
    colour_bars();
}

/* The console's language for the game's and back (0x0045FA18): 0 for none. */
static int console_language(int game) {
    static const uint8_t codes[6] = {1, 1, 2, 4, 3, 5};

    return game >= 0 && game < 6 ? codes[game] : 0;
}

static void (*s_previous_on_frame)(unsigned frame);
static int s_restored; /* the kept options are back in the program that runs */

/* What a quit to the title would reset, as it last was in this run; s_kept once it was read. All of it is
 * in a save too. */
static const struct {
    gaddr at;
    unsigned bytes;
} kept_options[] = {
    {OPTION_HELP, 1},
    {OPTION_DIALOGUE, 4},
    {OPTION_LOOK, 3 * 3 * 4 * 4},
    {OPTION_CAMERA, 10},
    {OPTION_VIBRATION, 8 + 1},
    {CHOSEN_CAMERA, 10 * 4},
};

static int s_kept;
static uint8_t s_kept_bytes[1 + 4 + 144 + 10 + 9 + 40];

/* Reads the kept options, or puts them back. */
static void keep_options(int back) {
    uint8_t* kept = s_kept_bytes;

    for (unsigned i = 0; i < sizeof kept_options / sizeof *kept_options; ++i) {
        void* const game = G(kept_options[i].at);

        memcpy(back ? game : kept, back ? kept : game, kept_options[i].bytes);
        kept += kept_options[i].bytes;
    }
}

/* The game started its program anew (a quit to the title): its options are the defaults again, but for
 * those it hands itself (0x001579F0: stereo, the first two volumes, the wide picture, the language). The
 * subtitles, the dialogue volume, the help text and every control option are missing there, so on the
 * console a quit resets them. That the port keeps them is its own choice, not the disc's. */
void rac4_options_restarted(void) {
    s_restored = 0;
}

/* Each frame: the wide picture off, and the options as the player left them, for the next run. */
static void on_frame(unsigned frame) {
    if (s_previous_on_frame != NULL) {
        s_previous_on_frame(frame);
    }

    GREF(uint8_t, OPTION_WIDESCREEN) = 0;

    /* A program's first frame puts back what was kept: the game's own values are its defaults. */
    if (!s_restored) {
        const int subtitles = openrac_game_option("game_subtitles", -1);
        const int sound = openrac_game_option("game_playback", -1);

        s_restored = 1;

        if (subtitles == 0 || subtitles == 1) {
            GREF(uint8_t, OPTION_SUBTITLES) = (uint8_t)subtitles;
        }

        if (sound == 0 || sound == 1) {
            GREF(int32_t, OPTION_SOUND) = sound;
        }

        if (s_kept) {
            keep_options(1);
        }
    }

    /* Read each frame: a save that is loaded brings its own. */
    s_kept = 1;
    keep_options(0);

    const int language = console_language(GREF(uint8_t, OPTION_LANGUAGE));

    if (language > 0) {
        openrac_game_set_option("game_language", language);
        openrac_game_language = language;
        openrac_say_in(language);
    }

    openrac_game_set_option("game_subtitles", GREF(uint8_t, OPTION_SUBTITLES) != 0);
    openrac_game_set_option("game_playback", GREF(int32_t, OPTION_SOUND));
}

/* Starts the options' part of the port: called once, before the game's main. */
void rac4_options_install(void) {
    s_previous_on_frame = openrac_game_on_frame;
    openrac_game_on_frame = on_frame;
    openrac_game_mod_pages = &mod_pages;
}
