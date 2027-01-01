/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * QUIT under Language on the title and ONLINE under New Game and Load in COOPERATIVE PLAY.
 *
 * Page 0x20 sends Single Player and Cooperative Play to 0x21, Multiplayer to 0x22, audio/video
 * options to 0xC and Language to 0x23 (seen in game code: title_menu_open, title_menu_choose_first,
 * title_menu_choose_second, title_menu_choose_patch_check, title_menu_choose_fourth,
 * title_menu_choose_language, av_options_build).
 *
 * The list has room for eight. Its count drives layout, cursor wrap and the move sound.
 * Back has no callback on the main page. The idle movie tests the page number (seen in game code:
 * title_menu_open, ui_list_create, ui_list_layout, ui_list_move_selection, ui_list_handle_input,
 * game_run_title_screen).
 *
 * The title's rows are 12 bytes each: whether it can be chosen, its text and what choosing it calls.
 * COOPERATIVE PLAY (0x004A2020) opens the page of New Game and Load (0x004A2158) once a second
 * controller is there. Here it opens always, as online nobody else sits at this console, and the
 * two rows ask for the controller. ONLINE goes where MULTIPLAYER goes (0x004A20C8), and tells the
 * menus there (0x00707C28) to begin with their page of the network, whose place the port's screens
 * take (mp_front.c). */
#include <string.h>

#include "draw_state.h"
#include "game/common/lib/mp_text.h"
#include "mp_front_live.h"
#include "mp_front_parts.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"

/* The two lists share the first player's box (seen in game code: title_menu_open,
 * title_start_menu_open, ui_list_open). */
enum {
    kMainEntries = 0x003D90B8u,
    kMainRows = 5,
    kCampaignRows = 2,
    kList = 0x00307254u,
    kCursor = 0x2C,
    kTextBytes = 32
};

/* Button set 3 starts on No. Back also returns zero (seen in game code: ui_message_box_open,
 * ui_message_box_handle_input, pause_menu_multiplayer_prompt_callback). */
enum {
    kNoYes = 3,
    kYes = 1,
    kSoundCancel = 0xC,
    kCallback = 0x18
};

/* Frames since the last input on the title (seen in game code: game_run_title_screen). */
enum {
    kIdleFrames = 0x0021E1D8u
};

/* The page of New Game and Load, its two rows, and whether it was opened for two players. */
#define TITLE_PAGE 0x21
#define TITLE_ROWS 0x003D90F8u
#define FOR_TWO 0x0021F66Cu
/* What the multiplayer menus begin with: 0 their first page, 2 the network's. */
#define MENUS_BEGIN 0x0021DE80u
#define BEGIN_NETWORK 2

#define SOUND_CHOSEN 0xB

/* One list entry (seen in game code: ui_list_set_items, ui_list_handle_input). */
typedef struct {
    uint32_t on;  /* The low byte enables the row. */
    gaddr text;   /* The game's font reads these bytes. */
    gaddr chosen; /* The list calls this address on Cross. */
} Row;

/* The title shows one list at a time. The final words reserve distinct guest addresses for
 * callbacks so the new rows never borrow another row's action. */
typedef struct {
    Row rows[kMainRows + 1]; /* The longer of the two lists with its extra row. */
    char label[kTextBytes];  /* The last row's text. */
    char prompt[kTextBytes]; /* The question stays up over the list. */
    uint32_t quit;           /* Opens the question. */
    uint32_t answer;         /* Receives the button number. */
    uint32_t online;         /* Opens the co-op games. */
} Title;

int func_004A1DE0(void);
int func_00157F98(void);
int func_004E21D8(unsigned sound, int a, int b);
int func_004E0858(void);
void func_0049B1A0(int slot, int page);
/* Installs the rows the game will lay out on opening the list. */
void func_004A0040__game(int box, int count, gaddr rows);
void func_004A20C8(void);
/* Opens the player's message box. A negative height fits it to the text. */
void func_0049E790(
    int box, gaddr text, gaddr callback, int buttons, int unused, int flag, int force, float height
);
/* Plays the menu cue and updates sound. */
void func_00497980(int sound);
/* Checks whether the missing pad warning can close. */
void func_004A1E28__game(void);
void func_004A2020__game(void);
void func_004A22E8__game(void);
void func_004A2308__game(void);

/* The game thread keeps the list in the port's guest memory across visits to the title. */
static Title* g_title;

/* Returns whether the player entered through COOPERATIVE PLAY. */
static int for_two(void) {
    return RAC4_WORD(int32_t, FOR_TWO) == 1;
}

/* Whether the second controller is missing; the game's own message says so. */
static int asks_for_controller(void) {
    if (!for_two() || func_004A1DE0() != 0) {
        return 0;
    }

    func_004A2020__game();

    return 1;
}

/* 0x004A2020, COOPERATIVE PLAY chosen. */
void func_004A2020(void) {
    if (func_004A1DE0() != 0) {
        func_004A2020__game();
        return;
    }

    func_004E21D8(SOUND_CHOSEN, 0, 0);
    func_004E0858();

    while (func_00157F98() != 0) {
    }

    RAC4_WORD(int32_t, FOR_TWO) = 1;
    func_0049B1A0(0, TITLE_PAGE);
}

/* Writes a translated string in the game's alphabet, including the Spanish question mark. */
static void title_text(char* out, const char* text) {
    uint16_t glyphs[UINT8_MAX + 1];

    rac4_front_glyphs(glyphs);
    mp_text_hud(out, kTextBytes, text, glyphs);
}

/* Shows the game's question over the list. Opening the box plays the selection sound and
 * takes the pad until it closes (seen in game code: ui_message_box_open). */
static void choose_quit(int unused) {
    (void)unused;
    title_text(g_title->prompt, openrac_say("Quit the game?"));
    func_0049E790(0, GADDR(g_title->prompt), GADDR(&g_title->answer), kNoYes, 0, 0, 0, -1.0f);
}

/* Receives the choice after the game closes the box (seen in game code: ui_message_box_confirm). */
static void answer_quit(int button) {
    /* Only an explicit Yes closes the window. No and Back leave the cursor on QUIT. */
    if (button == kYes) {
        func_00497980(SOUND_CHOSEN);
        openrac_game_request_quit();
    } else {
        func_00497980(kSoundCancel);
    }
}

/* Starts multiplayer on its network page for a co-op game. */
static void choose_online(int unused) {
    (void)unused;
    rac4_front_want_coop();
    func_004A20C8();
    RAC4_WORD(int32_t, MENUS_BEGIN) = BEGIN_NETWORK;
}

/* Gives the list and message box callbacks addresses the game can call through its tables. */
static void make_title(void) {
    g_title = G(openrac_guest_static(sizeof(Title)));
    const openrac_fn_entry entries[] = {
        {GADDR(&g_title->quit), (openrac_host_fn)choose_quit, "choose_quit"},
        {GADDR(&g_title->answer), (openrac_host_fn)answer_quit, "answer_quit"},
        {GADDR(&g_title->online), (openrac_host_fn)choose_online, "choose_online"},
    };

    openrac_guest_register(OPENRAC_OVERLAY_EXE, entries, sizeof entries / sizeof *entries);
}

/* Extends the two title lists before ui_list_open sizes and attaches the window. */
void func_004A0040(int box, int count, gaddr rows) {
    const int main_menu = box == 0 && count == kMainRows && rows == OPENRAC_DATA(kMainEntries)
                          && openrac_game_can_quit();
    const int coop =
        box == 0 && count == kCampaignRows && rows == OPENRAC_DATA(TITLE_ROWS) && for_two();

    /* All other pages, including the one-player card list, keep their own storage. */
    if (!main_menu && !coop) {
        func_004A0040__game(box, count, rows);
        return;
    }

    /* The registry and the port's static memory last for the run. */
    if (!g_title) {
        make_title();
    }

    /* ui_list_close leaves -1. ui_list_open reads the selected entry before checking it.
     * The card has already picked New Game or Load (seen in game code: title_start_menu_open). */
    int32_t* const cursor = &GREF(int32_t, OPENRAC_DATA(kList) + kCursor);

    /* A closed list or a selection from a longer page starts at the first game row. */
    if (*cursor < 0 || *cursor >= count) {
        *cursor = 0;
    }

    /* Copy the game's current translations, enabled flags and callbacks on each visit. */
    memcpy(g_title->rows, G(rows), (size_t)count * sizeof(Row));

    /* The extra row belongs to the current page, independent of the cursor. */
    Row* const extra = &g_title->rows[count];
    extra->on = 1;
    extra->text = GADDR(g_title->label);

    /* The campaign page stays available on devices without Quit. */
    if (main_menu) {
        title_text(g_title->label, openrac_say("QUIT"));
        extra->chosen = GADDR(&g_title->quit);
    } else {
        title_text(g_title->label, openrac_say("ONLINE"));
        extra->chosen = GADDR(&g_title->online);
    }

    func_004A0040__game(box, count + 1, GADDR(g_title->rows));
}

/* Keeps the idle movie from interrupting the question on page 0x20 (seen in game code:
 * title_menu_screen_get, game_run_title_screen). */
void func_004A1E28(void) {
    const gaddr message = OPENRAC_DATA(OPENRAC_PLAYER_MESSAGE);

    /* A second pad can dismiss its own warning but must leave the quit question up. */
    if (g_title && GREF(uint8_t, message)
        && GREF(gaddr, message + kCallback) == GADDR(&g_title->answer)) {
        RAC4_WORD(int32_t, kIdleFrames) = 0;
        return;
    }

    func_004A1E28__game();
}

/* 0x004A22E8, New Game chosen. */
void func_004A22E8(void) {
    if (!asks_for_controller()) {
        func_004A22E8__game();
    }
}

/* Opens Load once both local players have a controller. */
void func_004A2308(void) {
    /* Single player can load with one controller. */
    if (!asks_for_controller()) {
        func_004A2308__game();
    }
}
