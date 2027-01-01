/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The pages for a match with another computer in the front end (room_menu.h). They lie over the
 * title menu: while one is up, the front end's step and its drawing (seen in game code: FRONTEND
 * 0x019860, 0x01B240) give way to theirs, and its own state stays the title menu's, from which a
 * match begins (coop_start.c). With no page up both only pass the call on: a game for one player is
 * the same with them.
 *
 * The front end's functions that are called here, by the names in Secret Agent Clank's symbols:
 * func_L01_00E04A28 PAUSEMENU_Update, 00E222D0 HUDDIAG_Show, 00E22308 HUDDIAG_ShowFor, 00D66350
 * HUDDIAG_GetLastInput, 00E220B0 HUDDIAG_Terminate, 00E013A0 HUDSOUND_Play. */
#include "room_menu.h"

#include <stdio.h>
#include <string.h>

#include "coop.h"
#include "coop_start.h"
#include "game_protos.h"
#include "menu_mouse.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_ui.h"
#include "room_texts.h"

/* The originals (libraries.tsv). */
void func_L00_00FB13E0__game(void);
void func_L00_00FB2DC0__game(void);
void func_L16_00FAE738__game(void);

/* The first player's pad, as the front end asks for it. */
#define FIRST_PAD 1

/* The front end restarts the time to its films at the next step (FRONTEND 0x019860). */
#define FRONT_BUSY RAC5_FRONT_END(0x30A98u)
/* The place for a text that it puts together, and its size. */
#define FRONT_TEXT RAC5_FRONT_END(0x1974E0u)
#define FRONT_TEXT_BYTES 0x100u
/* The language of its table of texts. */
#define FRONT_LANGUAGE RAC5_FRONT_END(0x1E594Cu)

/* The message box's kinds: with Cross for "Ok", with Triangle for "Cancel" (FRONTEND 0x0138D0). */
#define BOX_OK 1
#define BOX_CANCEL 2
#define STEPS_OPEN 10u

/* The keys that one step takes, and the longest text. */
#define TYPED_MOST 16
#define PASTED_BYTES 256

/* What openrac_game_player_input answers for the keyboard and for the pad on the screen. On a
 * screen the system's keyboard would cover the page: there the pad enters the code. */
#define PLAYS_KEYBOARD 2
#define PLAYS_TOUCH 3

/* Whether the player's keys type into the code. */
static int typing;

int rac5_room_language(void) {
    return GREF(int32_t, FRONT_LANGUAGE);
}

void rac5_room_sound(int sound) {
    (void)func_L01_00E013A0(sound);
}

int rac5_room_rows(int row, uint32_t pressed) {
    GFRAME(list, RAC5_ROOM_LIST_BYTES);

    rac5_room_make_list(list, row);
    (void)func_L01_00E04A28(list, (int)pressed);

    return GREF(int32_t, list + RAC5_ROOM_LIST_SELECTED);
}

/* --- The message box --- */

/* Why there is no room. A text that is not the disc's own as it stands goes to the front end's
 * place for such texts: the box reads it when it is drawn. */
static gaddr trouble_text(const struct rac5_room_page* page) {
    enum rac5_room_own_text own;
    const int number = rac5_room_reason_text(page->reason, page->creating, &own);
    char* text = G(FRONT_TEXT);

    /* The port's. */
    if (number == 0) {
        rac5_room_own_text(own, rac5_room_language(), text, FRONT_TEXT_BYTES);
        return FRONT_TEXT;
    }

    const gaddr disc = rac5_room_disc_text(number);

    /* With the name of the other player. */
    if (number == RAC5_TEXT_HAS_LEFT) {
        const char* form = G(disc);
        const char* name = strstr(form, "%s");
        const int other = page->creating ? RAC5_TEXT_PLAYER_2 : RAC5_TEXT_PLAYER_1;

        snprintf(
            text,
            FRONT_TEXT_BYTES,
            "%.*s%s%s",
            (int)(name != NULL ? (size_t)(name - form) : strlen(form)),
            form,
            name != NULL ? (const char*)G(rac5_room_disc_text(other)) : "",
            name != NULL ? name + 2 : ""
        );

        return FRONT_TEXT;
    }

    return disc;
}

/* The front end steps the box itself, before this step and with the same buttons; it takes none in
 * its first few steps, and closes when nobody has asked for it for STEPS_OPEN of them. */
int rac5_room_ask(const struct rac5_room_page* page) {
    const int trouble = page->message == RAC5_ROOM_MESSAGE_TROUBLE;
    const int number = page->message == RAC5_ROOM_MESSAGE_CLOSING    ? RAC5_TEXT_DISCONNECTING
                       : page->message == RAC5_ROOM_MESSAGE_CREATING ? RAC5_TEXT_CREATING
                                                                     : RAC5_TEXT_CONNECTING;

    func_L01_00E222D0(
        trouble ? BOX_OK : BOX_CANCEL,
        trouble ? trouble_text(page) : rac5_room_disc_text(number),
        rac5_room_disc_text(trouble ? RAC5_TEXT_OK : RAC5_TEXT_CANCEL),
        0
    );
    func_L01_00E22308(STEPS_OPEN);

    return func_L01_00D66350() != 0;
}

void rac5_room_ask_no_more(void) {
    func_L01_00E220B0(0);
}

/* --- What the player does --- */

/* The code in the clipboard's text, once, when he pastes it. */
static void take_paste(int on, char code[RAC5_ROOM_PLACES + 1]) {
    static openrac_mp_ui* ui;
    const uint32_t owner = RAC5_ROOM_PAGE_CODE;
    char text[PASTED_BYTES];

    /* Made when it is needed first, and kept. */
    if (ui == NULL && on) {
        ui = openrac_mp_ui_create();
    }

    code[0] = 0;

    /* The window gives the clipboard only to a page that says it wants it. */
    if (on) {
        openrac_mp_ui_bind(ui, openrac_game_loaded_overlay(), owner, 1);

        /* It may be the whole message that the first player sent. */
        if (openrac_mp_ui_take_paste(ui, owner, text, sizeof text) > 0) {
            openrac_match_room_code_in(text, code);
        }
    } else if (typing) {
        openrac_mp_ui_blur();
    }
}

/* The keyboard types while the code's page is up and nothing lies over it. Returns how many keys
 * there are. */
static int take_keys(uint32_t typed[TYPED_MOST], char pasted[RAC5_ROOM_PLACES + 1]) {
    const struct rac5_room_page* page = rac5_room_page();
    const int plays = openrac_game_player_input(0, NULL, 0);
    const int on = page->kind == RAC5_ROOM_PAGE_CODE && page->message == RAC5_ROOM_MESSAGE_NONE
                   && plays != PLAYS_TOUCH;

    take_paste(on && plays == PLAYS_KEYBOARD, pasted);

    /* Said in each step while it is so, and once when it is over. */
    if (on || typing) {
        openrac_game_text_input(on);
    }

    typing = on;

    return on ? openrac_game_text_take(typed, TYPED_MOST) : 0;
}

/* rac5StepTitle, FRONTEND + 0x019860: the front end's step. */
void func_L00_00FB13E0(void) {
    uint32_t typed[TYPED_MOST];
    char pasted[RAC5_ROOM_PLACES + 1];
    const int count = take_keys(typed, pasted);
    const struct rac5_room_input input = {
        /* A message box of the title's own takes the buttons itself. */
        .multiplayer = rac5_coop_two_players_selected() && func_L01_00D66340() == 0,
        .two = rac5_coop_on(),
        .pressed = func_L01_00DD33A0(FIRST_PAD),
        .held = (uint32_t)func_L01_00DD3348(FIRST_PAD),
        .typed = typed,
        .typed_count = count,
        .pasted = pasted
    };

    /* The title menu itself. */
    if (!rac5_room_page_step(&input)) {
        func_L00_00FB13E0__game();
        return;
    }

    func_L01_00DFDDA0(RAC5_FRONT_GLOW);
    GREF(uint8_t, FRONT_BUSY) = 1;
}

/* rac5DrawTitle, FRONTEND + 0x01B240: the front end's drawing, but for the message box. */
void func_L00_00FB2DC0(void) {
    const struct rac5_room_page* page = rac5_room_page();

    /* The title's menu, films and messages. */
    if (page->kind == RAC5_ROOM_PAGE_NONE) {
        func_L00_00FB2DC0__game();
        return;
    }

    rac5_room_draw(page);
}

/* rac5DrawMatchMenu, LEVEL_16 + 0x1233B8: "Configure Game", the menu before a match. Of two
 * computers each shows both players' choices. */
void func_L16_00FAE738(void) {
    func_L16_00FAE738__game();

    /* The same at both. */
    if (rac5_coop_on()) {
        rac5_room_draw_names();
    }
}

int rac5_menu_room(int moved, int clicked, float x, float y) {
    const struct rac5_room_page* page = rac5_room_page();

    /* No code to point at. */
    if (page->kind != RAC5_ROOM_PAGE_CODE || page->message != RAC5_ROOM_MESSAGE_NONE) {
        return RAC5_MENU_NO_LIST;
    }

    const int at = rac5_room_code_at(x, y);

    /* The button's text can be clicked; a click on a place is no press of Cross. */
    if (at >= 0 && (moved || clicked)) {
        rac5_room_page_point(at);
    }

    return at == RAC5_ROOM_AT_JOIN ? RAC5_MENU_ROW : RAC5_MENU_BESIDE;
}
