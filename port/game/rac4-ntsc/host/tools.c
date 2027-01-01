/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: what the window's tools read and change (game_host.h), as Up Your Arsenal's
 * (rac3-pal/host/tools.c): the game's mode, the hero and his place, OPENRAC_GIVE, OPENRAC_TELEPORT,
 * OPENRAC_INVINCIBLE, the state dump and the developer menu's levels.
 *
 * What differs: the hero is moved by the game's own hero_teleport (0x0051FDC0), which starts his
 * camera again too; his weapons are in an inventory record (hero +0x26E4): 32 entries of 0x44 bytes
 * at +0xA30, each a level (-1 not owned) and a load of ammunition; his health is a float. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "loading_scene.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/hero_mobys.h"
#include "rac4_game.h"

void func_00548DF8(int inventory, int item, int level, int keep_ammo, int unslotted);
void func_00547DC8(gaddr inventory, int item, int ammo);
short func_00547E30(int inventory, int item);
void func_0051FDC0(
    gaddr hero,
    gaddr position,
    gaddr rotation,
    int state,
    int reset_camera,
    int clear_pad,
    int extra,
    int drop
);

extern const char* const rac4_level_names[]; /* play.c */
#define LEVELS 75

/* The first of the pads' records: +0x1A0 the buttons held. */
#define PADS 0x001EE600u
/* What the camera cannot see this frame, a bit a cell (MobyProc's, profile.cpp). */
#define OCCLUSION 0x0023A880u

/* An inventory's items. */
#define INVENTORY_ITEMS 0xA30u
#define ITEM_BYTES 0x44u
#define ITEM_AMMO 0x02u
#define ITEMS 32

/* The ten guns, by their numbers: the records at 0x003DF150 (0xB0 bytes) with the byte at +0x28
 * set, which is what the game asks before it gives one ammunition. */
static const int guns[] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 15};

/* Returns whether `item` is one of the guns. */
static int is_gun(long item) {
    /* Each of the guns in turn. */
    for (unsigned i = 0; i < sizeof guns / sizeof guns[0]; ++i) {
        /* This one. */
        if (guns[i] == item) {
            return 1;
        }
    }

    return 0;
}

/* openrac_game_mode: the mode the loaded program's loop runs. */
static int game_mode(uint32_t* mode) {
    /* The front end's modes are its own (its state is in the dump). */
    if (!rac4_in_level()) {
        return 0;
    }

    *mode = GREF(uint32_t, GAME_MODE);

    return 1;
}

/* What Start presses while skip_cutscenes is on, and what OPENRAC_SKIP_SCENES presses: a level's
 * scene ends on a press of Start alone, as on the console (func_L00_006772A0, which takes none in
 * its first 18 frames or where the game lets it not be left). Movies end on Start in the port's
 * player (movie.c). */
#define BUTTON_START 0x0008

/* Returns the buttons a skip presses: Start in a scene, none otherwise. */
static int skip_buttons(void) {
    uint32_t mode = 0;

    return game_mode(&mode) && mode == (uint32_t)MODE_SCENE ? BUTTON_START : 0;
}

/* Writes the hero's position to `xyz`. 0 outside a level. */
static int hero_position(float xyz[3]) {
    const gaddr hero = rac4_hero();

    /* The hero is in memory only while a level is loaded. */
    if (hero == 0) {
        return 0;
    }

    memcpy(xyz, G(hero + HERO_POSITION), 12);

    return 1;
}

/* Where the hero is, which way he faces and his state. */
static int hero_place(float position[3], float rotation[3], int32_t* state) {
    const gaddr hero = rac4_hero();

    /* The hero is in memory only while a level is loaded. */
    if (hero == 0) {
        return 0;
    }

    memcpy(position, G(hero + HERO_POSITION), 12);
    memcpy(rotation, G(hero + HERO_ROTATION), 12);
    *state = GREF(int32_t, hero + HERO_STATE);

    return 1;
}

/* OPENRAC_TELEPORT: the hero to xyz, as the game's own moves do it (func_004E5C10's call): his
 * place, his camera and his movement start again there. */
static int teleport(const float xyz[3]) {
    static gaddr place;
    const gaddr hero = rac4_hero();

    /* The hero is in memory only while a level is loaded. */
    if (hero == 0) {
        return 0;
    }

    /* Two quadwords of the game's memory, taken once: the place and the rotation. */
    if (place == 0) {
        place = openrac_guest_static(32);
    }

    const float w = 1.0f;

    memcpy(G(place), xyz, 12);
    memcpy(G(place + 12), &w, 4);
    memcpy(G(place + 16), G(hero + HERO_ROTATION), 16);
    func_0051FDC0(hero, place, place + 16, 0, 1, 1, 0, 1);

    return 1;
}

/* OPENRAC_INVINCIBLE: health back to the most he has. A hero with none left is dying already. */
static void heal(void) {
    const gaddr hero = rac4_hero();

    /* Only a living hero in a level. */
    if (hero != 0 && GREF(float, hero + HERO_HEALTH) > 0.0f) {
        GREF(float, hero + HERO_HEALTH) = GREF(float, hero + HERO_MAX_HEALTH);
    }
}

/* An item's entry in the inventory. */
static gaddr item_entry(gaddr inventory, int item) {
    return inventory + INVENTORY_ITEMS + ITEM_BYTES * (gaddr)item;
}

/* Gives `item` as the game does at the start (hero_init_inventory), and a gun its full load.
 * Returns whether it is new. */
static int give_item(gaddr inventory, int item) {
    int changed = 0;

    /* Only an item not owned yet: giving one again would take its level back to the first. */
    if (GREF(int16_t, item_entry(inventory, item)) < 0) {
        func_00548DF8((int)inventory, item, 0, 0, 0);
        changed = GREF(int16_t, item_entry(inventory, item)) >= 0;
    }

    /* A gun gets all it can hold. */
    if (is_gun(item)) {
        func_00547DC8(inventory, item, func_00547E30((int)inventory, item));
    }

    return changed;
}

/* Gives what OPENRAC_GIVE names: `bolts:<n>`, `all`, `weapons` or an item's number. Returns the
 * count of changes, 0 outside a level, -1 for a name it does not know. */
static int give(const char* what) {
    /* Bolts are a word of the resident program, so they can be set anywhere. */
    if (strncmp(what, "bolts:", 6) == 0) {
        GREF(int32_t, PROGRESS) = atoi(what + 6);
        return 1;
    }

    const gaddr hero = rac4_hero();
    const gaddr inventory = hero != 0 ? GREF(gaddr, hero + HERO_INVENTORY) : 0;

    /* The inventory is the hero's, in a level. */
    if (inventory == 0) {
        return 0;
    }

    /* `all` and `weapons` both give the guns. */
    if (strcmp(what, "all") == 0 || strcmp(what, "weapons") == 0) {
        int changed = 0;

        /* Each of the guns in turn. */
        for (unsigned i = 0; i < sizeof guns / sizeof guns[0]; ++i) {
            changed += give_item(inventory, guns[i]);
        }

        return changed;
    }

    char* end = NULL;
    const long item = strtol(what, &end, 0);

    /* Anything else must be a whole item number. */
    if (end == what || *end != '\0' || item <= 0 || item >= ITEMS) {
        return -1;
    }

    return give_item(inventory, (int)item);
}

/* Returns the hero's bolts. */
static int bolts(void) {
    return GREF(int32_t, PROGRESS);
}

/* For OPENRAC_STATE_DUMP and the debug overlay: the mode, the level, and while a level runs the
 * hero's place, his health and what he holds. */
static int state_json(char* out, int size) {
    int at = snprintf(
        out,
        (size_t)size,
        "\"mode\":%d,\"level_current\":%d,\"bolts\":%d",
        (int)GREF(int32_t, GAME_MODE),
        (int)GREF(int32_t, CURRENT_LEVEL),
        bolts()
    );

    /* A level asked for says where the game is going. */
    if (RAC4_HERE(int32_t, CHANGE_PENDING) != 0 && at < size) {
        at += snprintf(
            out + at, (size_t)(size - at), ",\"level_next\":%d", (int)RAC4_HERE(int32_t, CHANGE_TO)
        );
    }

    const gaddr hero = rac4_hero();

    /* The hero, while a level runs. */
    if (hero != 0 && at < size) {
        at += snprintf(
            out + at,
            (size_t)(size - at),
            ",\"hero_position\":[%.2f,%.2f,%.2f],\"hero_state\":%d,\"health\":%.1f,"
            "\"max_health\":%.1f,\"held_item\":%d",
            (double)GREF(float, hero + HERO_POSITION),
            (double)GREF(float, hero + HERO_POSITION + 4u),
            (double)GREF(float, hero + HERO_POSITION + 8u),
            (int)GREF(int32_t, hero + HERO_STATE),
            (double)GREF(float, hero + HERO_HEALTH),
            (double)GREF(float, hero + HERO_MAX_HEALTH),
            (int)GREF(int32_t, hero + HERO_HELD)
        );
    }

    const gaddr inventory = hero != 0 ? GREF(gaddr, hero + HERO_INVENTORY) : 0;

    /* The items he owns: each one's level and ammunition. */
    if (inventory != 0 && at < size - 16) {
        at += snprintf(out + at, (size_t)(size - at), ",\"items\":{");
        int first = 1;

        /* Each entry, with room kept for one more and the end. */
        for (int item = 1; item < ITEMS && at < size - 40; ++item) {
            const gaddr entry = item_entry(inventory, item);

            /* Only items he owns. */
            if (GREF(int16_t, entry) >= 0) {
                at += snprintf(
                    out + at,
                    (size_t)(size - at),
                    "%s\"%d\":[%d,%d]",
                    first ? "" : ",",
                    item,
                    (int)GREF(int16_t, entry) + 1,
                    (int)GREF(int16_t, entry + ITEM_AMMO)
                );
                first = 0;
            }
        }

        at += snprintf(out + at, (size_t)(size - at), "}");
    }

    return at < size ? at : size - 1;
}

static const openrac_game_tools tools = {
    .give = give,
    .heal = heal,
    .teleport = teleport,
    .state_json = state_json,
};

/* The developer menu's levels, from the front end or from a level. */
static void start_level(int level) {
    rac4_start_level(level);
}

/* Where the hero's record keeps his mobys: his body, and the first pointer of each item slot. */
static const openrac_hero_layout hero_layout = {
    .body = HERO_MOBY,
    .slots = HERO_SLOTS,
    .slot_bytes = 0x50u,
    .slot_count = 6,
    .parts = {0, 0, 0},
    .paired_slots = 0,
    .oclass = MOBY_OCLASS,
};

/* Every moby of the hero, for photo mode's Ratchet: Hidden. None outside a level. */
static unsigned hero_mobys(gaddr* addresses, unsigned capacity) {
    const gaddr hero = rac4_hero();

    /* The hero is in memory only while a level is loaded. */
    if (hero == 0) {
        return 0;
    }

    return openrac_hero_mobys(
        openrac_guest_base, openrac_guest_ram_size, hero, &hero_layout, addresses, capacity
    );
}

/* The front end's words for the window. Its `game_mode` is left out: the window reads 6 there as
 * Going Commando's flight between planets, and this game's mode 6 is a plain load. Its `language` is
 * a word, and this game's a byte that options.c hands over. */
static const openrac_front_end front_end = {
    .levels = LEVELS,
    .level_names = rac4_level_names,
    .start_level = start_level,
    .start_level_anywhere = 1,
    .level = CURRENT_LEVEL,
    .pad = PADS,
    .occlusion = OCCLUSION,
    .hero_mobys = hero_mobys,
};

/* The pack of the loading screen the game chose for the trip (level_change_begin, 0x004F3DA8), -1 for
 * none: 1 the story's trips, a sky, a ship and a planet; 2 the one to the last level; 3 the pictures to
 * and from the menus and the matches, with one moby in a window of the screen. */
#define LOADING_PACK 0x001DFC4Eu

enum {
    LOADING_FIRST = 1,
    LOADING_PICTURES = 3
};

int rac4_loading_scene(void) {
    return GREF(int16_t, LOADING_PACK);
}

/* openrac_game_flight: whether a loading screen plays, whose world is a pack of its own
 * (GameProfile::loading_world) and not the level whose program still runs it. */
static int loading_flight(void) {
    const int pack = rac4_loading_scene();

    return GREF(int32_t, GAME_MODE) == MODE_LOADING && pack >= LOADING_FIRST
                   && pack <= LOADING_PICTURES
               ? 0
               : -1;
}

/* openrac_game_loading_draws_world: all but the pictures. */
static int loading_draws_world(void) {
    return rac4_loading_scene() != LOADING_PICTURES;
}

/* From the startup (entry.c), not a constructor: the game is a static library, and nothing else
 * names this file, so a constructor here is dropped with it at the link. */
void rac4_tools_install(void);
void rac4_loading_skip(void);                                                     /* loading.c */
int rac4_touch(const char** context, const char* hints[OPENRAC_TOUCH_HINTS_MAX]); /* touch.c */

void rac4_tools_install(void) {
    openrac_game_mode = game_mode;
    openrac_game_skip_buttons = skip_buttons;
    openrac_game_skip = rac4_loading_skip;
    openrac_game_touch = rac4_touch;
    openrac_game_hero_position = hero_position;
    openrac_game_hero = hero_place;
    openrac_game_bolts = bolts;
    openrac_game_front_end = &front_end;
    openrac_game_flight = loading_flight;
    openrac_game_loading_draws_world = loading_draws_world;
    openrac_game_tools_host = &tools;
}
