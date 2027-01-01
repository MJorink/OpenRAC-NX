/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Going Commando's Ship Shack list and its save-state (ship_shack.c, level.c). Synthetic prices
 * and paint numbers identify rows as OpenVendorMenu and UpdateShopMenuInput move the cursor. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/rac2/host/level.c"
#include "../game/rac2/host/ship_shack.c"

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

/* Game memory of the test's own: the vendor state at STATE, the statics after it. */
#define MEMORY 0x10000u
#define STATE 0x1000u
/* OpenVendorMenu clears the whole vendor. UpdatePurchaseConfirmationDialog uses a separate
 * word for its confirmation step (seen in game code). */
#define VENDOR_BYTES 0x760u
#define DIALOG_AT 0x84u
static _Alignas(uint32_t) uint8_t memory[MEMORY];
uint8_t* openrac_guest_base = memory;
static gaddr statics = 0x4000u;
static gaddr name_site;

/* Hands out aligned space after the vendor. */
gaddr openrac_guest_static(uint32_t size) {
    const gaddr at = statics;

    statics += (size + 15u) & ~15u;
    return at;
}

/* Returns the same allocation each time the test's one static site is requested. */
gaddr openrac_guest_static_site(uint32_t size, uint64_t id, int* fresh) {
    CHECK(id != 0 && size == MOD_ROWS * NAME_BYTES);
    *fresh = name_site == 0;

    /* The first registered row reserves the names for the whole session. */
    if (*fresh) {
        name_site = openrac_guest_static(size);
    }

    return name_site;
}

/* One byte stands in for the enemy copies and leaves the following snapshot unaligned. */
static uint8_t copy_record;

/* Saves and restores the first part of level.c's payload. */
size_t rac2_copies_snapshot(void* out, const void* in) {
    /* Taking a save-state. */
    if (out != NULL) {
        memcpy(out, &copy_record, sizeof copy_record);
    }

    /* Loading a save-state. */
    if (in != NULL) {
        memcpy(&copy_record, in, sizeof copy_record);
    }

    return sizeof copy_record;
}

/* The test stays in one level. Any call into the loader is unexpected. */
gaddr func_00131CB8__game(void) {
    abort();
}

/* The loader alone sets up relocation. */
void openrac_guest_set_relocation(
    gaddr low, gaddr high, gaddr gp, const uint8_t* code, gaddr start, uint32_t size
) {
    (void)low;
    (void)high;
    (void)gp;
    (void)code;
    (void)start;
    (void)size;
    abort();
}

/* The loader alone sets the level range. */
void openrac_guest_set_level_range(gaddr low, gaddr high) {
    (void)low;
    (void)high;
    abort();
}

/* The test never returns to the title. */
uint32_t openrac_guest_restore_executable(gaddr low, gaddr high) {
    (void)low;
    (void)high;
    abort();
}

/* The test has no pending card operations. */
int openrac_mc_busy(void) {
    return 0;
}

/* No shots to forget after a restore. */
void rac2_shots_forget(void) {}

/* No camera samples to forget after a restore. */
void rac2_camera_guard_forget(void) {}

/* Returns a word of the synthetic vendor. */
static int32_t* word(gaddr at) {
    return (int32_t*)(memory + at);
}

/* Fills the original rows as shop_build_vendor_list_by_flags does before the host call. */
static void game_build(int count) {
    /* Give each original row a distinct price to track its position. */
    for (int i = 0; i < count; ++i) {
        uint32_t* r = row_at(STATE, i);

        memset(r, 0, ROW_BYTES);
        r[PRICE] = (uint32_t)(1000 + i);
        r[MASK] = 0xCu;
    }

    *word(STATE + COUNT_AT) = count;
}

/* Starts at state 0, selects the middle slot after the build and enters state 1 for input
 * (seen in game code in OpenVendorMenu and UpdatePurchaseMenuAndPreview on all three discs). */
static void open_shop(int count, int progress, unsigned bits) {
    memset(G(STATE), 0, VENDOR_BYTES);
    *word(STATE + MODE_AT) = MODE_SHIP;
    game_build(count);
    game_openrac_rac2_ship_list_built(STATE, progress, bits);
    CHECK(*word(STATE + CURSOR_AT) == 0);
    *word(STATE + CURSOR_AT) = *word(STATE + COUNT_AT) / 2;
    *word(STATE) = 1;
}

/* Moves one slot if possible, after the hook as in UpdateShopMenuInput (seen in game code). */
static void move_cursor(int direction) {
    int32_t* cursor = word(STATE + CURSOR_AT);

    CHECK(*word(STATE) == 1 && *word(STATE + DIALOG_AT) == 0);
    game_openrac_rac2_ship_list_step(STATE, direction);

    /* The game stops at either end of the visible list. */
    if (*cursor + direction >= 0 && *cursor + direction < *word(STATE + COUNT_AT)) {
        *cursor += direction;
    }
}

/* Returns the price the game sees at `slot`. */
static int price_at(int slot) {
    return (int)row_at(STATE, slot)[PRICE];
}

/* Checks both hooks leave the entire vendor untouched without registered rows. */
static void test_disc_list(void) {
    uint8_t before[VENDOR_BYTES];

    /* The middle of the 20 original rows is selected on entry. */
    open_shop(20, 0, 0);
    CHECK(*word(STATE + COUNT_AT) == 20 && *word(STATE + CURSOR_AT) == 10);
    CHECK(price_at(0) == 1000 && price_at(19) == 1019);
    memcpy(before, G(STATE), sizeof before);
    game_openrac_rac2_ship_list_step(STATE, 1);
    CHECK(memcmp(before, G(STATE), sizeof before) == 0);

    /* Leave the last slot to the disc's own cursor handling when its row disappears. */
    *word(STATE + CURSOR_AT) = 19;
    *word(STATE + DIALOG_AT) = 3;
    game_build(19);
    memcpy(before, G(STATE), sizeof before);
    game_openrac_rac2_ship_list_built(STATE, 0, 0);
    CHECK(memcmp(before, G(STATE), sizeof before) == 0);
}

/* Registers the paints used by the list tests and checks their names. */
static void register_paints(void) {
    /* Bad rows are refused. */
    CHECK(!rac2_ship_shack_row_add(0, 0, 5, 0, "None"));
    CHECK(!rac2_ship_shack_row_add(PAINT_MASK, 1u, 5, 0, "Outside the mask"));
    CHECK(!rac2_ship_shack_row_add(PAINT_MASK, 18u << 16, -1, 0, "Below zero"));
    CHECK(!rac2_ship_shack_row_add(PAINT_MASK, 18u << 16, 5, 0, NULL));

    /* Paints 18 to 117 cost five each. Only 117 needs nine skill points. */
    for (int paint = 18; paint < 118; ++paint) {
        char name[32];

        snprintf(name, sizeof name, "Paint %d", paint);
        CHECK(rac2_ship_shack_row_add(
            PAINT_MASK, (uint32_t)paint << 16, 5, paint == 117 ? 9 : 0, name
        ));
    }

    CHECK(rac2_ship_shack_row_add(PAINT_MASK, 200u << 16, 5, 0, "Worn"));
    CHECK(rac2_ship_shack_text(TEXT_FIRST) != 0);
    CHECK(strcmp((const char*)G(rac2_ship_shack_text(TEXT_FIRST + 1)), "Paint 19") == 0);
    CHECK(
        rac2_ship_shack_text(TEXT_FIRST + 100) != 0 && rac2_ship_shack_text(TEXT_FIRST + 101) == 0
    );
    CHECK(rac2_ship_shack_text(0x3000) == 0);
}

/* Checks the list scrolls in both directions without using the spare slots. */
static void test_long_list(void) {
    int32_t* cursor = word(STATE + CURSOR_AT);

    /* Wearing paint 200 with paint 117 locked leaves 20 game rows and 99 paints. */
    open_shop(20, 0, 200u << PAINT_SHIFT);
    CHECK(row_count == 119 && shown == WINDOW && base == 0);
    CHECK(*word(STATE + COUNT_AT) == WINDOW && *cursor == WINDOW / 2);
    CHECK(price_at(0) == 1000 && price_at(20) == 5);
    {
        const uint32_t* r = row_at(STATE, 20);
        CHECK(
            r[MASK] == PAINT_MASK && r[VALUE] == 18u << 16 && r[TEXT] == TEXT_FIRST
            && r[NAME] == rac2_ship_shack_text(TEXT_FIRST)
        );
    }

    /* Mark both ends of the spare slots a mod can write. */
    row_at(STATE, WINDOW)[PRICE] = 1;
    row_at(STATE, SLOTS - 1)[PRICE] = 1;

    /* Follow each paint from the initial selection to the end. Paint 18 starts at row 20. */
    for (int row = WINDOW / 2; row < 119; ++row) {
        CHECK(base + *cursor == row);
        CHECK(row_at(STATE, *cursor)[VALUE] == (uint32_t)(18 + row - 20) << PAINT_SHIFT);
        CHECK(*cursor <= WINDOW - MARGIN || base + shown == row_count);
        move_cursor(1);
    }

    CHECK(base == row_count - WINDOW && *word(STATE + CURSOR_AT) == WINDOW - 1);
    CHECK(price_at(WINDOW - 1) == 5 && row_at(STATE, WINDOW - 1)[VALUE] == 116u << 16);

    /* Walk back through all 119 rows, including a step against the top. */
    for (int row = 118; row >= 0; --row) {
        CHECK(base + *cursor == row);
        CHECK(*cursor >= MARGIN - 1 || base == 0);
        move_cursor(-1);
    }

    CHECK(base == 0 && *cursor == 0 && price_at(0) == 1000);
    CHECK(price_at(WINDOW) == 1 && price_at(SLOTS - 1) == 1);
}

/* Opens with 20 game rows and all 101 paints for sale, then selects absolute row `target`. */
static void select_row(int target) {
    open_shop(20, 9, 0);

    /* The test targets are all past the middle of the first window. */
    for (int row = WINDOW / 2; row < target; ++row) {
        move_cursor(1);
    }

    CHECK(base + *word(STATE + CURSOR_AT) == target);
}

/* Rebuilds with the selected paint equipped. Only the dialog advances to 3 for the purchase
 * (seen in game code in UpdatePurchaseConfirmationDialog). */
static void buy_paint(void) {
    const uint32_t bits = row_at(STATE, *word(STATE + CURSOR_AT))[VALUE];

    CHECK(*word(STATE) == 1);
    *word(STATE + DIALOG_AT) = 3;
    game_build(20);
    game_openrac_rac2_ship_list_built(STATE, 9, bits);
    *word(STATE + DIALOG_AT) = 0;
}

/* Checks the next paint takes the bought one's place, or the preceding one at the end. */
static void test_purchase(void) {
    const int32_t* cursor = word(STATE + CURSOR_AT);

    /* Paint 58 is at row 60, beyond the disc's 54 slots. Its successor is paint 59. */
    select_row(60);
    CHECK(base > 0 && row_at(STATE, *cursor)[VALUE] == 58u << PAINT_SHIFT);
    buy_paint();
    CHECK(row_count == 120 && base + *cursor == 60 && *cursor == WINDOW / 2);
    CHECK(row_at(STATE, *cursor)[VALUE] == 59u << PAINT_SHIFT);

    /* Slot zero of this window is still row 36 while the menu is active. */
    *word(STATE + CURSOR_AT) = 0;
    buy_paint();
    CHECK(base + *cursor == 60 - WINDOW / 2);

    /* The last paint, 200, leaves 117 at the end of a full window. */
    select_row(120);
    CHECK(row_at(STATE, *cursor)[VALUE] == 200u << PAINT_SHIFT);
    buy_paint();
    CHECK(row_count == 120 && base == row_count - WINDOW && *cursor == WINDOW - 1);
    CHECK(row_at(STATE, *cursor)[VALUE] == 117u << PAINT_SHIFT);

    /* Closing sets 2. A fresh open at the same address must discard the old base. */
    *word(STATE) = 2;
    open_shop(20, 9, 200u << PAINT_SHIFT);
    CHECK(base == 0 && *cursor == WINDOW / 2 && price_at(0) == 1000);
}

/* The copies, then three words for the vendor, list count and first row, then every backing row.
 * A size change also changes the format number in mods.cpp. */
static uint8_t saved[sizeof copy_record + 3 * sizeof(uint32_t) + sizeof rows];

/* Checks that only this vendor's Ship Shack can scroll a restored window. */
static void test_snapshot(size_t empty_size) {
    uint8_t guest[VENDOR_BYTES];
    const int32_t* cursor = word(STATE + CURSOR_AT);

    /* Save on paint 58 at row 60, just before the next input slides the window. */
    select_row(60);
    const int first = base;
    const size_t size = openrac_game_snapshot_state(NULL, NULL);

    CHECK(size == empty_size && size <= sizeof saved);
    CHECK(*cursor == WINDOW - MARGIN);
    copy_record = 1;
    memcpy(guest, G(STATE), sizeof guest);
    CHECK(openrac_game_snapshot_state(saved, NULL) == size);

    /* Another list overwrites the backing rows as well as the window and its owner. */
    const gaddr other = STATE + VENDOR_BYTES;

    memset(G(STATE), 0, VENDOR_BYTES);
    *word(other + MODE_AT) = MODE_SHIP;
    game_openrac_rac2_ship_list_built(other, 0, 200u << PAINT_SHIFT);
    CHECK(base == 0 && row_count == 99);
    copy_record = 0;

    /* The runtime loads guest memory first, then the host state, then resets tracking. */
    memcpy(G(STATE), guest, sizeof guest);
    CHECK(openrac_game_snapshot_state(NULL, saved) == size);
    openrac_game_snapshot_restored();
    CHECK(copy_record == 1 && base == first && shown == WINDOW && row_count == 121);
    CHECK(size == sizeof saved && name_site == rac2_ship_shack_text(TEXT_FIRST));
    CHECK(memcmp(guest, G(STATE), sizeof guest) == 0);

    /* Neither another vendor nor another mode at the same address may take this step. */
    *word(other + CURSOR_AT) = *cursor;
    game_openrac_rac2_ship_list_step(other, 1);
    *word(STATE + MODE_AT) = 0;
    game_openrac_rac2_ship_list_step(STATE, 1);
    CHECK(base == first);
    *word(STATE + MODE_AT) = MODE_SHIP;

    /* Paint 59 is next. The last slot now shows a row that was outside the saved window. */
    move_cursor(1);
    CHECK(base == first + 1 && base + *cursor == 61);
    CHECK(row_at(STATE, *cursor)[VALUE] == 59u << PAINT_SHIFT);
    CHECK(row_at(STATE, *cursor)[NAME] == rac2_ship_shack_text(TEXT_FIRST + 59 - 18));
    CHECK(row_at(STATE, WINDOW - 1)[VALUE] == (59u + MARGIN - 1) << PAINT_SHIFT);
}

/* Checks malformed host data disables scrolling and leaves guest memory alone. */
static void test_invalid_snapshot(void) {
    uint8_t guest[VENDOR_BYTES];
    const int32_t* cursor = word(STATE + CURSOR_AT);

    /* Corrupt the three header words with an impossible count, window or owner. */
    const int32_t bad[][3] = {
        {STATE, -1, 0},
        {STATE, SLOTS + MOD_ROWS + 1, 0},
        {STATE, WINDOW, -1},
        {STATE, WINDOW, INT32_MAX},
        {STATE, WINDOW - 1, 1},
        {STATE + 1, WINDOW, 0},
        {GUEST_RAM_SIZE - sizeof(uint32_t), WINDOW, 0},
    };

    /* Start each load with a scrollable list to catch an old window left active. */
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        select_row(60);
        memcpy(guest, G(STATE), sizeof guest);
        CHECK(openrac_game_snapshot_state(saved, NULL) == sizeof saved);
        memcpy(saved + sizeof copy_record, bad[i], sizeof bad[i]);
        CHECK(openrac_game_snapshot_state(NULL, saved) == sizeof saved);
        CHECK(list_state == 0);
        game_openrac_rac2_ship_list_step(STATE, 1);
        CHECK(*cursor == WINDOW - MARGIN && memcmp(guest, G(STATE), sizeof guest) == 0);
    }
}

/* Checks the icon colour overrides only apply to registered paints. */
static void test_colors(void) {
    /* Icon colours: none set but for a paint a mod set; a part's row never has one. */
    CHECK(game_openrac_rac2_ship_row_color(STATE + ROWS_AT) == NO_COLOR);
    CHECK(!rac2_ship_shack_color_set(256, 0x00FF00u) && !rac2_ship_shack_color_set(-1, 0));
    CHECK(rac2_ship_shack_color_set(18, 0x0000FFu));
    game_build(1);
    *word(STATE + ROWS_AT + MASK * 4) = (int32_t)PAINT_MASK;
    *word(STATE + ROWS_AT + VALUE * 4) = 18 << 16;
    CHECK(game_openrac_rac2_ship_row_color(STATE + ROWS_AT) == 0x0000FFu);
    *word(STATE + ROWS_AT + VALUE * 4) = 19 << 16;
    CHECK(game_openrac_rac2_ship_row_color(STATE + ROWS_AT) == NO_COLOR);
    *word(STATE + ROWS_AT + MASK * 4) = 0xC;
    *word(STATE + ROWS_AT + VALUE * 4) = 18 << 16;
    CHECK(game_openrac_rac2_ship_row_color(STATE + ROWS_AT) == NO_COLOR);
    CHECK(rac2_ship_shack_color_set(18, NO_COLOR));
    *word(STATE + ROWS_AT + MASK * 4) = (int32_t)PAINT_MASK;
    CHECK(game_openrac_rac2_ship_row_color(STATE + ROWS_AT) == NO_COLOR);
}

/* Runs the disc-only checks before installing any mod rows. */
int main(void) {
    const size_t empty_size = openrac_game_snapshot_state(NULL, NULL);

    test_disc_list();
    register_paints();
    test_long_list();
    test_purchase();
    test_snapshot(empty_size);
    test_invalid_snapshot();
    test_colors();

    puts("rac2_ship_shack: ok");

    return 0;
}
