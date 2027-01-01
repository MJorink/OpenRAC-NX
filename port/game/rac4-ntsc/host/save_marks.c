/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The save page's "MODS" marks, as Up Your Arsenal's (rac3-pal/host/save_marks.c): a slot whose save
 * has mods in it says so. The mark is the small file beside the save that lib/mc.c writes; the save
 * itself is never changed.
 *
 * What differs: this game's page keeps each slot's four texts as strings of its own (0x0030E5C8, 0x40
 * bytes each, then the picture's handle) and writes them again at each refresh (save_slot_redraw,
 * 0x004CAA50), so the mark goes on the end of the slot's bolts, and the game draws it in its own
 * font, place and order. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"

void func_004CAA50(int slot);
void func_004CAA50__game(int slot);
int func_004CAF30(int slot);

#define SLOTS 4
/* A slot's strings: four of 0x40 bytes, the first the bolts, and a word after them. */
#define SLOT_TEXTS 0x0030E5C8u
#define SLOT_BYTES 0x104u
#define TEXT_BYTES 0x40u

static const char kMark[] = "  MODS";

static int marks_known[SLOTS]; /* 1 for each slot whose save has mods in it */
static int marks_until_look;   /* refreshes left until the next look for marks */
static int drawn_by_mod;       /* a mod draws the marks in this page's place */

/* Writes the slot's texts, then the mark behind the bolts of a save with mods in it. */
void func_004CAA50(int slot) {
    func_004CAA50__game(slot);

    /* The page has four slots, refreshed in order. */
    if (slot < 0 || slot >= SLOTS) {
        return;
    }

    /* One look for all four. */
    if (slot == 0) {
        openrac_game_save_marks_follow(marks_known, SLOTS, &marks_until_look);

        int marks[SLOTS];

        for (int i = 0; i < SLOTS; ++i) {
            marks[i] = marks_known[i] && func_004CAF30(i) != 0;
        }

        /* The places are the page's own: no boxes. */
        drawn_by_mod = openrac_menu_rows_save_marks(marks, SLOTS, NULL);
    }

    /* An empty slot's texts are hidden and not written again. */
    if (drawn_by_mod || !marks_known[slot] || func_004CAF30(slot) == 0) {
        return;
    }

    char* text = (char*)G(OPENRAC_DATA(SLOT_TEXTS) + SLOT_BYTES * (gaddr)slot);
    const size_t length = strnlen(text, TEXT_BYTES);

    /* Only where it fits whole. */
    if (length + sizeof kMark <= TEXT_BYTES) {
        memcpy(text + length, kMark, sizeof kMark);
    }
}
