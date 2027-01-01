/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's two title lists with a made-up card selection and guest memory. The row counts,
 * cursor, button numbers and callbacks follow title_menu_open, title_start_menu_open,
 * ui_list_handle_input and ui_message_box_open. No window, card or connection is opened. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac4-ntsc/host/mp_front_parts.h"
#include "game/rac4-ntsc/host/rac4_game.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The wrappers for the list, title update, Cooperative Play, New Game and Load. */
void func_004A0040(int box, int count, gaddr rows);
void func_004A1E28(void);
void func_004A2020(void);
void func_004A22E8(void);
void func_004A2308(void);

/* Reports the first failed check before following any address it provided. */
static void check(int ok, int line) {
    /* A bad guest address would hide the first failure. */
    if (!ok) {
        fprintf(stderr, "rac4 title check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

/* Move the game's tables so a direct use of an executable address misses them. */
enum {
    kShift = 0x1000,
    kStorage = 0x400000,
    kRoom = 0x1000,
    kCallbacks = 3
};

_Alignas(uint32_t) static uint8_t memory[kStorage + kRoom];
uint8_t* openrac_guest_base = memory;
gaddr openrac_relocate_low = 0;
gaddr openrac_relocate_high = kStorage;
static openrac_fn_entry callbacks[kCallbacks];

/* Returns the test overlay's copy. */
gaddr openrac_relocate_data(gaddr address) {
    return address + kShift;
}

/* Reserves room once across page and language changes. */
gaddr openrac_guest_static(uint32_t size) {
    static int allocated;

    CHECK(!allocated && size <= kRoom);
    allocated = 1;
    return kStorage;
}

/* Keeps the callbacks the lists and question can reach. */
void openrac_guest_register(int overlay, const openrac_fn_entry* entries, size_t count) {
    CHECK(overlay == OPENRAC_OVERLAY_EXE && count == kCallbacks);
    memcpy(callbacks, entries, sizeof callbacks);
}

/* Calls a row or a button through its guest address like the game's list and message box. */
static void choose(gaddr address, int button) {
    /* The test supplies no code at any of the original row addresses. */
    for (int n = 0; n < kCallbacks; ++n) {
        /* Only the registered callback for this row may run. */
        if (callbacks[n].address == address) {
            ((void (*)(int))callbacks[n].fn)(button);
            return;
        }
    }

    CHECK(0);
}

/* Guest fields and choices (seen in game code: title_menu_open, title_start_menu_open,
 * ui_list_open, ui_message_box_open, ui_message_box_handle_input, game_run_title_screen). */
enum {
    kMain = 0x003D90B8 + kShift,
    kMainRows = 5,
    kCampaign = 0x003D90F8 + kShift,
    kCampaignRows = 2,
    kCursor = 0x00307254 + kShift + 0x2C,
    kMessage = OPENRAC_PLAYER_MESSAGE + kShift,
    kAnswer = kMessage + 0x18,
    kIdle = 0x0021E1D8 + kShift,
    kNoYes = 3,
    kCancelSound = 0xC,
    kChooseSound = 0xB
};

/* Three guest words per row (seen in game code: ui_list_set_items, ui_list_handle_input). */
typedef struct {
    uint32_t on;  /* Whether the row is enabled. */
    gaddr text;   /* The displayed label. */
    gaddr chosen; /* The action on Cross. */
} Row;

/* What the host, list, sounds and message box see during the test. */
static int can_quit, requests, slot, count_seen, sound, updates;
static gaddr question;
static Row* shown;

/* Reports the platform chosen by the test. */
int openrac_game_can_quit(void) {
    return can_quit;
}

/* Counts requests in place of pushing a window event. */
void openrac_game_request_quit(void) {
    ++requests;
}

/* Records what the list will use for layout, navigation and dispatch. */
void func_004A0040__game(int box, int count, gaddr rows) {
    slot = box;
    count_seen = count;
    shown = G(rows);
}

/* Records the normal title update, which checks the second controller. */
void func_004A1E28__game(void) {
    ++updates;
}

/* Checks the native No-first button set and remembers its callback until the box closes. */
void func_0049E790(
    int box, gaddr text, gaddr callback, int buttons, int unused, int flag, int force, float height
) {
    CHECK(box == 0 && buttons == kNoYes && !unused && !flag && !force && height < 0);
    CHECK(!GREF(uint8_t, kMessage));
    question = text;
    GREF(uint8_t, kMessage) = 1;
    GREF(gaddr, kAnswer) = callback;
}

/* Records the menu sound played after the choice. */
void func_00497980(int index) {
    sound = index;
}

/* Checks that only the two intended lists gain a row, and only a window offers Quit. */
static void test_other_lists(void) {
    func_004A0040(0, kMainRows, kMain);
    CHECK(shown == G(kMain) && count_seen == kMainRows);
    can_quit = 1;
    func_004A0040(1, kMainRows, kMain);
    CHECK(slot == 1 && shown == G(kMain) && count_seen == kMainRows);
    func_004A0040(0, kMainRows, kCampaign);
    CHECK(shown == G(kCampaign) && count_seen == kMainRows);
    func_004A0040(0, kCampaignRows, kMain);
    CHECK(shown == G(kMain) && count_seen == kCampaignRows);
    func_004A0040(0, kCampaignRows, kCampaign);
    CHECK(shown == G(kCampaign) && count_seen == kCampaignRows);
}

/* Checks that the original five rows survive each visit and the font preserves each translation. */
static void test_title_languages(void) {
    /* The console's five languages in mpui/words.h and enough room to decode the question. */
    enum {
        kLanguages = 5,
        kBytes = 64
    };

    char decoded[kBytes];
    Row* rows = G(kMain);

    can_quit = 1;
    GREF(int32_t, kCursor) = -1;

    /* Give each row a distinct address and leave one disabled. */
    for (int row = 0; row < kMainRows; ++row) {
        rows[row] = (Row){row != 1, (gaddr)row, (gaddr)(row + 1)};
    }

    /* The game's text addresses change when another language loads. */
    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);
        rows[0].text = (gaddr)language;
        func_004A0040(0, kMainRows, kMain);
        CHECK(slot == 0 && count_seen == kMainRows + 1 && shown != rows);
        CHECK(memcmp(shown, rows, kMainRows * sizeof(Row)) == 0);
        CHECK(GREF(int32_t, kCursor) == 0 && shown[kMainRows].on == 1);
        CHECK(strcmp(G(shown[kMainRows].text), openrac_say("QUIT")) == 0);
        GREF(int32_t, kCursor) = kMainRows;
        choose(shown[kMainRows].chosen, 0);
        CHECK(GREF(uint8_t, kMessage) && !requests);
        rac4_front_utf8(decoded, sizeof decoded, G(question));
        CHECK(strcmp(decoded, openrac_say("Quit the game?")) == 0);
        CHECK((strcmp(decoded, "Quit the game?") == 0) == (language == 1));
        CHECK((strcmp(G(shown[kMainRows].text), "QUIT") == 0) == (language == 1));

        /* No and Back both return zero after the box closes (seen in game code:
         * ui_message_box_handle_input, ui_message_box_confirm). */
        GREF(uint8_t, kMessage) = 0;
        choose(GREF(gaddr, kAnswer), 0);
        CHECK(!requests && sound == kCancelSound && GREF(int32_t, kCursor) == kMainRows);
    }

    openrac_say_in(1);
}

/* Checks that the question alone holds off the movie and only Yes requests a quit. */
static void test_quit(void) {
    can_quit = 1;
    func_004A0040(0, kMainRows, kMain);
    GREF(int32_t, kCursor) = kMainRows;

    /* Both a closed box and a different question keep the usual title update. */
    GREF(int32_t, kIdle) = 1;
    func_004A1E28();
    CHECK(GREF(int32_t, kIdle) == 1 && updates == 1);
    updates = 0;
    GREF(uint8_t, kMessage) = 1;
    GREF(gaddr, kAnswer) = 0;
    func_004A1E28();
    CHECK(GREF(int32_t, kIdle) == 1 && updates == 1);
    GREF(uint8_t, kMessage) = 0;

    choose(shown[kMainRows].chosen, 0);
    func_004A1E28();
    CHECK(GREF(int32_t, kIdle) == 0 && updates == 1 && !requests);
    GREF(uint8_t, kMessage) = 0;
    choose(GREF(gaddr, kAnswer), 1);
    CHECK(requests == 1 && sound == kChooseSound);
}

/* The co-op flag and network entry page (seen in game code: title_menu_choose_second,
 * title_menu_choose_patch_check, mp_menu_draw_frame). */
enum {
    kTwo = 0x0021F66C + kShift,
    kBegin = 0x0021DE80 + kShift,
    kNetwork = 2,
    kStartPage = 0x21
};

static int second_pad, warnings, new_games, loads, online, multiplayer;

/* Supplies the second controller after the online choice has been checked. */
int func_004A1DE0(void) {
    return second_pad;
}

/* Checks the sound when entering Cooperative Play without a second controller. */
int func_004E21D8(unsigned index, int a, int b) {
    CHECK(index == kChooseSound && !a && !b);
    return 0;
}

/* Leaves no sound update pending. */
int func_004E0858(void) {
    return 0;
}

/* Ends the sound callback loop. */
int func_00157F98(void) {
    return 0;
}

/* Checks the page opened for two players. */
void func_0049B1A0(int player, int page) {
    CHECK(!player && page == kStartPage && GREF(int32_t, kTwo));
}

/* Counts requests for the game's controller warning. */
void func_004A2020__game(void) {
    ++warnings;
}

/* Records the choice of local New Game. */
void func_004A22E8__game(void) {
    ++new_games;
}

/* Records the choice of local Load. */
void func_004A2308__game(void) {
    ++loads;
}

/* Marks the next multiplayer visit as co-op. */
void rac4_front_want_coop(void) {
    ++online;
}

/* Records entry into multiplayer without opening a connection. */
void func_004A20C8(void) {
    CHECK(online);
    ++multiplayer;
}

/* Checks card selection, local controller checks and ONLINE independently of Quit. */
static void test_campaign(void) {
    Row* rows = G(kCampaign);

    rows[0] = (Row){1, 0, 1};
    rows[1] = (Row){1, 1, 0};
    can_quit = 0;
    requests = 0;
    func_004A2020();
    CHECK(!warnings && GREF(int32_t, kTwo));

    /* Either card result keeps its row when ONLINE is added. */
    for (int row = 0; row < kCampaignRows; ++row) {
        GREF(int32_t, kCursor) = row;
        func_004A0040(0, kCampaignRows, kCampaign);
        CHECK(count_seen == kCampaignRows + 1 && GREF(int32_t, kCursor) == row);
        CHECK(memcmp(shown, rows, kCampaignRows * sizeof(Row)) == 0);
        CHECK(shown[kCampaignRows].on);
        CHECK(strcmp(G(shown[kCampaignRows].text), "ONLINE") == 0);
    }

    func_004A22E8();
    func_004A2308();
    CHECK(warnings == kCampaignRows && !new_games && !loads);
    GREF(int32_t, kCursor) = kCampaignRows;
    choose(shown[kCampaignRows].chosen, 0);
    CHECK(online == 1 && multiplayer == 1 && GREF(int32_t, kBegin) == kNetwork);
    CHECK(!loads && !requests);

    second_pad = 1;
    func_004A22E8();
    func_004A2308();
    CHECK(new_games == 1 && loads == 1 && multiplayer == 1);
}

/* Runs the two pages in the same guest allocation. */
int main(void) {
    test_other_lists();
    test_title_languages();
    test_quit();
    test_campaign();

    return 0;
}
