/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' pages for a match with another computer, over the title menu
 * (game/rac5-ntsc/host/room_page.c), the code that is entered there (room_code.c) and their texts
 * (room_texts.c). The room, the list, the message box and the sounds are stand-ins here. */
#include <stdio.h>
#include <string.h>

#include "game/rac5-ntsc/host/room_page.h"
#include "game/rac5-ntsc/host/room_texts.h"

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                        \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* What the stand-ins answer, and what they were asked. */
static struct {
    const char* server;
    struct openrac_match_room_view room;
    int opened, left, copied;
    char asked[64]; /* the server and the code of the last room */
    int answer;     /* the message box's */
    int asks;       /* its steps */
} world;

static void look(struct openrac_match_room_view* out) {
    *out = world.room;
}

static void open_room(const char* server, const char* code) {
    world.opened++;
    world.room.state = OPENRAC_MATCH_ROOM_OPENING;
    world.room.first = code == NULL;
    world.room.reason = OPENRAC_MATCH_ROOM_NO_REASON;
    snprintf(world.asked, sizeof world.asked, "%s %s", server, code != NULL ? code : "new");
}

static void leave(void) {
    world.left++;
    world.room.state = OPENRAC_MATCH_ROOM_NONE;
}

static const struct openrac_match_room ROOM = {look, open_room, leave};
const struct openrac_match_room* openrac_game_match_room;

const char* openrac_match_room_server(void) {
    return world.server;
}

void openrac_match_room_copy(const char* code) {
    CHECK(strcmp(code, "ABC234") == 0);
    world.copied++;
}

void rac5_room_sound(int sound) {
    (void)sound;
}

int rac5_room_rows(int row, uint32_t pressed) {
    const int to = row + (pressed & RAC5_ROOM_DOWN ? 1 : 0) - (pressed & RAC5_ROOM_UP ? 1 : 0);

    return (to + RAC5_ROOM_ROWS) % RAC5_ROOM_ROWS;
}

int rac5_room_ask(const struct rac5_room_page* page) {
    CHECK(page->message != RAC5_ROOM_MESSAGE_NONE);
    world.asks++;

    return world.answer;
}

void rac5_room_ask_no_more(void) {}

/* A step with these buttons and keys, on the title menu's row for two players. */
static int step_with(uint32_t pressed, const char* typed, const char* pasted) {
    uint32_t keys[16];
    int count = 0;

    /* Each key. */
    for (const char* p = typed; *p != 0; ++p) {
        keys[count++] = (uint8_t)*p;
    }

    const struct rac5_room_input input =
        {.multiplayer = 1,
         .pressed = pressed,
         .held = pressed,
         .typed = keys,
         .typed_count = count,
         .pasted = pasted};

    return rac5_room_page_step(&input);
}

static int press(uint32_t button) {
    return step_with(button, "", "");
}

static enum rac5_room_page_kind kind(void) {
    return rac5_room_page()->kind;
}

/* The title menu as it is after a start, with a server to go to. */
static void at_the_title(void) {
    memset(&world, 0, sizeof world);
    world.server = "here";
    openrac_game_match_room = &ROOM;
    rac5_room_page_close();
    CHECK(!press(0) && kind() == RAC5_ROOM_PAGE_NONE);
}

/* The title menu is the game's own but for one row, and that too without a way to a server or
 * while the port goes to a match. */
static void test_title_menu(void) {
    const struct rac5_room_input other_row = {.pressed = RAC5_ROOM_CROSS, .pasted = ""};
    const struct rac5_room_input two =
        {.multiplayer = 1, .two = 1, .pressed = RAC5_ROOM_CROSS, .pasted = ""};

    at_the_title();
    CHECK(!rac5_room_page_step(&other_row) && !rac5_room_page_step(&two));
    world.server = NULL;
    CHECK(!press(RAC5_ROOM_CROSS));
    world.server = "here";
    openrac_game_match_room = NULL;
    CHECK(!press(RAC5_ROOM_CROSS) && kind() == RAC5_ROOM_PAGE_NONE);
    openrac_game_match_room = &ROOM;

    /* And back. */
    CHECK(press(RAC5_ROOM_CROSS) && kind() == RAC5_ROOM_PAGE_CHOICE);
    CHECK(press(RAC5_ROOM_TRIANGLE) && kind() == RAC5_ROOM_PAGE_NONE);
    CHECK(!press(0));
}

/* The match at this console: the title menu gets the same press, and nothing more is asked for. */
static void test_offline(void) {
    at_the_title();
    (void)press(RAC5_ROOM_CROSS);
    CHECK(!press(RAC5_ROOM_CROSS) && kind() == RAC5_ROOM_PAGE_NONE);
    CHECK(!press(RAC5_ROOM_CROSS) && kind() == RAC5_ROOM_PAGE_NONE);
    CHECK(world.opened == 0);

    /* The next front end begins with its own menu. */
    rac5_room_page_close();
    CHECK(press(RAC5_ROOM_CROSS) && kind() == RAC5_ROOM_PAGE_CHOICE);
}

/* Goes from the title to the page of row `row`. */
static void choose(enum rac5_room_row row) {
    at_the_title();
    (void)press(RAC5_ROOM_CROSS);

    /* Down to it. */
    for (int i = 0; i < (int)row; ++i) {
        CHECK(press(RAC5_ROOM_DOWN));
    }

    CHECK(world.opened == 0);
    CHECK(press(RAC5_ROOM_CROSS));
}

/* A room of one's own, up to the match and to the title after it. */
static void test_create(void) {
    choose(RAC5_ROOM_ROW_CREATE);
    CHECK(kind() == RAC5_ROOM_PAGE_OPENING && press(0));
    CHECK(world.opened == 1 && strcmp(world.asked, "here new") == 0);
    CHECK(rac5_room_page()->message == RAC5_ROOM_MESSAGE_CREATING);

    /* Its code is copied once. */
    world.room.state = OPENRAC_MATCH_ROOM_WAITING;
    strcpy(world.room.code, "ABC234");
    CHECK(press(0) && press(0) && kind() == RAC5_ROOM_PAGE_STAGING && world.copied == 1);
    CHECK(rac5_room_page()->message == RAC5_ROOM_MESSAGE_NONE);

    /* The other is there, which is shown for a while; then the port presses the title menu's
     * buttons. */
    world.room.state = OPENRAC_MATCH_ROOM_STARTING;

    for (int i = 0; i < RAC5_ROOM_BOTH_STEPS; ++i) {
        CHECK(press(RAC5_ROOM_CROSS) && kind() == RAC5_ROOM_PAGE_STARTING);
    }

    CHECK(!press(RAC5_ROOM_CROSS) && kind() == RAC5_ROOM_PAGE_STARTING);
    rac5_room_page_close();
    world.room.state = OPENRAC_MATCH_ROOM_NONE;
    CHECK(!press(0) && kind() == RAC5_ROOM_PAGE_NONE);
}

/* Leaving a room, and giving up the way to one. */
static void test_leave(void) {
    choose(RAC5_ROOM_ROW_CREATE);
    (void)press(0);
    world.room.state = OPENRAC_MATCH_ROOM_WAITING;
    strcpy(world.room.code, "ABC234");
    (void)press(0);
    CHECK(press(RAC5_ROOM_TRIANGLE) && world.left == 1 && kind() == RAC5_ROOM_PAGE_CHOICE);
    CHECK(press(0) && kind() == RAC5_ROOM_PAGE_CHOICE);

    /* The last one is still being closed: the next waits for that. */
    world.room.cannot = "closing";
    world.room.obstacle = OPENRAC_MATCH_ROOM_CLOSING;
    (void)press(RAC5_ROOM_CROSS);
    CHECK(press(0) && world.opened == 1);
    CHECK(rac5_room_page()->message == RAC5_ROOM_MESSAGE_CLOSING);
    world.room.cannot = NULL;
    CHECK(press(0) && world.opened == 2);
    world.answer = 1;
    CHECK(press(RAC5_ROOM_TRIANGLE) && world.left == 2 && kind() == RAC5_ROOM_PAGE_CHOICE);
    CHECK(press(0) && rac5_room_page()->message == RAC5_ROOM_MESSAGE_NONE);
}

/* Why there is no room is said over the page that it was asked for from. */
static void test_trouble(void) {
    choose(RAC5_ROOM_ROW_JOIN);
    CHECK(kind() == RAC5_ROOM_PAGE_CODE);
    (void)step_with(0, "zzzzzz\n", "");
    CHECK(kind() == RAC5_ROOM_PAGE_OPENING && press(0));
    CHECK(strcmp(world.asked, "here ZZZZZZ") == 0);
    world.room.state = OPENRAC_MATCH_ROOM_NONE;
    world.room.reason = OPENRAC_MATCH_ROOM_NOT_FOUND;
    CHECK(press(0) && kind() == RAC5_ROOM_PAGE_CODE);
    CHECK(rac5_room_page()->message == RAC5_ROOM_MESSAGE_TROUBLE);
    CHECK(rac5_room_page()->reason == OPENRAC_MATCH_ROOM_NOT_FOUND && !rac5_room_page()->creating);

    /* Told once, and the code can be put right. */
    world.answer = 1;
    CHECK(press(RAC5_ROOM_CROSS) && world.left == 0);
    CHECK(press(0) && rac5_room_page()->message == RAC5_ROOM_MESSAGE_NONE);
    CHECK(rac5_room_code_whole(&rac5_room_page()->code));

    /* What keeps a room from being opened at all. */
    choose(RAC5_ROOM_ROW_CREATE);
    world.room.cannot = "mods";
    world.room.obstacle = OPENRAC_MATCH_ROOM_MODS;
    CHECK(press(0) && world.opened == 0 && kind() == RAC5_ROOM_PAGE_CHOICE);
    CHECK(rac5_room_page()->reason == OPENRAC_MATCH_ROOM_MODS);
}

/* The code by the pad: the letters go round, and a code that is not whole joins nothing. */
static void test_code_by_pad(void) {
    const struct rac5_room_code* code = &rac5_room_page()->code;

    choose(RAC5_ROOM_ROW_JOIN);

    /* What an earlier test entered is still there. */
    while (code->letters[0] != 0) {
        (void)press(RAC5_ROOM_SQUARE);
    }

    (void)press(RAC5_ROOM_UP);
    CHECK(strcmp(code->letters, "A") == 0);
    (void)press(RAC5_ROOM_DOWN);
    CHECK(strcmp(code->letters, "9") == 0);
    (void)press(RAC5_ROOM_UP);
    (void)press(RAC5_ROOM_LEFT);
    CHECK(code->at == 0);

    /* The next places. */
    for (int i = 1; i < RAC5_ROOM_PLACES; ++i) {
        CHECK(press(RAC5_ROOM_CROSS) && code->at == i && world.opened == 0);
        (void)press(RAC5_ROOM_UP);
    }

    (void)press(RAC5_ROOM_RIGHT);
    CHECK(code->at == RAC5_ROOM_PLACES - 1 && strcmp(code->letters, "AAAAAA") == 0);
    (void)press(RAC5_ROOM_CROSS);
    CHECK(kind() == RAC5_ROOM_PAGE_OPENING && press(0) && strcmp(world.asked, "here AAAAAA") == 0);
}

/* A direction that is held turns the letters by itself. */
static void test_held(void) {
    const uint32_t none = 0;
    const struct rac5_room_input held = {.held = RAC5_ROOM_UP, .typed = &none, .pasted = ""};

    choose(RAC5_ROOM_ROW_JOIN);
    (void)step_with(0, "", "ABC234");
    rac5_room_page_point(0);

    /* A second and a half at 30 steps a second. */
    for (int i = 0; i < 45; ++i) {
        CHECK(rac5_room_page_step(&held));
    }

    CHECK(rac5_room_page()->code.letters[0] == 'G');
}

/* The code by the keyboard: small letters, a wrong one, Backspace, Return and Escape. */
static void test_code_by_keyboard(void) {
    const struct rac5_room_code* code = &rac5_room_page()->code;

    choose(RAC5_ROOM_ROW_JOIN);
    (void)step_with(0, "", "XYZ");
    CHECK(strcmp(code->letters, "XYZ") == 0 && code->at == 3);
    (void)step_with(0, "0oi1!2", "");
    CHECK(strcmp(code->letters, "XYZ2") == 0);
    (void)step_with(0, "\n", "");
    CHECK(kind() == RAC5_ROOM_PAGE_CODE && world.opened == 0);
    (void)step_with(0, "\bqrs", "");
    CHECK(strcmp(code->letters, "XYZQRS") == 0);
    (void)step_with(0, "\x1b", "");
    CHECK(kind() == RAC5_ROOM_PAGE_CHOICE);

    /* It is still there. */
    (void)press(RAC5_ROOM_CROSS);
    (void)step_with(0, "\n", "");
    CHECK(kind() == RAC5_ROOM_PAGE_OPENING && press(0) && strcmp(world.asked, "here XYZQRS") == 0);
}

/* The other player leaves while both are shown. */
static void test_left(void) {
    choose(RAC5_ROOM_ROW_CREATE);
    (void)press(0);
    world.room.state = OPENRAC_MATCH_ROOM_STARTING;
    CHECK(press(0) && kind() == RAC5_ROOM_PAGE_STARTING);
    world.room.state = OPENRAC_MATCH_ROOM_NONE;
    world.room.reason = OPENRAC_MATCH_ROOM_LEFT;
    CHECK(press(0) && kind() == RAC5_ROOM_PAGE_CHOICE);
    CHECK(rac5_room_page()->message == RAC5_ROOM_MESSAGE_TROUBLE);
}

/* The port's menu opens a room, and closes it again: the page follows. */
static void test_other_menu(void) {
    at_the_title();
    (void)press(RAC5_ROOM_CROSS);
    world.room.state = OPENRAC_MATCH_ROOM_OPENING;
    CHECK(press(0) && kind() == RAC5_ROOM_PAGE_OPENING);
    world.room.state = OPENRAC_MATCH_ROOM_WAITING;
    CHECK(press(0) && kind() == RAC5_ROOM_PAGE_STAGING);
    world.room.state = OPENRAC_MATCH_ROOM_NONE;
    CHECK(press(0) && kind() == RAC5_ROOM_PAGE_CHOICE);
    CHECK(rac5_room_page()->message == RAC5_ROOM_MESSAGE_NONE);
}

/* Every text of the port's is there in each language, in the disc's letters. */
static void test_texts(void) {
    char text[256];

    /* Text after text. */
    for (int t = 1; t < RAC5_ROOM_OWN_TEXTS; ++t) {
        /* The disc's languages. */
        for (int l = 0; l < RAC5_ROOM_LANGUAGES; ++l) {
            rac5_room_own_text((enum rac5_room_own_text)t, l, text, sizeof text);
            CHECK(strlen(text) > 0 && strlen(text) < sizeof text - 1);
            /* No letter of two bytes is left. */
            CHECK(strchr(text, '\xC3') == NULL && strchr(text, '\xC2') == NULL);
        }
    }

    rac5_room_own_text(RAC5_ROOM_OWN_GIVE_CODE, 2, text, sizeof text);
    CHECK(strcmp(text, "Donne-le \xE0 l'autre joueur.") == 0);
    rac5_room_own_text(RAC5_ROOM_OWN_GIVE_CODE, 99, text, 5);
    CHECK(strcmp(text, "Give") == 0);
    /* Two bytes for a letter of the second alphabet, or none of them. */
    rac5_room_letters(
        "\xC5\x81"
        "a\xC4\x8D",
        text,
        sizeof text
    );
    CHECK(
        strcmp(
            text,
            "\x93\xC3"
            "a\x93\xF3"
        )
        == 0
    );
    rac5_room_letters(
        "\xC5\x81"
        "a\xC4\x8D",
        text,
        5
    );
    CHECK(
        strcmp(
            text,
            "\x93\xC3"
            "a"
        )
        == 0
    );
}

/* Each reason has one text, the disc's or the port's. */
static void test_reasons(void) {
    enum rac5_room_own_text own;

    /* Those before NO_REASON's end. */
    for (int r = OPENRAC_MATCH_ROOM_NO_SERVER; r <= OPENRAC_MATCH_ROOM_CLOSING; ++r) {
        const int number = rac5_room_reason_text((enum openrac_match_room_reason)r, 1, &own);

        CHECK((number != 0) == (own == RAC5_ROOM_OWN_NONE));
    }

    CHECK(rac5_room_reason_text(OPENRAC_MATCH_ROOM_REFUSED, 1, &own) == RAC5_TEXT_NOT_CREATED);
    CHECK(rac5_room_reason_text(OPENRAC_MATCH_ROOM_REFUSED, 0, &own) == RAC5_TEXT_NOT_JOINED);
}

int main(void) {
    test_title_menu();
    test_offline();
    test_create();
    test_leave();
    test_trouble();
    test_code_by_pad();
    test_held();
    test_code_by_keyboard();
    test_left();
    test_other_menu();
    test_texts();
    test_reasons();

    return failures != 0;
}
