/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: the Ship Shack's list for the mods (openrac_api vendor_paint_color_set,
 * vendor_row_add).
 *
 * The vendor's list is the vendor state's 54 rows of 28 bytes at +0x140 (the icon, the price, the
 * mask, the value, one more word, the name's address and its text id), the count at +0x740 and the
 * cursor at +0x80, the menu's state at +0 and its mode at +0x50. shop_build_vendor_list_by_flags
 * fills it with the Ship Shack's parts and paints the ship does not have. A mod's rows go after
 * those, as many as it adds. The list holds WINDOW rows around the cursor. UpdateShopMenuInput
 * moves the window as the cursor nears its ends. The slots past it stay free for a mod. The game
 * reads the rows as its own (the preview, the purchase, the names, the icons). rac2-decomp's C asks
 * here (games/rac2/decomp-patches, hostgen.json "host_functions"): openrac_rac2_ship_list_built at
 * the end of the build, openrac_rac2_ship_list_step before the cursor moves, and
 * openrac_rac2_ship_row_color for an icon the game's colour table has none for.
 */
#include "ship_shack.h"

#include <stdint.h>
#include <string.h>

#include "openrac/guest.h"

/* The vendor state's list (shop_build_vendor_list_by_flags, UpdateShopMenuInput). */
#define ROWS_AT 0x140u
#define ROW_BYTES 28u
#define COUNT_AT 0x740u
#define CURSOR_AT 0x80u
#define MODE_AT 0x50u
#define SLOTS 54
/* The vendor mode of the Ship Shack. */
#define MODE_SHIP 2
/* The rows of the window: the slots past it stay a mod's own (Showroom Star Explorer's paint). */
#define WINDOW 48
/* The rows the list draws on each side of the cursor (shop_draw_vendor_item_list: -5 to +6), and one
 * more, so the window moves before a row past it would show. */
#define MARGIN 7

/* A row's words, as the game's. */
enum {
    ICON,
    PRICE,
    MASK,
    VALUE,
    EXTRA,
    NAME,
    TEXT,
    WORDS
};

/* The paint's bits of the ship word (the game's mask, and the port's 8 bits). */
#define PAINT_MASK 0x1F0000u
#define PAINT_WIDE 0xFF0000u
#define PAINT_SHIFT 16
#define PAINTS 256
#define NO_COLOR UINT32_MAX

/* The mods' rows, their names in game memory, and their text ids (the game's text lookup answers
 * them: rac2_ship_shack_text). */
#define MOD_ROWS 256
#define NAME_BYTES 96
#define TEXT_FIRST 0x7D00
/* The guest rows point into this static site ("RAC2SHIP") even across a cold load. */
#define NAME_SITE 0x5241433253484950ull

typedef struct {
    uint32_t mask, value;
    int32_t price, skill_points;
} ModRow;

static ModRow mod_rows[MOD_ROWS];
static int mod_count;
static uint32_t colors[PAINTS];
static int colors_set;

/* The list as a whole (the game's rows, then the mods' the ship can buy), and the window. */
static uint32_t rows[SLOTS + MOD_ROWS][WORDS];
static int row_count, base, shown;
static gaddr list_state;

/* Returns the names at the address kept by the guest's current allocation map. */
static gaddr row_names(void) {
    int fresh;

    return openrac_guest_static_site(MOD_ROWS * NAME_BYTES, NAME_SITE, &fresh);
}

/* The mask the game applies: a paint's is the port's 8 bits (the paint's decomp patch). */
static uint32_t wide(uint32_t mask) {
    return mask == PAINT_MASK ? PAINT_WIDE : mask;
}

int rac2_ship_shack_color_set(int paint, uint32_t color) {
    /* Only the eight paint bits can select a colour. */
    if (paint < 0 || paint >= PAINTS) {
        return 0;
    }

    /* Until a mod sets a colour, every icon uses the game table. */
    if (!colors_set) {
        memset(colors, 0xFF, sizeof colors);
        colors_set = 1;
    }

    colors[paint] = color;

    return 1;
}

int rac2_ship_shack_row_add(
    uint32_t mask, uint32_t value, int price, int skill_points, const char* name
) {
    /* Reject invalid rows before reserving space for their names. */
    if (mod_count >= MOD_ROWS || mask == 0 || (value & ~wide(mask)) != 0 || price < 0
        || name == NULL || strlen(name) >= NAME_BYTES) {
        return 0;
    }

    memcpy(G(row_names() + (gaddr)mod_count * NAME_BYTES), name, strlen(name) + 1);
    mod_rows[mod_count] = (ModRow){mask, value, price, skill_points};
    ++mod_count;

    return 1;
}

uint32_t rac2_ship_shack_text(int id) {
    /* Leave all other text ids to the game. */
    if (id < TEXT_FIRST || id >= TEXT_FIRST + mod_count) {
        return 0;
    }

    return row_names() + (gaddr)(id - TEXT_FIRST) * NAME_BYTES;
}

/* Returns the visible count derived from the whole list on both a build and a restore. */
static int window_size(int count) {
    /* A short list fits in full. */
    return count < WINDOW ? count : WINDOW;
}

/* The save-state keeps this header followed by all the rows, including those off screen.
 * The cursor and the visible slots are already in guest memory. */
typedef struct {
    gaddr state;   /* The vendor whose input moves the window. */
    int32_t count; /* Rows in the whole list. */
    int32_t first; /* Index of the first visible row. */
} ShipWindow;

size_t rac2_ship_shack_snapshot(void* out, const void* in) {
    ShipWindow window = {list_state, row_count, base};

    /* The payload has the same size even before a mod registers a row. */
    if (out != NULL) {
        memcpy(out, &window, sizeof window);
        memcpy((uint8_t*)out + sizeof window, rows, sizeof rows);
    }

    /* Guest memory has already been restored. Only the host's copy needs loading. */
    if (in != NULL) {
        memcpy(&window, in, sizeof window);

        /* A file must describe a word-aligned vendor in RAM and a window wholly inside the list.
         * The saved address is only compared with the one the game passes to the hooks. */
        if (mod_count == 0 || window.state == 0 || window.state % sizeof(uint32_t) != 0
            || window.state > GUEST_RAM_SIZE - COUNT_AT - sizeof(int32_t) || window.count < 0
            || window.count > SLOTS + mod_count || window.first < 0
            || window.first > window.count - window_size(window.count)) {
            list_state = 0;
            row_count = base = shown = 0;
        } else {
            list_state = window.state;
            row_count = window.count;
            base = window.first;
            shown = window_size(row_count);
            memcpy(rows, (const uint8_t*)in + sizeof window, sizeof rows);
        }
    }

    return sizeof window + sizeof rows;
}

static uint32_t* row_at(gaddr state, int slot) {
    return (uint32_t*)G(state + ROWS_AT + (gaddr)slot * ROW_BYTES);
}

/* Puts the window's rows in the slots. */
static void fill(gaddr state) {
    /* Copy only the visible window so the spare slots stay untouched. */
    for (int i = 0; i < shown; ++i) {
        memcpy(row_at(state, i), rows[base + i], sizeof rows[0]);
    }
}

void game_openrac_rac2_ship_list_built(unsigned state, int progress, unsigned bits) {
    const int game = GREF(int32_t, state + COUNT_AT);
    const int cursor = GREF(int32_t, state + CURSOR_AT);

    /* With no mod's rows the list is the game's. */
    if (mod_count == 0 || game < 0 || game > SLOTS) {
        list_state = 0;
        return;
    }

    /* OpenVendorMenu clears the state before building and centres the cursor afterwards.
     * UpdatePurchaseMenuAndPreview handles purchases in state 1. Only shop_close_sub_menu
     * sets 2 on exit (seen in game code). */
    const int opening = GREF(int32_t, state) == 0;
    /* A purchase keeps the absolute row, even at slot zero of a scrolled window. */
    int was = list_state == state && !opening && cursor >= 0 && cursor < SLOTS ? base + cursor : 0;
    const gaddr names = row_names();

    row_count = 0;

    /* Keep the original rows ahead of the custom rows. */
    for (int i = 0; i < game; ++i) {
        memcpy(rows[row_count++], row_at(state, i), sizeof rows[0]);
    }

    /* A mod's row, as the game's: left out while the ship has it or the player lacks its skill
     * points. */
    for (int i = 0; i < mod_count; ++i) {
        const ModRow* m = &mod_rows[i];

        /* Skip equipped parts and locked purchases. */
        if ((bits & wide(m->mask)) == m->value || progress < m->skill_points) {
            continue;
        }

        uint32_t* r = rows[row_count++];

        r[ICON] = 0;
        r[PRICE] = (uint32_t)m->price;
        r[MASK] = m->mask;
        r[VALUE] = m->value;
        r[EXTRA] = 0;
        r[NAME] = names + (gaddr)i * NAME_BYTES;
        r[TEXT] = (uint32_t)(TEXT_FIRST + i);
    }

    /* The row under the cursor was the last one and is gone, as when it was bought. */
    if (was >= row_count) {
        was = row_count > 0 ? row_count - 1 : 0;
    }

    shown = window_size(row_count);
    base = was - shown / 2;

    /* Keep the last window full near the end of the list. */
    if (base > row_count - shown) {
        base = row_count - shown;
    }

    /* The first window starts at the first row. */
    if (base < 0) {
        base = 0;
    }

    fill(state);
    GREF(int32_t, state + COUNT_AT) = shown;
    GREF(int32_t, state + CURSOR_AT) = was - base;
    list_state = state;
}

void game_openrac_rac2_ship_list_step(unsigned state, int direction) {
    /* Other vendors share the input code. */
    if (list_state == 0 || state != list_state || GREF(int32_t, state + MODE_AT) != MODE_SHIP) {
        return;
    }

    int32_t* cursor = &GREF(int32_t, state + CURSOR_AT);

    /* A row a mod wrote past the window: the window stays. */
    if (*cursor < 0 || *cursor >= shown) {
        return;
    }

    /* Slide the window while keeping the selection on the same item. */
    if (direction > 0 && *cursor >= shown - MARGIN && base + shown < row_count) {
        ++base;
        --*cursor;
        fill(state);
    } else if (direction < 0 && *cursor < MARGIN && base > 0) {
        --base;
        ++*cursor;
        fill(state);
    }
}

unsigned game_openrac_rac2_ship_row_color(unsigned row) {
    const uint32_t mask = GREF(uint32_t, row + MASK * 4u);

    /* Parts and unregistered paints use the game colours. */
    if (!colors_set || (mask != PAINT_MASK && mask != PAINT_WIDE)) {
        return NO_COLOR;
    }

    return colors[(GREF(uint32_t, row + VALUE * 4u) >> PAINT_SHIFT) & (PAINTS - 1)];
}
