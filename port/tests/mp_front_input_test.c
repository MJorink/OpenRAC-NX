/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Checks the online editor with the Unicode scalar values the platform supplies. The equivalent
 * UTF-8 string comes from the source literal, independently of the game's encoder. */
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/mp_front_input.h"
#include "openrac/mp_ui.h"
#include "openrac/openrac_mod.h"

/* Only the test thread reads the keyboard. */
struct openrac_online_session openrac_online;

/* Supplies a focused window with no button events. */
const openrac_input* openrac_mp_ui_input(void) {
    static const openrac_input input = {.focused = 1};

    return &input;
}

/* Keeps the field open for the frame. */
int openrac_front_editing(void) {
    return 1;
}

/* Ignores window commands. */
void openrac_game_text_input(int on) {
    (void)on;
}

/* Feeds letters and a supplementary character, followed by invalid scalar values. */
int openrac_game_text_take(uint32_t* codes, int max) {
    static const uint32_t text[] = {0x105, ' ', 0xFC, 0x1F642, 0xD800, 0x110000};
    static size_t next;

    /* One character at a time, as requested by the editor. */
    if (max < 1 || next == sizeof text / sizeof *text) {
        return 0;
    }

    *codes = text[next++];

    return 1;
}

/* Supplies no touch device. */
openrac_mp_ui* openrac_mp_ui_create(void) {
    return NULL;
}

/* Keeps the fake input focused. */
void openrac_mp_ui_blur(void) {}

/* Ignores touch ownership. */
void openrac_mp_ui_bind(openrac_mp_ui* ui, int overlay, uint32_t owner, int editing) {
    (void)ui, (void)overlay, (void)owner, (void)editing;
}

/* Reports no finger presses. */
int openrac_mp_ui_contact_read(openrac_mp_ui* ui, uint32_t owner, openrac_mp_ui_contact* out) {
    (void)ui, (void)owner, (void)out;
    return 0;
}

/* Keeps the clipboard empty. */
int openrac_mp_ui_take_paste(openrac_mp_ui* ui, uint32_t owner, char* text, int size) {
    (void)ui, (void)owner, (void)text, (void)size;
    return 0;
}

/* Treats typing as text only. */
uint32_t openrac_front_key_press(int usage) {
    (void)usage;
    return 0;
}

/* Checks that the field receives every letter once and the next frame forgets every byte. */
static int test_password_input(void) {
    const openrac_front_input input = openrac_front_read_input(0, NULL, 0);
    const char blank[sizeof "ą ü🙂"] = {0};

    /* Compare before the second read reuses the frame buffer. */
    if (strcmp(input.typed, "ą ü🙂") != 0) {
        return 0;
    }

    const openrac_front_input next = openrac_front_read_input(0, NULL, 0);

    return memcmp(next.typed, blank, sizeof blank) == 0;
}

/* Runs the keyboard test without a window. */
int main(void) {
    return !test_password_input();
}
